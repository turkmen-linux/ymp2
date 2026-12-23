#include <config.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <data/repository.h>
#include <utils/array.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/process.h>
#include <utils/string.h>

static Package **resolved;
static size_t resolved_count = 0;
static size_t resolved_total = 0;

// Global variables for repositories, resolved dependencies, and cache
static Repository **repos;
static array *cache;
size_t depth = 0;  // Variable to track the depth of dependency resolution
static bool resolve_failed = false;

visible char **get_group_packages(const char *name) {
    info(_("Resolving group: %s (depth: %d)\n"), name, depth);
    array *res = array_new();
    Package *pi = package_new();
    // Make sure both temporary containers were allocated before using them.
    if (!res || !pi) {
        array_unref(res);
        package_unref(pi);
        return NULL;
    }
    pi->is_virtual = true;
    for (size_t i = 0; repos[i]; i++) {
        for (size_t j = 0; j < repos[i]->package_count; j++) {
            if (strcmp(name + 1, "universe") == 0) {
                array_add(res, repos[i]->packages[j]->name);
            } else if (strcmp(name + 1, "world") == 0) {
                free((char *) pi->name);
                pi->name = strdup(repos[i]->packages[j]->name);
                if (pi->name && package_is_installed(pi)) {
                    array_add(res, repos[i]->packages[j]->name);
                }
            } else {
                for (size_t g = 0;
                     repos[i]->packages[j]->groups && repos[i]->packages[j]->groups[g];
                     g++) {
                    const char *grp = repos[i]->packages[j]->groups[g];
                    size_t l1 = strlen(name) - 1;
                    size_t l2 = strlen(grp);
                    if (l2 < l1) {
                        // len(grp) < len(name)
                        continue;
                    } else if (l1 == l2 && strncmp(grp, name + 1, l1) == 0) {
                        // len(grp) == len(name)
                        debug("grp: %s\n", grp);
                        array_add(res, repos[i]->packages[j]->name);
                    } else if (strncmp(grp, name + 1, l1) == 0 && grp[l1] == '.') {
                        // len(grp) > len(name) and grp[len(name)] == '.'
                        array_add(res, repos[i]->packages[j]->name);
                        debug("name: %s grp: %s l1:%ld l2:%ld\n", name, grp, l1, l2);
                    }
                }
            }
        }
    }
    package_unref(pi);
    size_t len;
    char **ret = array_get(res, &len);
    array_unref(res);
    return ret;
}

static bool package_is_upgrade(Package *candidate, Package *installed);

// Return the next trimmed '|' alternative from a dependency expression.
static char *dependency_next_alternative(const char **cursor) {
    if (!cursor || !*cursor) {
        return NULL;
    }
    const char *start = *cursor;
    const char *bar = strchr(start, '|');
    size_t len = bar ? (size_t) (bar - start) : strlen(start);
    *cursor = bar ? bar + 1 : NULL;
    char *raw = calloc(len + 1, sizeof(char));
    if (!raw) {
        return NULL;
    }
    memcpy(raw, start, len);
    char *result = strip(raw);
    free(raw);
    return result;
}

visible bool dependency_is_installed(const char *dependency) {
    if (!dependency) {
        return false;
    }
    const char *cursor = dependency;
    char *alt = NULL;
    while ((alt = dependency_next_alternative(&cursor)) != NULL) {
        bool installed = false;
        if (alt[0] != '\0' && alt[0] != '@') {
            Package dep = { 0 };
            dep.name = alt;
            installed = package_is_installed(&dep);
        }
        free(alt);
        if (installed) {
            return true;
        }
    }
    return false;
}

