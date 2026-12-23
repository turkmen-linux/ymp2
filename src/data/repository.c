#include <config.h>
#include <libgen.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <data/package.h>
#include <data/repository.h>
#include <utils/color.h>
#include <utils/error.h>
#include <utils/fetcher.h>
#include <utils/file.h>
#include <utils/string.h>
#include <utils/yaml.h>

visible Repository *repository_new() {
    Repository *repo = (Repository *) calloc(1, sizeof(Repository));
    if (!repo) {
        return NULL;  // Handle memory allocation failure
    }
    repo->package_count = 0;                         // Initialize package_count
    repo->packages = calloc(32, sizeof(Package *));  // Initialize with a reasonable capacity
    if (!repo->packages) {
        free(repo);
        color_print(BOLD, COLOR_RED, "Memory initial allocation failed.\n");
        return NULL;  // Handle memory allocation failure
    }
    return repo;
}

visible void repository_unref(Repository *repo) {
    if (!repo) {
        return;  // Check for NULL
    }
    for (size_t i = 0; i < repo->package_count; i++) {
        package_unref(repo->packages[i]);
    }
    if (repo->packages) {
        free(repo->packages);
    }
    if (repo->name) {
        free((char *) repo->name);
    }
    if (repo->uri) {
        free((char *) repo->uri);
    }
    free(repo);
}

static void repository_load_data(Repository *repo, const char *data, bool is_source) {

    // Get area list
    int len = 0;
    char **areas;
    if (is_source) {
        areas = yaml_get_area_list(data, "source", &len);
    } else {
        areas = yaml_get_area_list(data, "package", &len);
    }

    if (!areas || len == 0) {
        free(areas);
        return;
    }
    debug("loaded: %d\n", len);

    // Reallocate package storage
    size_t new_count = repo->package_count + (size_t) len;
    Package **new_packages = realloc(repo->packages, new_count * sizeof(Package *));
    if (!new_packages) {
        color_print(BOLD, COLOR_RED, "Memory allocation failed: %ld packages.\n", repo->package_count + len);
        for (int i = 0; i < len; i++)
            free(areas[i]);
        free(areas);
        return;  // Handle memory allocation failure
    }
    repo->packages = new_packages;

    // Load packages
    for (int i = 0; i < len && areas[i]; i++) {
        Package *pkg = package_new();
        if (pkg == NULL) {
            print(_("Failed to create new package.\n"));
            free(areas[i]);
            continue;
        }
        pkg->is_virtual = true;
        pkg->repo = (void *) repo;
        // Only add packages whose metadata passed validation; drop malformed
        // entries instead of leaving partial objects in the repository.
        if (!package_load_from_metadata(pkg, areas[i], is_source)) {
            package_unref(pkg);
            continue;
        }
        repo->packages[repo->package_count] = pkg;
        repo->package_count++;
    }
    free(areas);
}

visible Package *repository_get(Repository *repo, const char *name, bool is_source) {
    if (repo == NULL || name == NULL) {
        return NULL;
    }
    Package *best = NULL;
    for (size_t i = 0; i < repo->package_count; i++) {
        Package *pkg = repo->packages[i];
        if (pkg->is_source != is_source) {
            continue;
        }
        if (pkg->name == NULL || strcmp(pkg->name, name) != 0) {
            continue;
        }
        if (best == NULL) {
            best = pkg;
            continue;
        }
        if (pkg->release > best->release) {
            best = pkg;
        }
    }
    if (best) {
        debug("Found package: %s\n", name);
    } else {
        debug("Not found package: %s\n", name);
    }
    return best;
}

visible void repository_load_from_index(Repository *repo, const char *index) {
    debug("Load from index: %s\n", index);
    // Read index
    char *data = readfile(index);
    if (data) {
        repository_load_from_data(repo, data);
        free(data);
    } else {
        char *msg = build_string(_("Failed to read repository index: %s\n"), index);
        error_add(msg);
        free(msg);
    }
}

visible void repository_load_from_data(Repository *repo, const char *data) {
    if (!repo || !data) {
        return;
    }
    debug("Load from data len:%d\n", strlen(data));
    // Get URI
    char *inner = yaml_get_area(data, "index");
    if (!inner) {
        error_add(_("Invalid repository index: missing index area.\n"));
        return;
    }
    // Replace any previously loaded identity without leaking old strings.
    free((char *) repo->name);
    repo->name = yaml_get_value(inner, "name");
    free((char *) repo->uri);
    repo->uri = NULL;
    char *tmp = NULL;
    if (repo->name && strlen(repo->name) > 0) {
        char *repo_uri_file = build_string("%s/%s/sources.list.d/%s", get_value("DESTDIR"), STORAGE, repo->name);
        if (isfile(repo_uri_file)) {
            tmp = readfile(repo_uri_file);
        }
        free(repo_uri_file);
    }
    if (!tmp) {
        char *fallback_file = build_string("%s/%s/sources.list.d/main", get_value("DESTDIR"), STORAGE);
        if (isfile(fallback_file)) {
            tmp = readfile(fallback_file);
        }
        free(fallback_file);
    }
    // Always keep a usable URI string, even if parsing or allocation failed.
    repo->uri = tmp ? strip(tmp) : strdup("");
    if (!repo->uri) {
        repo->uri = strdup("");
    }
    free(tmp);
    // Load packages
    repository_load_data(repo, inner, true);
    repository_load_data(repo, inner, false);
    free(inner);
}

visible bool repository_download_package(Repository *repo, const char *name, bool is_source) {
    if (repo == NULL) {
        return false;
    }
    // Get package from repository
    Package *p = repository_get(repo, name, is_source);
    if (p == NULL) {
        return false;
    }
    bool status = package_download(p, repo->uri);
    return status;
}
