#include <config.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <data/dependency.h>
#include <data/quarantine.h>
#include <data/repository.h>
#include <utils/array.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/jobs.h>
#include <utils/string.h>
#include <utils/yaml.h>

#include <utils/sysconf.h>

// Only remove package-relative paths that contain no ".." components.
static bool remove_path_is_safe(const char *path) {
    if (!path || path[0] == '\0' || path[0] == '/') {
        return false;
    }
    const char *p = path;
    while (*p) {
        while (*p == '/') {
            p++;
        }
        const char *start = p;
        while (*p && *p != '/') {
            p++;
        }
        if (p - start == 2 && start[0] == '.' && start[1] == '.') {
            return false;
        }
    }
    return true;
}

static void purge_empty_directories(const char *path) {
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", path);
    size_t len = strlen(path);
    // remove parent directories until failture
    for (int i = len - 1; i >= 0; i--) {
        if (dir[i] == '/') {
            dir[i] = '\0';
            debug("Purge: %s\n", dir);
            if (rmdir(dir) != 0) {
                return;
            }
        }
    }
}

static int remove_package(Package *pi) {
    // Get the destination directory from global variables
    char *destdir = variable_get_value(global->variables, "DESTDIR");

    // build strings
    char *files_path = build_string("%s/%s/files/%s", destdir, STORAGE, pi->name);
    char *links_path = build_string("%s/%s/links/%s", destdir, STORAGE, pi->name);
    char *metadata_path = build_string("%s/%s/metadata/%s.yaml", destdir, STORAGE, pi->name);
    int status = 0;

    if (!get_bool("without-files")) {
        FILE *files = fopen(files_path, "r");
        FILE *links = fopen(links_path, "r");
        if (!files || !links) {
            if (files)
                fclose(files);
            if (links)
                fclose(links);
            char *msg = build_string(_("Failed to open package file list for: %s\n"), pi->name ? pi->name : "");
            error_add(msg);
            free(msg);
            free(files_path);
            free(links_path);
            free(metadata_path);
            return 1;
        }
        array *arr = array_new();

        char line[PATH_MAX + 41];              // line buffer
        char tmp[PATH_MAX + strlen(destdir)];  // temporary buffer
        size_t len = 0;
        char **items = NULL;

        // Read each line from the files
        while (fgets(line, sizeof(line), files)) {
            // remove line newline char
            size_t line_len = strlen(line);
            while (line_len > 0 && line[line_len - 1] == '\n') {
                line[--line_len] = '\0';
            }
            // Skip malformed or unsafe manifest entries.
            if (strlen(line) <= 40 || !remove_path_is_safe(line + 41)) {
                continue;
            }
            // remove files
            line[40] = '/';
            snprintf(tmp, sizeof(tmp), "%s%s", destdir, line + 40);
            info(_("Removing: %s\n"), tmp);
            if (!isfile(tmp)) {
                continue;
            }
            array_add(arr, tmp);
        }
        // Read each line from the links
        while (fgets(line, sizeof(line), links)) {
            // remove line newline char
            size_t line_len = strlen(line);
            while (line_len > 0 && line[line_len - 1] == '\n') {
                line[--line_len] = '\0';
            }
            // calculate offset of link path - target separator
            size_t offset = 0;
            while (line[offset] && line[offset] != ' ') {
                offset++;
            }
            // Skip unsafe link targets as well as malformed lines.
            if (line[offset] == '\0' || !remove_path_is_safe(line)) {
                continue;
            }
            line[offset] = '\0';
            // remove links
            snprintf(tmp, sizeof(tmp), "%s/%s", destdir, line);
            info(_("Removing: %s\n"), tmp);
            if (!issymlink(tmp)) {
                continue;
            }
            array_add(arr, tmp);
        }
        items = array_get(arr, &len);
        for (size_t i = 0; i < len; i++) {
            if (unlink(items[i]) < 0) {
                char *err = build_string("Failed to remove %s", items[i]);
                perror(err);
                char *msg = build_string(_("Failed to remove file: %s\n"), items[i]);
                error_add(msg);
                free(msg);
                free(err);
                status = 1;
                goto free_remove_package;
            }
        }
        for (size_t i = 0; i < len; i++) {
            purge_empty_directories(items[i]);
        }
    free_remove_package:
        if (items) {
            for (size_t i = 0; i < len; i++) {
                free(items[i]);
            }
            free(items);
        }
        array_unref(arr);
        fclose(files);
        fclose(links);
        if (status != 0) {
            free(files_path);
            free(links_path);
            free(metadata_path);
            return status;
        }
    }

    if (!get_bool("without-metadata")) {
        if (unlink(files_path) < 0) {
            perror("Failed to remove file list");
            error_add(_("Failed to remove package file list.\n"));
        }
        if (unlink(links_path) < 0) {
            perror("Failed to remove symlink list");
            error_add(_("Failed to remove package symlink list.\n"));
        }
        if (unlink(metadata_path) < 0) {
            perror("Failed to remove metadata");
            error_add(_("Failed to remove package metadata.\n"));
        }
        char *sysconf_path = build_string("%s/%s/sysconf/%s", destdir, STORAGE, pi->name);
        if (sysconf_path) {
            if (isdir(sysconf_path)) {
                remove_all(sysconf_path);
            }
            free(sysconf_path);
        }
    }
    free(files_path);
    free(links_path);
    free(metadata_path);
    return status;
}