visible bool dependency_in_repositories(Repository **repo_list,
                                        const char *dependency,
                                        bool is_source) {
    if (!dependency) {
        return false;
    }
    Repository **list = repo_list ? repo_list : repos;
    if (!list) {
        return false;
    }
    const char *cursor = dependency;
    char *alt = NULL;
    while ((alt = dependency_next_alternative(&cursor)) != NULL) {
        bool found = false;
        if (alt[0] != '\0' && alt[0] != '@') {
            for (size_t i = 0; list[i]; i++) {
                if (repository_get(list[i], alt, is_source)) {
                    found = true;
                    break;
                }
            }
        }
        free(alt);
        if (found) {
            return true;
        }
    }
    return false;
}

visible bool dependency_contains(const char *dependency, const char *name) {
    if (!dependency || !name) {
        return false;
    }
    const char *cursor = dependency;
    char *alt = NULL;
    bool found = false;
    while ((alt = dependency_next_alternative(&cursor)) != NULL) {
        if (iseq(alt, name)) {
            found = true;
        }
        free(alt);
        if (found) {
            return true;
        }
    }
    return false;
}

// Select the concrete package name for a dependency expression. Installed
// alternatives win left-to-right, then repository alternatives left-to-right,
// finally the first alternative is returned so callers can report the
// original dependency expression as unsatisfied.
static char *dependency_select_name(const char *dependency,
                                    Repository **repo_list, bool emerge) {
    if (!dependency) {
        return NULL;
    }
    // First pass: installed alternatives.
    const char *cursor = dependency;
    char *alt = NULL;
    char *first = NULL;
    while ((alt = dependency_next_alternative(&cursor)) != NULL) {
        if (alt[0] == '\0') {
            free(alt);
            continue;
        }
        if (!first) {
            first = strdup(alt);
        }
        if (alt[0] != '@') {
            Package dep = { 0 };
            dep.name = alt;
            if (package_is_installed(&dep)) {
                free(first);
                return alt;
            }
        }
        free(alt);
    }
    // Second pass: repository alternatives.
    Repository **list = repo_list ? repo_list : repos;
    if (list) {
        cursor = dependency;
        while ((alt = dependency_next_alternative(&cursor)) != NULL) {
            if (alt[0] == '\0' || alt[0] == '@') {
                free(alt);
                continue;
            }
            for (size_t i = 0; list[i]; i++) {
                if (repository_get(list[i], alt, emerge)) {
                    free(first);
                    return alt;
                }
            }
            free(alt);
        }
    }
    return first;
}

visible char *dependency_select_available(const char *dependency,
                                          Repository **repo_list,
                                          bool is_source) {
    return dependency_select_name(dependency, repo_list, is_source);
}

