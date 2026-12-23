#include <config.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <utils/array.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/jobs.h>
#include <utils/process.h>
#include <utils/string.h>

// Job callback: run pkgconf for one package name and check whether it resolves.
static int pkgconf_callback(void *args) {
    char *name = (char *) args;
    pid_t pid = fork();
    if (pid == 0) {
        const FILE *fp = freopen("/dev/null", "w", stdout);
        if (fp == NULL) {
            perror("freopen");
            // Use _exit in the forked child to avoid flushing parent buffers.
            _exit(1);
        }
        char *cmd[] = { which("pkgconf"), name, "--libs", "--cflags", NULL };
        _exit(run_args(cmd));
    }
    int status;
    waitpid(pid, &status, 0);
    return status;
}

// Check all .pc files in standard pkg-config directories in parallel.
static int pkgconf_check() {
    char *dirs[] = {
        "/usr/lib/pkgconfig",
        "/lib/pkgconfig",
        "/usr/share/pkgconfig",
        NULL
    };
    for (size_t i = 0; dirs[i]; i++) {
        char **files = listdir(dirs[i]);
        jobs *job = jobs_new();
        for (size_t j = 0; files[j]; j++) {
            // Skip hidden files and strip the ".pc" suffix for pkgconf.
            if (files[j][0] == '.') {
                continue;
            }
            if (strlen(files[j]) > 3) {
                files[j][strlen(files[j]) - 3] = '\0';
            }
            jobs_add(job, (callback) pkgconf_callback, files[j], NULL);
        }
        jobs_run(job);
        jobs_unref(job);
        for (size_t j = 0; files[j]; j++) {
            free(files[j]);
        }
        free(files);
    }
    return 0;
}

// Global sorted list of installed library basenames for binary-search checks.
static array *installed_libs;
static pthread_mutex_t revdep_lock = PTHREAD_MUTEX_INITIALIZER;

// qsort/bsearch comparator for library name strings.
static int lib_compare(const void *a, const void *b) {
    return strcmp(*(const char *const *) a, *(const char *const *) b);
}

// Recursively add all file basenames under dir to installed_libs.
static void libs_add_dir(const char *dir) {
    debug("collect libraries: %s\n", dir);
    char **files = find(dir);
    for (size_t i = 0; files[i]; i++) {
        char *base = strrchr(files[i], '/');
        array_add(installed_libs, base ? base + 1 : files[i]);
        free(files[i]);
    }
    free(files);
}

// Scan standard library directories, deduplicate, and sort installed_libs.
// Symlinked top-level directories are skipped to avoid scanning aliases.
static void libs_build(void) {
    char *dirs[] = {
        "/lib",
        "/lib64",
        "/usr/lib",
        "/usr/lib64",
        "/usr/local/lib",
        "/usr/local/lib64",
        "/usr/libexec",
        NULL
    };
    installed_libs = array_new();
    for (size_t i = 0; dirs[i]; i++) {
        if (isdir(dirs[i]) && !issymlink(dirs[i])) {
            libs_add_dir(dirs[i]);
        }
    }
    array_uniq(installed_libs);
    array_sort(installed_libs);
}

// Binary-search installed_libs; returns true defensively if the list was not
// built so callers do not report false missing-library errors.
static bool lib_installed(const char *lib) {
    if (installed_libs == NULL) {
        return true;
    }
    return bsearch(&lib, installed_libs->data, installed_libs->size,
                   sizeof(char *), lib_compare) != NULL;
}

// Parse readelf -d output and return unique DT_NEEDED library names.
static char **collect_needed_libs(const char *file) {
    array *result = array_new();
    if (!result || !file || !is_elf(file)) {
        if (result) {
            array_unref(result);
        }
        return calloc(1, sizeof(char *));
    }
    char *cmd[] = { (char *) "readelf", (char *) "-d", (char *) file, NULL };
    char *output = getoutput_unshare(cmd, 0);
    if (output) {
        char **lines = split(output, "\n");
        for (size_t i = 0; lines && lines[i]; i++) {
            if (!strstr(lines[i], "NEEDED")) {
                free(lines[i]);
                continue;
            }
            char *open = strchr(lines[i], '[');
            char *close = open ? strchr(open, ']') : NULL;
            if (open && close) {
                *close = '\0';
                if (!array_has(result, open + 1)) {
                    array_add(result, open + 1);
                }
            }
            free(lines[i]);
        }
        free(lines);
        free(output);
    }
    char **ret = array_get(result, NULL);
    array_unref(result);
    return ret ? ret : calloc(1, sizeof(char *));
}

