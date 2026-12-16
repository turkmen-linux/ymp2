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

    if (len == 0) {
        free(areas);
        return;
    }
    debug("loaded: %d\n", len);

    // Reallocate package storage
    repo->packages = realloc(repo->packages, (repo->package_count + len) * sizeof(Package *));
    if (!repo->packages) {
        color_print(BOLD, COLOR_RED, "Memory allocation failed: %ld packages.\n", repo->package_count + len);
        for (int i = 0; i < len; i++)
            free(areas[i]);
        free(areas);
        return;  // Handle memory allocation failure
    }

    // Load packages
    for (int i = 0; i < len && areas[i]; i++) {
        repo->packages[repo->package_count] = package_new();
        repo->packages[repo->package_count]->is_virtual = true;
        repo->packages[repo->package_count]->repo = (void *) repo;
        if (repo->packages[repo->package_count] == NULL) {
            print(_("Failed to create new package.\n"));
            continue;
        }
        package_load_from_metadata(repo->packages[repo->package_count], areas[i], is_source);
        repo->package_count++;
    }
}

visible Package *repository_get(Repository *repo, const char *name, bool is_source) {
    if (repo == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < repo->package_count; i++) {
        if (repo->packages[i]->is_source != is_source) {
            continue;
        }
        if (strcmp(repo->packages[i]->name, name) == 0) {
            debug("Found package: %s\n", name);
            return repo->packages[i];
        }
    }
    debug("Not found package: %s\n", name);
    return NULL;
}

visible void repository_load_from_index(Repository *repo, const char *index) {
    debug("Load from index: %s\n", index);
    // Read index
    char *data = readfile(index);
    if (data) {
        repository_load_from_data(repo, data);
        free(data);
    }
}

visible void repository_load_from_data(Repository *repo, const char *data) {
    debug("Load from data len:%d\n", strlen(data));
    if (repo == NULL) {
        return;
    }
    // Get URI
    char *inner = yaml_get_area(data, "index");
    repo->name = yaml_get_value(inner, "name");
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
    repo->uri = tmp ? strip(tmp) : strdup("");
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
