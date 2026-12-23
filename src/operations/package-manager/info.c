#include <config.h>
#include <libintl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <data/dependency.h>
#include <data/repository.h>
#include <utils/array.h>
#include <utils/color.h>
#include <utils/file.h>
#include <utils/string.h>
#include <utils/yaml.h>

// Print detailed metadata for one package, including dependencies and groups.
static void dump_info(Package *pi) {
    if (pi->is_source) {
        color_print(BOLD, COLOR_CYAN, "source:\n");
    } else {
        color_print(BOLD, COLOR_CYAN, "package:\n");
    }
    char *desc = yaml_get_value(pi->metadata, "description");
    const char *desc_text = desc ? desc : "";
    color_print(BOLD, COLOR_YELLOW, "  name: ");
    color_print(NORMAL, COLOR_DEFAULT, "%s\n", pi->name);
    color_print(BOLD, COLOR_YELLOW, "  version: ");
    color_print(NORMAL, COLOR_DEFAULT, "%s\n", pi->version);
    color_print(BOLD, COLOR_YELLOW, "  release: ");
    color_print(NORMAL, COLOR_DEFAULT, "%d\n", pi->release);
    color_print(BOLD, COLOR_YELLOW, "  description: ");
    color_print(NORMAL, COLOR_DEFAULT, "%s\n", desc_text);
    free(desc);
    color_print(BOLD, COLOR_YELLOW, "  installed: ");
    if (package_is_installed(pi)) {
        color_print(BOLD, COLOR_GREEN, "true\n");
    } else {
        color_print(BOLD, COLOR_RED, "false\n");
    }
    color_print(BOLD, COLOR_YELLOW, "  dependencies:\n");
    for (size_t i = 0; pi->dependencies && pi->dependencies[i]; i++) {
        color_print(NORMAL, COLOR_CYAN, "    - %s\n", pi->dependencies[i]);
    }
    color_print(BOLD, COLOR_YELLOW, "  groups:\n");
    for (size_t i = 0; pi->groups && pi->groups[i]; i++) {
        color_print(NORMAL, COLOR_MAGENTA, "    - %s\n", pi->groups[i]);
    }
    color_print(NORMAL, COLOR_DEFAULT, "\n");
}

// Print every package in repo whose name matches arg; returns true if any.
static bool print_info(Repository *repo, const char *arg) {
    bool ret = false;
    for (size_t j = 0; j < repo->package_count; j++) {
        Package *pi = repo->packages[j];
        if (pi == NULL) {
            continue;
        }
        // Skip malformed entries whose name was not loaded.
        if (pi->name && strcmp(pi->name, arg) == 0) {
            dump_info(pi);
            ret = true;
        }
    }
    return ret;
}

// Find a package preferring the installed copy, then repositories. Sets
// *owned when the result must be released with package_unref().
static Package *info_find_package(const char *name, Repository **repos, bool *owned) {
    Package *pkg = package_new();
    if (pkg && package_load_from_installed(pkg, name)) {
        *owned = true;
        return pkg;
    }
    if (pkg) {
        package_unref(pkg);
    }
    if (repos) {
        for (size_t i = 0; repos[i]; i++) {
            Package *candidate = repository_get(repos[i], name, false);
            if (candidate) {
                *owned = false;
                return candidate;
            }
        }
    }
    return NULL;
}

// Depth-first dependency walk: append dependencies before the package itself
// (post-order) so output lists leaf requirements first. `seen` prevents cycles.
static void info_collect_deps(const char *name, Repository **repos, array *seen, array *out) {
    if (!name || array_has(seen, name)) {
        return;
    }
    array_add(seen, name);
    bool owned = false;
    Package *pkg = info_find_package(name, repos, &owned);
    if (pkg) {
        for (size_t i = 0; pkg->dependencies && pkg->dependencies[i]; i++) {
            char *selected = dependency_select_available(pkg->dependencies[i], repos, false);
            info_collect_deps(selected ? selected : pkg->dependencies[i], repos, seen, out);
            free(selected);
        }
        if (owned) {
            package_unref(pkg);
        }
    }
    array_add(out, name);
}