// Resolve a needed soname to its full path using a cached ldconfig listing.
static char *resolve_library_path(const char *name) {
    static char *ldcache = NULL;
    if (!name) {
        return NULL;
    }
    if (ldcache == NULL) {
        char *cmd1[] = { (char *) "ldconfig", (char *) "-p", NULL };
        ldcache = getoutput_unshare(cmd1, 0);
        if (!ldcache || ldcache[0] == '\0') {
            free(ldcache);
            char *cmd2[] = { (char *) "/sbin/ldconfig", (char *) "-p", NULL };
            ldcache = getoutput_unshare(cmd2, 0);
        }
    }
    if (ldcache) {
        char **lines = split(ldcache, "\n");
        for (size_t i = 0; lines && lines[i]; i++) {
            if (strstr(lines[i], name)) {
                char *arrow = strstr(lines[i], "=>");
                if (arrow) {
                    char *path = strip(arrow + 2);
                    free(lines[i]);
                    for (size_t j = i + 1; lines && lines[j]; j++) {
                        free(lines[j]);
                    }
                    free(lines);
                    return path;
                }
            }
        }
        for (size_t i = 0; lines && lines[i]; i++) {
            free(lines[i]);
        }
        free(lines);
    }
    return strdup(name);
}

// Resolve all DT_NEEDED entries of an ELF file to library paths.
static char **detect_file_dependencies(const char *path) {
    array *deps = array_new();
    char **needed = collect_needed_libs(path);
    for (size_t i = 0; needed && needed[i]; i++) {
        char *resolved = resolve_library_path(needed[i]);
        if (resolved && !array_has(deps, resolved)) {
            array_add(deps, resolved);
        }
        free(resolved);
        free(needed[i]);
    }
    free(needed);
    char **ret = array_get(deps, NULL);
    array_unref(deps);
    return ret ? ret : calloc(1, sizeof(char *));
}

// Operation callback: print resolved library dependencies for each file arg.
static int detect_file_dep_main(char **args) {
    for (size_t i = 0; args && args[i]; i++) {
        char **deps = detect_file_dependencies(args[i]);
        for (size_t j = 0; deps && deps[j]; j++) {
            print("%s\n", deps[j]);
            free(deps[j]);
        }
        free(deps);
    }
    return 0;
}

// Inspect the installed package's file manifest (40-char hash + path lines)
// and collect the libraries required by the ELF files it owns.
static int detect_dep_main(char **args) {
    int status = 0;
    for (size_t i = 0; args && args[i]; i++) {
        char *manifest = build_string("%s/%s/files/%s", get_value("DESTDIR"),
                                      STORAGE, args[i]);
        if (!isfile(manifest)) {
            char *msg = build_string(_("%s is not an installed package.\n"), args[i]);
            error_add(msg);
            free(msg);
            free(manifest);
            status = 1;
            continue;
        }
        char *data = readfile(manifest);
        array *deps = array_new();
        if (data) {
            char **lines = split(data, "\n");
            for (size_t j = 0; lines && lines[j]; j++) {
                if (strlen(lines[j]) > 41) {
                    char *rel = lines[j] + 41;
                    // Ignore manifest paths that could escape the installed root.
                    if (rel[0] == '/' || strstr(rel, "../") != NULL ||
                        strcmp(rel, "..") == 0) {
                        continue;
                    }
                    char *full = build_string("%s/%s", get_value("DESTDIR"), rel);
                    if (full && is_elf(full)) {
                        char **fdeps = detect_file_dependencies(full);
                        for (size_t k = 0; fdeps && fdeps[k]; k++) {
                            if (!array_has(deps, fdeps[k])) {
                                array_add(deps, fdeps[k]);
                            }
                            free(fdeps[k]);
                        }
                        free(fdeps);
                    }
                    free(full);
                }
                free(lines[j]);
            }
            free(lines);
            free(data);
        }
        free(manifest);
        char **list = array_get(deps, NULL);
        array_unref(deps);
        for (size_t j = 0; list && list[j]; j++) {
            print("%s%s", list[j], list[j + 1] ? " " : "\n");
            free(list[j]);
        }
        free(list);
    }
    return status;
}

