#include <config.h>
#include <stdio.h>
#include <stdlib.h>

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

// List packages available in configured repositories, prefixed with "i" when
// installed and "r" when only available remotely. Deduplicates by name.
static void list_available() {
    size_t i = 0;
    Repository **repos = resolve_begin();
    if (repos == NULL) {
        return;
    }
    array *seen = array_new();
    while (repos[i]) {
        for (size_t j = 0; j < repos[i]->package_count; j++) {
            const char *name = repos[i]->packages[j]->name;
            char *desc = yaml_get_value(repos[i]->packages[j]->metadata, "description");
            if (name == NULL || desc == NULL) {
                free(desc);
                continue;
            }
            if (seen && array_has(seen, name)) {
                free(desc);
                continue;
            }
            if (seen) {
                array_add(seen, name);
            }
            char *meta = build_string("%s/%s/metadata/%s.yaml", get_value("DESTDIR"), STORAGE, name);
            if (isfile(meta)) {
                color_print(BOLD, COLOR_GREEN, "i %s ::", name);
                color_print(NORMAL, COLOR_DEFAULT, " %s\n", desc);
            } else {
                color_print(BOLD, COLOR_YELLOW, "r %s ::", name);
                color_print(NORMAL, COLOR_DEFAULT, " %s\n", desc);
            }
            free(desc);
            free(meta);
        }
        i++;
    }
    array_unref(seen);
    resolve_end(repos);
}

// List metadata files for installed packages under the package store.
static void list_installed() {
    char *destdir = get_value("DESTDIR");
    char *metadata = build_string("%s/%s/metadata/", destdir, STORAGE);
    char **meta = listdir(metadata);
    for (size_t i = 0; meta[i]; i++) {
        // Only .yaml metadata files represent packages; strip the extension
        // to recover the package name.
        if (!endswith(meta[i], ".yaml")) {
            free(meta[i]);
            continue;
        }
        meta[i][strlen(meta[i]) - 5] = '\0';
        Package *pi = package_new();
        bool load = package_load_from_installed(pi, meta[i]);
        if (load) {
            char *desc = yaml_get_value(pi->metadata, "description");
            color_print(BOLD, COLOR_GREEN, "i %s ::", pi->name);
            color_print(NORMAL, COLOR_DEFAULT, " %s\n", desc);
            free(desc);
        } else {
            warning(_("Failed to read package metadata: %s\n"), meta[i]);
        }
        // free memory
        package_unref(pi);
        free(meta[i]);
    }
    free(metadata);
    free(meta);
}

// List source packages available across all loaded repositories.
static void list_sources() {
    Repository **repos = resolve_begin();
    if (repos == NULL) {
        return;
    }
    for (size_t i = 0; repos[i]; i++) {
        for (size_t j = 0; j < repos[i]->package_count; j++) {
            Package *pkg = repos[i]->packages[j];
            if (!pkg || !pkg->is_source) {
                continue;
            }
            const char *name = pkg->name ? pkg->name : "";
            char *desc = yaml_get_value(pkg->metadata, "description");
            print("%s:source  %s %s\n", repos[i]->name ? repos[i]->name : "",
                  name, desc ? desc : "");
            free(desc);
        }
    }
    resolve_end(repos);
}