// Recursive function to resolve dependencies for a given package name
static void resolve_dependency_fn(char *name, bool emerge) {
    // If the package is already in the cache, return to avoid reprocessing
    if (array_has(cache, name)) {
        return;
    }

    // Add the package to the cache to avoid reprocessing in the future
    array_add(cache, name);

    // Log the current package being searched and the depth level
    info(_("Searching: %s (depth: %d)\n"), name, depth);

    if (name[0] == '@') {
        char **grp_pkgs = get_group_packages(name);
        if (grp_pkgs) {
            for (size_t i = 0; grp_pkgs[i]; i++) {
                resolve_dependency_fn(grp_pkgs[i], emerge);
                free(grp_pkgs[i]);
            }
            free(grp_pkgs);
        }
        return;
    }

    char *selected = dependency_select_name(name, repos, emerge);
    if (!selected) {
        if (!get_bool("ignore-satisfied")) {
            resolve_failed = true;
            char *msg = build_string(_("Package is not satisfied from repository: %s\n"), name);
            error_add(msg);
            free(msg);
        }
        return;
    }
    if (!iseq(selected, name)) {
        if (array_has(cache, selected)) {
            free(selected);
            return;
        }
        array_add(cache, selected);
    }
    bool selected_installed = false;
    {
        Package dep = { 0 };
        dep.name = selected;
        selected_installed = package_is_installed(&dep);
    }

    // Iterate through the repositories to find the best matching package
    Package *best = NULL;
    for (size_t i = 0; repos[i]; i++) {
        Package *p = repository_get(repos[i], selected, emerge);  // Get the package from the repository
        if (!p) {
            continue;  // If the package is not found, continue to the next repository
        }
        if (!best || package_is_upgrade(p, best)) {
            best = p;
        }
    }
    if (best) {
        depth++;  // Increase the depth for the current package
        // Recursively resolve dependencies for each dependency of the package
        if (!get_bool("ignore-dependency")) {
            for (size_t j = 0; best->dependencies && best->dependencies[j]; j++) {
                resolve_dependency_fn(best->dependencies[j], emerge);
            }
        }
        depth--;  // Decrease the depth after processing all dependencies

        // Log the resolved package and current depth
        info(_("Resolved: %s (depth: %d)\n"), selected, depth);

        // Check list length reallocate if needed
        if (resolved_count + 1 >= resolved_total) {
            size_t new_total = resolved_total + 1024;
            Package **tmp = realloc(resolved, sizeof(Package *) * new_total);
            // Abort resolution instead of losing the old buffer or overflowing.
            if (!tmp) {
                resolve_failed = true;
                error_add("Memory allocation failed while resolving dependencies.\n");
                free(selected);
                return;
            }
            resolved = tmp;
            resolved_total = new_total;
        }
        // Add the resolved package to the list of resolved packages
        resolved[resolved_count] = best;
        resolved_count++;
    } else if (!selected_installed && !get_bool("ignore-satisfied")) {
        resolve_failed = true;
        char *msg = build_string(_("Package is not satisfied from repository: %s\n"), name);
        error_add(msg);
        free(msg);
    }
    free(selected);
}

// Recursive function to resolve dependencies for a given package name
static void resolve_reverse_dependency_fn(char *name) {
    // If the package is already in the cache, return to avoid reprocessing
    if (array_has(cache, name)) {
        return;
    }

    // Add the package to the cache to avoid reprocessing in the future
    array_add(cache, name);

    // Log the current package being searched and the depth level
    info(_("Searching: %s (depth: %d)\n"), name, depth);

    // Check list length reallocate if needed
    if (resolved_count + 1 >= resolved_total) {
        size_t new_total = resolved_total + 1024;
        Package **tmp = realloc(resolved, sizeof(Package *) * new_total);
        // Abort if the result list cannot grow.
        if (!tmp) {
            error_add("Memory allocation failed while resolving dependencies.\n");
            return;
        }
        resolved = tmp;
        resolved_total = new_total;
    }
    Package *pkg = package_new();
    if (!pkg || !package_load_from_installed(pkg, name)) {
        warning(_("Package is not installed: %s\n"), name);
        char *msg = build_string(_("Package is not installed: %s\n"), name);
        error_add(msg);
        free(msg);
        package_unref(pkg);
        return;
    }
    // Add the resolved package to the list of resolved packages
    resolved[resolved_count] = pkg;
    resolved_count++;
    if (get_bool("ignore-dependency")) {
        return;
    }

    // load installed package object
    char *metadata_dir = build_string("%s/%s/metadata", get_value("DESTDIR"), STORAGE);
    char **packages = listdir(metadata_dir);
    depth++;  // Increase the depth for the current package
    for (size_t i = 0; packages[i]; i++) {
        if (!endswith(packages[i], ".yaml")) {
            free(packages[i]);
            continue;
        }
        Package *pi = package_new();
        packages[i][strlen(packages[i]) - 5] = '\0';
        if (!pi || !package_load_from_installed(pi, packages[i])) {
            warning(_("Installed package is broken: %s\n"), packages[i]);
            package_unref(pi);
            free(packages[i]);
            continue;
        }
        for (size_t j = 0; pi->dependencies && pi->dependencies[j]; j++) {
            const char *expr = pi->dependencies[j];
            if (!dependency_contains(expr, name)) {
                continue;
            }
            // If another alternative of the same dependency is still installed,
            // this package remains satisfied after removing the target.
            bool other_installed = false;
            const char *cursor = expr;
            char *alt = NULL;
            while ((alt = dependency_next_alternative(&cursor)) != NULL) {
                if (alt[0] != '\0' && alt[0] != '@' && !iseq(alt, name)) {
                    Package dep = { 0 };
                    dep.name = alt;
                    if (package_is_installed(&dep)) {
                        other_installed = true;
                    }
                }
                free(alt);
                if (other_installed) {
                    break;
                }
            }
            if (!other_installed) {
                resolve_reverse_dependency_fn(packages[i]);
            }
        }
        package_unref(pi);
        free(packages[i]);
    }
    free(packages);
    free(metadata_dir);
    depth--;  // Decrease the depth after processing all dependencies

    // Log the resolved package and current depth
    info(_("Resolved: %s (depth: %d)\n"), name, depth);
}