// Job callback: inspect one ELF file's DT_NEEDED entries and warn about any
// library not present in the installed_libs index. Warnings are serialized.
static int readelf_callback(void *args) {
    char *file = (char *) args;
    const char *cmd[] = { "readelf", "-d", file, NULL };
    char *output = getoutput_unshare((char **) cmd, 0);
    if (output == NULL) {
        return 0;
    }
    array *missing = NULL;
    char **lines = split(output, "\n");
    for (size_t i = 0; lines[i]; i++) {
        if (strstr(lines[i], "NEEDED")) {
            size_t cur = 0;
            bool found = false;
            for (size_t j = 0; lines[i][j]; j++) {
                if (lines[i][j] == '[') {
                    cur = j + 1;
                    found = true;
                } else if (lines[i][j] == ']') {
                    lines[i][j] = '\0';
                    break;
                }
            }
            if (found && !lib_installed(lines[i] + cur)) {
                if (missing == NULL) {
                    missing = array_new();
                }
                array_add(missing, lines[i] + cur);
            }
        }
        free(lines[i]);
    }
    info(_("Checking file: %s\n"), file);
    free(output);
    free(lines);
    if (missing != NULL) {
        pthread_mutex_lock(&revdep_lock);
        size_t len;
        char **list = array_get(missing, &len);
        for (size_t i = 0; i < len; i++) {
            warning(_("Missing library: %s from %s\n"), list[i], file);
            free(list[i]);
        }
        free(list);
        pthread_mutex_unlock(&revdep_lock);
        array_unref(missing);
    }
    return 0;
}

// Parallel broken-library check over ELF binaries in standard bin/lib dirs.
static int readelf_check() {
    libs_build();
    char *dirs[] = {
        "/usr/bin/",
        "/usr/lib/",
        "/bin/",
        "/lib/",
        NULL
    };
    for (size_t i = 0; dirs[i]; i++) {
        char **files = find(dirs[i]);
        jobs *job = jobs_new();
        for (size_t j = 0; files[j]; j++) {
            if (files[j][0] == '.') {
                continue;
            }
            if (issymlink(files[j])) {
                continue;
            }
            if (!is_elf(files[j])) {
                continue;
            }
            jobs_add(job, (callback) readelf_callback, files[j], NULL);
        }
        jobs_run(job);
        jobs_unref(job);
        for (size_t j = 0; files[j]; j++) {
            free(files[j]);
        }
        free(files);
    }
    array_unref(installed_libs);
    installed_libs = NULL;
    return 0;
}

// Dispatch between pkg-config, file-dependency, package-dependency, and ELF
// library checks.
static int revdep_main(void **args) {
    char **argv = (char **) args;
    if (get_bool("pkgconfig")) {
        pkgconf_check();
    } else if (get_bool("detect-file-dep")) {
        return detect_file_dep_main(argv);
    } else if (get_bool("detect-dep")) {
        return detect_dep_main(argv);
    } else {
        readelf_check();
    }
    return 0;
}

// Register the "revdep-rebuild" operation and its CLI options.
void revdep_init(OperationManager *manager) {
    Operation op;
    op.name = "revdep-rebuild";
    op.alias = "rbd:cr";
    op.description = _("Check library for broken links.");
    op.min_args = 0;
    op.help = help_new();
    help_add_parameter(op.help, "--pkgconfig", _("check pkgconfig files instead of ELF binaries"));
    help_add_parameter(op.help, "--detect-dep", _("detect package dependencies"));
    help_add_parameter(op.help, "--detect-file-dep", _("detect file dependencies"));
    op.call = (callback) revdep_main;
    operation_register(manager, op);
}