// Find installed packages that depend on target and recurse into their own
// reverse dependencies, using `seen` to avoid repeated work.
static void info_collect_revdeps(const char *target, array *seen, array *out) {
    char *destdir = get_value("DESTDIR");
    char *metadata = build_string("%s/%s/metadata", destdir, STORAGE);
    char **entries = listdir(metadata);
    for (size_t i = 0; entries && entries[i]; i++) {
        if (!endswith(entries[i], ".yaml")) {
            free(entries[i]);
            continue;
        }
        size_t len = strlen(entries[i]) - 5;
        char *name = calloc(len + 1, 1);
        if (name) {
            memcpy(name, entries[i], len);
            if (!array_has(seen, name)) {
                Package *pkg = package_new();
                if (pkg && package_load_from_installed(pkg, name)) {
                    for (size_t j = 0; pkg->dependencies && pkg->dependencies[j]; j++) {
                        if (dependency_contains(pkg->dependencies[j], target)) {
                            array_add(seen, name);
                            array_add(out, name);
                            info_collect_revdeps(name, seen, out);
                            break;
                        }
                    }
                }
                if (pkg) {
                    package_unref(pkg);
                }
            }
            free(name);
        }
        free(entries[i]);
    }
    free(entries);
    free(metadata);
}

// Print array items space-separated on one line.
static void info_print_names(array *names) {
    size_t len = 0;
    char **items = array_get(names, &len);
    for (size_t i = 0; i < len; i++) {
        print("%s%s", i ? " " : "", items[i]);
        free(items[i]);
    }
    free(items);
    print("\n");
}

// Handle --deps / --revdeps modes for one or more package names.
static int info_graph(char **args) {
    bool deps = get_bool("deps");
    bool revdeps = get_bool("revdeps");
    Repository **repos = NULL;
    if (deps) {
        repos = resolve_begin();
    }
    for (size_t i = 0; args && args[i]; i++) {
        array *seen = array_new();
        array *out = array_new();
        if (deps) {
            info_collect_deps(args[i], repos, seen, out);
        } else if (revdeps) {
            array_add(seen, args[i]);
            array_add(out, args[i]);
            info_collect_revdeps(args[i], seen, out);
        }
        info_print_names(out);
        array_unref(seen);
        array_unref(out);
    }
    if (repos) {
        resolve_end(repos);
    }
    return 0;
}

// Show info for each argument from repositories first, falling back to
// installed metadata for names not found in a repository.
static int info_main(char **args) {
    if (get_bool("quiet")) {
        return 0;
    }
    if (get_bool("deps") || get_bool("revdeps")) {
        return info_graph(args);
    }
    // init memory
    size_t len = 0;
    for (len = 0; args[len]; len++)
        ;
    bool is_found[len];
    memset(is_found, false, sizeof(is_found));
    // Begin resolve
    Repository **repos = resolve_begin();
    if (repos == NULL) {
        goto info_installed;
    }
    for (size_t i = 0; args[i]; i++) {
        for (size_t j = 0; repos[j]; j++) {
            if (print_info(repos[j], args[i])) {
                is_found[i] = true;
            }
        }
    }
    // Cleanup memory
    resolve_end(repos);
info_installed:
    // search for installed packages
    for (size_t i = 0; args[i]; i++) {
        if (is_found[i]) {
            continue;
        }
        Package *pi = package_new();
        if (pi) {
            if (package_load_from_installed(pi, args[i])) {
                dump_info(pi);
            }
            package_unref(pi);
        }
    }
    return 0;
}

// Register the "info" operation and its CLI options.
void info_init(OperationManager *manager) {
    Operation op;
    op.name = "info";
    op.alias = "i";
    op.description = _("Show package information");
    op.min_args = 1;
    op.call = (callback) info_main;
    op.help = help_new();
    help_add_parameter(op.help, "--deps", _("list required packages"));
    help_add_parameter(op.help, "--revdeps", _("list packages requiring package"));
    help_add_string(op.help, _("PACKAGE... : packages to show information for"));
    operation_register(manager, op);
}