static bool package_is_upgrade(Package *candidate, Package *installed) {
    if (!candidate || !installed) {
        return false;
    }
    return candidate->release > installed->release;
}

visible char **resolve_upgrade(Repository **repos) {
    // load installed package object
    bool emerge = !get_bool("no-emerge");
    char *metadata_dir = build_string("%s/%s/metadata", get_value("DESTDIR"), STORAGE);
    char **packages = listdir(metadata_dir);
    array *need_upgrade = array_new();
    for (size_t j = 0; packages && packages[j]; j++) {
        if (!endswith(packages[j], ".yaml")) {
            continue;
        }
        size_t name_len = strlen(packages[j]) - 5;
        char *name = calloc(name_len + 1, sizeof(char));
        if (!name) {
            continue;
        }
        memcpy(name, packages[j], name_len);
        Package *installed = package_new();
        if (!installed || !package_load_from_installed(installed, name)) {
            package_unref(installed);
            free(name);
            continue;
        }
        Package *candidate = NULL;
        for (size_t i = 0; repos && repos[i]; i++) {
            Package *p = repository_get(repos[i], name, emerge);
            if (!p) {
                continue;
            }
            if (!candidate || package_is_upgrade(p, candidate)) {
                candidate = p;
            }
        }
        if (candidate && package_is_upgrade(candidate, installed)) {
            info(_("%s needs upgrade\n"), name);
            array_add(need_upgrade, candidate->name);
        }
        package_unref(installed);
        free(name);
    }
    for (size_t j = 0; packages && packages[j]; j++) {
        free(packages[j]);
    }
    free(packages);
    char **ret = array_get(need_upgrade, NULL);
    array_unref(need_upgrade);
    return ret;
}

// Function to initialize the resolution process
visible Repository **resolve_begin() {

    if (repos) {
        return repos;
    }

    // Build the path to the repository index
    char *repodir = build_string("%s/%s/index", get_value("DESTDIR"), STORAGE);
    char **dirs = listdir(repodir);  // List the directories in the repository
    if (!dirs) {
        free(repodir);
        return NULL;
    }

    size_t i = 0;
    size_t j = 0;
    // Count the number of repositories
    while (dirs[i]) {
        if (!endswith(dirs[i], ".yaml")) {
            i++;
            continue;
        }
        j++;
        i++;
    }
    if (j == 0) {
        warning(_("Repository list is empty.\n"));
        error_add(_("Repository list is empty.\n"));
        for (size_t k = 0; dirs[k]; k++) {
            free(dirs[k]);
        }
        free(dirs);
        free(repodir);
        return NULL;
    }
    // Allocate memory for the repository pointers
    repos = calloc(j + 1, sizeof(Repository *));
    i = 0;
    j = 0;
    // Load each repository from the index
    while (dirs[i]) {
        if (!endswith(dirs[i], ".yaml")) {
            i++;
            continue;
        }
        char *index = build_string("%s/%s", repodir, dirs[i]);
        repos[j] = repository_new();  // Create a new repository instance
        if (repos[j]) {
            repository_load_from_index(repos[j], index);  // Load the repository data
        }
        i++;
        j++;
        free(index);
    }

    // Free the directory list and the repository directory string
    for (size_t k = 0; dirs[k]; k++) {
        free(dirs[k]);
    }
    free(dirs);
    free(repodir);
    return repos;
}

