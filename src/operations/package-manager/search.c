#include <config.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <data/dependency.h>
#include <data/repository.h>
#include <utils/file.h>
#include <utils/string.h>
#include <utils/yaml.h>

// Search repository package names and descriptions for arg, honoring the
// --package/--source filters and colorizing the matched substring.
static int search_package(const char *arg, Repository **repos) {
    for (size_t i = 0; repos[i]; i++) {
        for (size_t j = 0; j < repos[i]->package_count; j++) {
            if (get_bool("package") && repos[i]->packages[j]->is_source) {
                continue;
            }
            if (get_bool("source") && !repos[i]->packages[j]->is_source) {
                continue;
            }
            const char *name = repos[i]->packages[j]->name ? repos[i]->packages[j]->name : "";
            char *desc = yaml_get_value(repos[i]->packages[j]->metadata, "description");
            const char *desc_text = desc ? desc : "";
            if (strstr(name, arg) != NULL || strstr(desc_text, arg) != NULL) {
                const char *isc = "bin";
                if (repos[i]->packages[j]->is_source) {
                    isc = "src";
                }
                char *arg_green = build_string("%s", arg);

                char *desc_colorized = str_replace(desc_text, arg, arg_green);
                char *name_colorized = str_replace(name, arg, arg_green);
                print("%s::%s::%s: %s\n", repos[i]->name, isc, name_colorized, desc_colorized);
                free(desc_colorized);
                free(name_colorized);
                free(arg_green);
            }
            free(desc);
        }
    }
    return 0;
}

// Search installed package file manifests. Manifest lines carry a 41-byte
// hash prefix followed by the package-relative path.
static int file_search(const char *arg) {
    char *destdir = get_value("DESTDIR");
    char filesdir[PATH_MAX];
    snprintf(filesdir, sizeof(filesdir), "%s/%s/files", destdir, STORAGE);
    int status = 1;
    char **files = listdir(filesdir);
    if (!files) {
        return status;
    }
    for (size_t i = 0; files[i]; i++) {
        char file[strlen(filesdir) + strlen(files[i]) + 2];
        snprintf(file, sizeof(file), "%s/%s", filesdir, files[i]);
        if (!isfile(file)) {
            free(files[i]);
            continue;
        }
        char *data = readfile(file);
        if (!data) {
            free(files[i]);
            continue;
        }
        char **lines = split(data, "\n");
        for (size_t j = 0; lines[j]; j++) {
            if (strlen(lines[j]) > 41 && strstr(lines[j] + 41, arg)) {
                print("%s %s\n", files[i], lines[j] + 41);
                status = 0;
            }
            free(lines[j]);
        }
        free(lines);
        free(data);
        free(files[i]);
    }
    free(files);
    return status;
}

// Search installed package metadata and return success only if at least one
// installed package matched.
static int search_installed_package(const char *arg) {
    // Return success only if at least one installed package matched.
    bool found = false;
    char *destdir = get_value("DESTDIR");
    char *metadata = build_string("%s/%s/metadata", destdir, STORAGE);
    char *metadata_dir = metadata;
    char **entries = listdir(metadata_dir);
    for (size_t i = 0; entries && entries[i]; i++) {
        if (!endswith(entries[i], ".yaml")) {
            free(entries[i]);
            continue;
        }
        size_t len = strlen(entries[i]) - 5;
        char *name = calloc(len + 1, 1);
        if (name) {
            memcpy(name, entries[i], len);
            Package *pkg = package_new();
            if (pkg && package_load_from_installed(pkg, name)) {
                if ((!get_bool("package") || !pkg->is_source) &&
                    (!get_bool("source") || pkg->is_source)) {
                    char *desc = yaml_get_value(pkg->metadata, "description");
                    const char *desc_text = desc ? desc : "";
                    if (strstr(name, arg) != NULL || strstr(desc_text, arg) != NULL) {
                        print("%s\t%s\n", name, desc_text);
                        found = true;
                    }
                    free(desc);
                }
            }
            if (pkg) {
                package_unref(pkg);
            }
            free(name);
        }
        free(entries[i]);
    }
    free(entries);
    free(metadata);
    return found ? 0 : 1;
}

// Dispatch search mode. Installed/file searches use OR semantics across
// multiple terms; repository search returns 2 if repositories cannot load.
static int search_main(char **args) {
    // Search multiple terms with OR semantics: succeed if any term matched.
    if (get_bool("installed")) {
        int ret = 1;
        for (size_t i = 0; args[i]; i++) {
            if (search_installed_package(args[i]) == 0) {
                ret = 0;
            }
        }
        return ret;
    }
    if (get_bool("file")) {
        int ret = 1;
        for (size_t i = 0; args[i]; i++) {
            if (file_search(args[i]) == 0) {
                ret = 0;
            }
        }
        return ret;
    }
    // Begin resolve
    Repository **repos = resolve_begin();
    if (repos == NULL) {
        return 2;
    }
    int ret = 0;
    for (size_t i = 0; args[i]; i++) {
        ret += search_package(args[i], repos);
    }
    // Cleanup memory
    resolve_end(repos);
    return ret;
}

// Register the "search" operation and its CLI options.
void search_init(OperationManager *manager) {
    Operation op;
    op.name = "search";
    op.alias = "sr:find";
    op.description = _("Search package or file");
    op.min_args = 1;
    op.call = (callback) search_main;
    op.help = help_new();
    help_add_parameter(op.help, "--file", _("Search files"));
    help_add_parameter(op.help, "--package", _("search binary packages only"));
    help_add_parameter(op.help, "--source", _("search source packages only"));
    help_add_parameter(op.help, "--installed", _("search installed packages"));
    help_add_string(op.help, _("PATTERN... : search pattern"));
    operation_register(manager, op);
}