// List configured repositories with their URI and binary/source package
// counts. The URI comes from sources.list.d, falling back to repo metadata.
static void list_repositories() {
    char *destdir = get_value("DESTDIR");
    char *sources = build_string("%s/%s/sources.list.d", destdir, STORAGE);
    Repository **repos = resolve_begin();
    char **entries = listdir(sources);
    for (size_t i = 0; entries && entries[i]; i++) {
        char *source_path = build_string("%s/%s", sources, entries[i]);
        if (entries[i][0] == '.' || isdir(source_path)) {
            free(source_path);
            free(entries[i]);
            continue;
        }
        char *uri = NULL;
        if (isfile(source_path)) {
            char *data = readfile(source_path);
            if (data) {
                char *trimmed = trim(data);
                char *newline = strchr(trimmed ? trimmed : "", '\n');
                if (newline) {
                    *newline = '\0';
                }
                uri = strdup(trimmed ? trimmed : "");
                free(trimmed);
                free(data);
            }
        }
        size_t binary = 0;
        size_t source = 0;
        if (repos) {
            for (size_t r = 0; repos[r]; r++) {
                if (repos[r]->name && iseq(repos[r]->name, entries[i])) {
                    for (size_t p = 0; p < repos[r]->package_count; p++) {
                        if (repos[r]->packages[p]->is_source) {
                            source++;
                        } else {
                            binary++;
                        }
                    }
                    if (uri == NULL || strlen(uri) == 0) {
                        free(uri);
                        uri = strdup(repos[r]->uri ? repos[r]->uri : "");
                    }
                    break;
                }
            }
        }
        print("%s :: %s ::  (%zu binary) ::  (%zu source)\n",
              entries[i], uri ? uri : "", binary, source);
        free(uri);
        free(source_path);
        free(entries[i]);
    }
    free(entries);
    free(sources);
    if (repos) {
        resolve_end(repos);
    }
}

// Find a package by name, preferring an installed copy. Sets *owned when the
// caller must package_unref() the result.
static Package *list_lookup_package(const char *name, Repository **repos, bool *owned) {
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

// Emit graphviz edges for a package and recurse into its dependencies,
// using the seen set to break cycles and avoid duplicate traversal.
static void list_digraph_package(const char *name, Repository **repos, array *seen) {
    if (!name || array_has(seen, name)) {
        return;
    }
    array_add(seen, name);
    bool owned = false;
    Package *pkg = list_lookup_package(name, repos, &owned);
    if (!pkg) {
        return;
    }
    for (size_t i = 0; pkg->dependencies && pkg->dependencies[i]; i++) {
        char *selected = dependency_select_available(pkg->dependencies[i], repos, false);
        const char *target = selected ? selected : pkg->dependencies[i];
        print("\"%s\" -> \"%s\" [color=\"#647045\"];\n", name, target);
        list_digraph_package(target, repos, seen);
        free(selected);
    }
    if (owned) {
        package_unref(pkg);
    }
}

// Print a standalone graphviz digraph for the requested root packages.
static void list_digraph(char **args) {
    print("digraph {\n");
    print("rankdir=LR;\n");
    print("splines = true;\n");
    print("overlap = false;\n");
    if (args && args[0]) {
        Repository **repos = resolve_begin();
        array *seen = array_new();
        for (size_t i = 0; args[i]; i++) {
            list_digraph_package(args[i], repos, seen);
        }
        array_unref(seen);
        if (repos) {
            resolve_end(repos);
        }
    }
    print("}\n");
}

// Dispatch to the selected listing mode.
static int list_main(char **args) {
    if (get_bool("quiet")) {
        return 0;
    }
    if (get_bool("repository")) {
        list_repositories();
    } else if (get_bool("digraph")) {
        list_digraph(args);
    } else if (get_bool("source")) {
        list_sources();
    } else if (get_bool("available")) {
        list_available();
    } else if (get_bool("installed")) {
        list_installed();
    }
    return 0;
}

// Register the "list" operation and its CLI options.
void list_init(OperationManager *manager) {
    Operation op;
    op.name = "list";
    op.alias = "ls";
    op.description = _("List packages, repos and more");
    op.min_args = 0;
    op.help = help_new();
    help_add_parameter(op.help, "--available", _("List available packages"));
    help_add_parameter(op.help, "--installed", _("List installed packages"));
    help_add_parameter(op.help, "--source", _("List available source packages"));
    help_add_parameter(op.help, "--repository", _("List repositories"));
    help_add_parameter(op.help, "--digraph", _("Write package dependencies as graphviz format"));
    op.call = (callback) list_main;
    operation_register(manager, op);
}