static void collect_unsafe_packages(array *names) {
    char *destdir = get_value("DESTDIR");
    char *metadata_dir = build_string("%s/%s/metadata", destdir, STORAGE);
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
                char *unsafe = yaml_get_value(pkg->metadata, "unsafe");
                if (unsafe && iseq(unsafe, "true")) {
                    array_add(names, name);
                }
                free(unsafe);
            }
            if (pkg) {
                package_unref(pkg);
            }
            free(name);
        }
        free(entries[i]);
    }
    free(entries);
    free(metadata_dir);
}

static int remove_main(char **args) {
    int status = 0;
    array *targets = array_new();
    if (get_bool("unsafe")) {
        collect_unsafe_packages(targets);
    }
    for (size_t r = 0; args && args[r]; r++) {
        array_add(targets, args[r]);
    }
    size_t count = 0;
    char **names = array_get(targets, &count);
    if (count > 0) {
        // Run package lifecycle hooks (OPERATION=prerm) before removing.
        int prerm_status = sysconf_run_phase("prerm", args);
        if (prerm_status != 0) {
            for (size_t r = 0; r < count; r++) {
                free(names[r]);
            }
            free(names);
            array_unref(targets);
            return prerm_status;
        }
    }
    for (size_t r = 0; r < count; r++) {
        jobs *j = jobs_new();
        Package **pkgs = resolve_reverse_dependency(names[r]);
        if (pkgs && pkgs[0]) {
            for (size_t i = 0; pkgs[i]; i++) {
                jobs_add(j, (callback) remove_package, (void *) pkgs[i], NULL);
            }
        } else {
            status = 1;
        }
        jobs_run(j);
        if (j->failed) {
            status = 1;
        }
        jobs_unref(j);
        resolve_end(NULL);
    }
    if (status == 0) {
        int postrm_status = sysconf_run_phase("postrm", args);
        if (postrm_status != 0) {
            status = postrm_status;
        }
    }
    for (size_t r = 0; r < count; r++) {
        free(names[r]);
    }
    free(names);
    array_unref(targets);
    return status;
}

void remove_init(OperationManager *manager) {
    Operation op;
    op.name = "remove";
    op.alias = "rm:del:unmerge";
    op.description = _("Remove package");
    op.min_args = 0;
    op.help = help_new();
    help_add_parameter(op.help, "--ignore-dependency", _("disable dependency check"));
    help_add_parameter(op.help, "--without-files", _("do not remove files from filesystem"));
    help_add_parameter(op.help, "--unsafe", _("remove all unsafe packages"));
    help_add_parameter(op.help, "--without-metadata", _("do not remove package database records"));
    help_add_parameter(op.help, "--ignore-sysconf", _("disable sysconf triggers"));
    help_add_string(op.help, _("PACKAGE... : packages to remove"));
    op.call = (callback) remove_main;
    operation_register(manager, op);
}
