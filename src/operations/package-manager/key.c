#include <config.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <utils/color.h>
#include <utils/error.h>
#include <utils/fetcher.h>
#include <utils/file.h>
#include <utils/gpg.h>
#include <utils/process.h>
#include <utils/string.h>

// Import an armored ASCII key file or URL and store it under the requested
// name.
static int key_add(char **args) {
    char *name = get_value("name");
    if (strlen(name) == 0) {
        error_add(_("Key name is not defined.\n"));
        return 1;
    }
    if (!args || !args[0]) {
        error_add(_("Invalid key file: \n"));
        return 1;
    }
    const char *source = args[0];
    const char *key_path = source;
    char *downloaded = NULL;
    bool is_url = startswith(source, "http://") ||
                  startswith(source, "https://") ||
                  startswith(source, "file://");
    if (is_url) {
        char *tmpdir = build_string("%s/tmp", get_value("DESTDIR"));
        create_dir(tmpdir);
        char *template = build_string("%s/ymp-key-XXXXXX", tmpdir);
        int fd = template ? mkstemp(template) : -1;
        if (fd < 0) {
            char *msg = build_string(_("Failed to create temporary key file for: %s\n"), source);
            error_add(msg);
            free(msg);
            free(template);
            free(tmpdir);
            return 1;
        }
        close(fd);
        downloaded = build_string("%s.asc", template);
        if (!downloaded || rename(template, downloaded) != 0) {
            free(downloaded);
            unlink(template);
            char *msg = build_string(_("Failed to create temporary key file for: %s\n"), source);
            error_add(msg);
            free(msg);
            free(template);
            free(tmpdir);
            return 1;
        }
        free(template);
        bool fetched = fetch((char *) source, downloaded);
        free(tmpdir);
        if (!fetched) {
            char *msg = build_string(_("Failed to download key: %s\n"), source);
            error_add(msg);
            free(msg);
            unlink(downloaded);
            free(downloaded);
            return 1;
        }
        key_path = downloaded;
    } else if (!isfile(source) || !endswith(source, ".asc")) {
        char *msg = build_string(_("Invalid key file: %s\n"), source);
        error_add(msg);
        free(msg);
        return 1;
    }
    if (!gpg_add_key(key_path, name)) {
        char *msg = build_string(_("Failed to add key: %s\n"), source);
        error_add(msg);
        free(msg);
        if (downloaded) {
            unlink(downloaded);
            free(downloaded);
        }
        return 1;
    }
    if (downloaded) {
        unlink(downloaded);
        free(downloaded);
    }
    return 0;
}

// Delete each named keyring file, reporting missing keys as errors.
static int key_remove(char **args) {
    int status = 0;
    char *destdir = get_value("DESTDIR");
    for (size_t i = 0; args && args[i]; i++) {
        char *dest = build_string("%s/%s/gpg/%s.gpg", destdir, STORAGE, args[i]);
        if (isfile(dest)) {
            unlink(dest);
        } else {
            warning(_("Key not found: %s\n"), args[i]);
            char *msg = build_string(_("Key not found: %s\n"), args[i]);
            error_add(msg);
            free(msg);
            status = 1;
        }
        free(dest);
    }
    return status;
}

// List stored key names with the ".gpg" extension stripped.
static int key_list(char **args) {
    (void) args;
    char *destdir = get_value("DESTDIR");
    char *dest = build_string("%s/%s/gpg/", destdir, STORAGE);
    char **keys = listdir(dest);
    for (size_t i = 0; keys[i]; i++) {
        if (endswith(keys[i], ".gpg")) {
            keys[i][strlen(keys[i]) - 4] = '\0';
            print("%s\n", keys[i]);
        }
        free(keys[i]);
    }
    free(keys);
    free(dest);
    return 0;
}

// Dispatch to the selected key sub-operation.
static int key_main(char **args) {
    if (get_bool("add")) {
        return key_add(args);
    } else if (get_bool("remove")) {
        return key_remove(args);
    } else if (get_bool("list")) {
        return key_list(args);
    }
    return 0;
}

// Register the "key" operation and its CLI options.
void key_init(OperationManager *manager) {
    Operation op;
    op.name = "key";
    op.alias = "k";
    op.description = _("Ymp key manager");
    op.min_args = 0;
    op.help = help_new();
    help_add_parameter(op.help, "--add", _("Add a key file or URL into ymp keyring db"));
    help_add_parameter(op.help, "--remove", _("Remove a key from ymp keyring db"));
    help_add_parameter(op.help, "--list", _("List keys in ymp keyring db"));
    help_add_parameter(op.help, "--name", _("Name for new key"));

    op.call = (callback) key_main;
    operation_register(manager, op);
}
