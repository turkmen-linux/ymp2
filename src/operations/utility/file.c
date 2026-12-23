#include <libgen.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/operations.h>
#include <core/ymp.h>
#include <utils/archive.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/string.h>

// Resolve where a source should be placed: inside a directory destination
// using the source basename, or directly at dest for a single-file target.
static char *file_target_path(const char *source, const char *dest, bool multiple) {
    if (isdir(dest)) {
        char *copy = strdup(source ? source : "");
        if (!copy) {
            return NULL;
        }
        char *base = basename(copy);
        char *ret = build_string("%s/%s", dest, base);
        free(copy);
        return ret;
    }
    if (multiple) {
        return NULL;
    }
    return strdup(dest);
}

static int file_copy(char **args) {
    size_t count = 0;
    while (args && args[count]) {
        count++;
    }
    if (count < 2) {
        return 0;
    }
    // With more than two arguments, all but the last are sources and the last
    // must be an existing directory.
    bool multiple = count > 2;
    const char *dest = args[count - 1];
    if (multiple && !isdir(dest)) {
        error_add(_("Destination is not a directory.\n"));
        return 1;
    }
    size_t limit = multiple ? count - 1 : 1;
    int status = 0;
    for (size_t i = 0; i < limit; i++) {
        const char *source = args[i];
        if (!isexists(source)) {
            continue;
        }
        char *target = file_target_path(source, dest, multiple);
        if (!target) {
            error_add(_("Destination is not a directory.\n"));
            status = 1;
            continue;
        }
        // Directories are copied recursively; everything else is copied as a file.
        bool ok;
        if (isdir(source)) {
            ok = copy_directory(source, target);
        } else {
            ok = copy_file(source, target);
        }
        if (!ok) {
            char *msg = build_string(_("Failed to copy: %s -> %s\n"), source, target);
            error_add(msg);
            free(msg);
            status = 1;
        }
        free(target);
    }
    return status;
}

// Move one or more sources into a destination file or directory.
static int file_move(char **args) {
    size_t count = 0;
    while (args && args[count]) {
        count++;
    }
    if (count < 2) {
        return 0;
    }
    bool multiple = count > 2;
    const char *dest = args[count - 1];
    if (multiple && !isdir(dest)) {
        error_add(_("Destination is not a directory.\n"));
        return 1;
    }
    size_t limit = multiple ? count - 1 : 1;
    int status = 0;
    for (size_t i = 0; i < limit; i++) {
        const char *source = args[i];
        if (!isexists(source)) {
            continue;
        }
        char *target = file_target_path(source, dest, multiple);
        if (!target) {
            error_add(_("Destination is not a directory.\n"));
            status = 1;
            continue;
        }
        if (!move_file(source, target)) {
            char *msg = build_string(_("Failed to move: %s -> %s\n"), source, target);
            error_add(msg);
            free(msg);
            status = 1;
        }
        free(target);
    }
    return status;
}

// Remove each existing argument recursively, continuing past failures.
static int file_remove(char **args) {
    int status = 0;
    for (size_t i = 0; args && args[i]; i++) {
        if (!isexists(args[i])) {
            continue;
        }
        if (!remove_all(args[i])) {
            char *msg = build_string(_("Failed to remove: %s\n"), args[i]);
            error_add(msg);
            free(msg);
            status = 1;
        }
    }
    return status;
}

// Extract each archive argument into --target (defaulting to the current dir).
static int file_extract(char **args) {
    int status = 0;
    const char *target = get_value("target");
    if (!target || strlen(target) == 0) {
        target = "./";
    }
    for (size_t i = 0; args && args[i]; i++) {
        Archive *archive = archive_new();
        if (!archive) {
            status = 1;
            continue;
        }
        if (!archive_load(archive, args[i])) {
            char *msg = build_string(_("Failed to load archive: %s\n"), args[i]);
            error_add(msg);
            free(msg);
            status = 1;
        } else {
            archive_set_target(archive, target);
            archive_extract_all(archive);
        }
        archive_unref(archive);
    }
    return status;
}

// Dispatch to the selected file sub-operation, or show help when none is set.
static int file_main(char **args) {
    if (get_bool("remove")) {
        return file_remove(args);
    }
    if (get_bool("copy")) {
        return file_copy(args);
    }
    if (get_bool("move")) {
        return file_move(args);
    }
    if (get_bool("extract")) {
        return file_extract(args);
    }
    char *help_args[] = { "file", NULL };
    return operation_main(global->manager, "help", help_args);
}

// Register the "file" operation and its CLI options.
void file_init(OperationManager *manager) {
    Operation op;
    memset(&op, 0, sizeof(op));
    op.name = "file";
    op.alias = "f";
    op.description = _("Copy / Move / Remove files or directories.");
    op.min_args = 0;
    op.help = help_new();
    help_add_parameter(op.help, "--remove", _("remove file or directories"));
    help_add_parameter(op.help, "--copy", _("copy file or directories"));
    help_add_parameter(op.help, "--move", _("move file or directories"));
    help_add_parameter(op.help, "--extract", _("extract archive file"));
    help_add_parameter(op.help, "--target", _("target directory for extraction"));
    op.call = (callback) file_main;
    operation_register(manager, op);
}