// Function to clean up resources after dependency resolution
visible void resolve_end(Repository **frepos) {
    // Free packages not owned by any repository (created by resolve_reverse_dependency_fn)
    // before freeing repositories, whose packages are referenced by resolved[].
    if (resolved) {
        for (size_t i = 0; i < resolved_count; i++) {
            if (resolved[i] && resolved[i]->repo == NULL) {
                package_unref(resolved[i]);
            }
        }
        free(resolved);  // Free the resolved dependencies array
        resolved = NULL;
    }
    resolved_count = 0;
    // Unreference and free each repository
    if (frepos) {
        for (size_t i = 0; frepos[i]; i++) {
            repository_unref(frepos[i]);
        }
        free(frepos);  // Free the repository pointer array
        repos = NULL;
    }
    array_unref(cache);  // Unreference the cache array
    cache = NULL;
}

// Public function to resolve dependencies for a given package name
visible Package **resolve_dependency(char *name) {
    size_t begin_time = get_epoch();
    if (repos == NULL) {
        print(_("Failed to resolve dependencies.\n"));
        error_add(_("Failed to resolve dependencies.\n"));
        return NULL;  // Dont resolve package if repository list is empty
    }
    if (resolved != NULL) {
        for (size_t i = 0; i < resolved_count; i++) {
            if (resolved[i] && resolved[i]->repo == NULL) {
                package_unref(resolved[i]);
            }
        }
        free(resolved);
    }
    resolved = calloc(1024, sizeof(Package *));  // Create a new array for resolved packages
    if (!resolved) {
        error_add("Memory allocation failed while resolving dependencies.\n");
        return NULL;
    }
    resolved_count = 0;     // reset resolve count
    resolved_total = 1024;  // capacity must match the allocation above
    if (cache) {
        array_unref(cache);
    }
    cache = array_new();  // Create a new array for caching resolved packages
    if (!cache) {
        free(resolved);
        resolved = NULL;
        return NULL;
    }
    resolve_failed = false;

    resolve_dependency_fn(name, !get_bool("no-emerge"));  // Resolve dependencies recursively
    resolved[resolved_count] = NULL;                      // NULL terminate the resolved list
    info(_("Dependencies resolved in %d µs\n"), get_epoch() - begin_time);
    if (resolve_failed) {
        return NULL;
    }
    return resolved;  // Return the array of resolved dependencies
}

// Public function to resolve reverse dependencies for a given package name
visible Package **resolve_reverse_dependency(char *name) {
    size_t begin_time = get_epoch();
    if (resolved != NULL) {
        for (size_t i = 0; i < resolved_count; i++) {
            if (resolved[i] && resolved[i]->repo == NULL) {
                package_unref(resolved[i]);
            }
        }
        free(resolved);
    }
    resolved = calloc(1024, sizeof(Package *));  // Create a new array for resolved packages
    if (!resolved) {
        error_add("Memory allocation failed while resolving dependencies.\n");
        return NULL;
    }
    resolved_count = 0;     // reset resolve count
    resolved_total = 1024;  // capacity must match the allocation above
    if (cache) {
        array_unref(cache);
    }
    cache = array_new();  // Create a new array for caching resolved packages
    if (!cache) {
        free(resolved);
        resolved = NULL;
        return NULL;
    }
    info(_("Reverse dependencies resolved in %d µs\n"), get_epoch() - begin_time);
    resolve_reverse_dependency_fn(name);
    resolved[resolved_count] = NULL;
    return resolved;  // Return the array of resolved dependencies
}
