#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/archive.h>
#include <utils/file.h>
#include <utils/string.h>

static VariableManager *vars;

static void set_target(Archive *arr) {
    const char *target = variable_get_value(vars, "target");
    archive_set_target(arr, (target && target[0] != '\0') ? target : "./");
}

static bool name_in_list(char **list, size_t count, const char *name) {
    for (size_t i = 0; i < count; i++) {
        if (list[i] && strcmp(list[i], name) == 0) {
            return true;
        }
    }
    return false;
}

static int extract_main(char **args) {
    if (!args || !args[0]) {
        return 1;
    }
    const char *list_var = variable_get_value(vars, "list");
    if (list_var && strcmp(list_var, "true") == 0) {
        for (size_t i = 0; args[i]; i++) {
            Archive *arr = archive_new();
            if (!arr || !archive_load(arr, args[i])) {
                if (arr) {
                    archive_unref(arr);
                }
                return 1;
            }
            size_t count = 0;
            char **files = archive_list_files(arr, &count);
            for (size_t j = 0; j < count; j++) {
                print("%s\n", files[j]);
                free(files[j]);
            }
            free(files);
            archive_unref(arr);
        }
        return 0;
    }

    Archive *first = archive_new();
    if (!first || !archive_load(first, args[0])) {
        if (first) {
            archive_unref(first);
        }
        return 1;
    }
    set_target(first);

    // If the second argument is a member name rather than another archive,
    // treat remaining arguments as member names to extract selectively.
    bool selective = false;
    if (args[1] && !archive_is_archive(first, args[1])) {
        size_t count = 0;
        char **files = archive_list_files(first, &count);
        selective = name_in_list(files, count, args[1]);
        for (size_t i = 0; i < count; i++) {
            free(files[i]);
        }
        free(files);
        // archive_list_files closed the handle; reload below.
        archive_load(first, args[0]);
        set_target(first);
    }

    if (selective) {
        for (size_t i = 1; args[i]; i++) {
            archive_extract(first, args[i]);
        }
        archive_unref(first);
        return 0;
    }

    archive_extract_all(first);
    archive_unref(first);
    for (size_t i = 1; args[i]; i++) {
        Archive *arr = archive_new();
        if (!arr || !archive_load(arr, args[i])) {
            if (arr) {
                archive_unref(arr);
            }
            return 1;
        }
        set_target(arr);
        archive_extract_all(arr);
        archive_unref(arr);
    }
    return 0;
}

visible void plugin_init(Ymp *ymp) {
    vars = ymp->variables;
    Operation op;
    memset(&op, 0, sizeof(op));
    op.name = "extract";
    op.description = _("Extract files from archive");
    op.alias = "x";
    op.help = help_new();
    help_add_parameter(op.help, "--target", _("Target directory"));
    help_add_parameter(op.help, "--list", _("list archive files"));
    help_add_string(op.help, _("ARCHIVE [FILE...] : archive and optional files to extract"));
    op.min_args = 1;
    op.call = (callback) extract_main;
    operation_register(ymp->manager, op);
}
