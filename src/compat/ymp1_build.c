#include <config.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <data/build.h>
#include <utils/archive.h>
#include <utils/array.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/hash.h>
#include <utils/process.h>
#include <utils/string.h>

#include "ymp1_bridge.h"

static void bridge_free_string_list(char **list) {
    if (!list) {
        return;
    }
    for (size_t i = 0; list[i]; i++) {
        free(list[i]);
    }
    free(list);
}

static bool legacy_no_src = false;

bool ymp1b_legacy_no_src(void) {
    return legacy_no_src;
}

void ymp1b_legacy_no_src_reset(void) {
    legacy_no_src = false;
}

static void legacy_add_dep(array *deps, const char *dep) {
    if (dep && dep[0] != '\0') {
        array_add(deps, dep);
    }
}

bool ymp1b_builder_create_metadata_paths(const char *ctx, const char *src_path,
                                         const char *build_path,
                                         char **package_name) {
    if (package_name) {
        *package_name = NULL;
    }
    if (!build_path) {
        return false;
    }
    char *metadata = ymp1b_build_metadata_paths(ctx, src_path, build_path);
    if (!metadata) {
        metadata = strdup("");
    }
    char *srcdata = ymp1b_yaml_get_area(metadata, "ymp.source");
    if (!srcdata) {
        srcdata = strdup("");
    }
    char *name = ymp1b_yaml_get_value(srcdata, "name");
    char *version = ymp1b_yaml_get_value(srcdata, "version");
    char *release = ymp1b_yaml_get_value(srcdata, "release");
    char *description = ymp1b_yaml_get_value(srcdata, "description");
    if (!name) {
        name = strdup("");
    }
    if (!version) {
        version = strdup("");
    }
    if (!release) {
        release = strdup("");
    }
    if (!description) {
        description = strdup("");
    }

    legacy_no_src = false;
    if (!ymp1b_yaml_has_area(srcdata, "archive")) {
        legacy_no_src = true;
        const char *warn = "Source array is not defined.\n";
        print_fn(NULL, NULL, 0, WARNING, "%s", warn);
    }

    array *out = array_new();
    array *deps = array_new();
    if (!out || !deps) {
        if (out) {
            array_unref(out);
        }
        if (deps) {
            array_unref(deps);
        }
        free(metadata);
        free(srcdata);
        free(name);
        free(version);
        free(release);
        free(description);
        return false;
    }
    array_add(out, "ymp:\n");
    array_add(out, "  package:\n");
    const struct {
        const char *key;
        const char *value;
    } fields[] = {
        { "name", name },
        { "version", version },
        { "release", release },
        { "description", description },
    };
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        char *line = build_string("    %s: %s\n", fields[i].key,
                                  fields[i].value ? fields[i].value : "");
        if (line) {
            array_add(out, line);
            free(line);
        }
    }

    const char *arrays[] = { "provides", "replaces", "group", NULL };
    for (size_t i = 0; arrays[i]; i++) {
        if (!ymp1b_yaml_has_area(srcdata, arrays[i])) {
            continue;
        }
        int count = 0;
        char **items = ymp1b_yaml_get_array(srcdata, arrays[i], &count);
        if (count > 0) {
            char *heading = build_string("    %s:\n", arrays[i]);
            if (heading) {
                array_add(out, heading);
                free(heading);
            }
            for (int j = 0; j < count; j++) {
                char *item = build_string("     - %s\n", items[j]);
                if (item) {
                    array_add(out, item);
                    free(item);
                }
            }
        }
        bridge_free_string_list(items);
    }

    if (ymp1b_yaml_has_area(srcdata, "depends")) {
        int count = 0;
        char **items = ymp1b_yaml_get_array(srcdata, "depends", &count);
        for (int i = 0; i < count; i++) {
            legacy_add_dep(deps, items[i]);
        }
        bridge_free_string_list(items);
    }

    char *unsafe_value = ymp1b_build_get_value_paths(ctx, src_path,
                                                     build_path, "unsafe");
    bool unsafe = get_bool("unsafe") ||
                  (unsafe_value && strcmp(unsafe_value, "true") == 0);
    free(unsafe_value);
    if (unsafe) {
        array_add(out, "    unsafe: true\n");
    }

    if (ymp1b_yaml_has_area(srcdata, "use-flags")) {
        int use_count = 0;
        char **use_flags = ymp1b_build_use_flags(ctx, src_path, build_path,
                                                 &use_count);
        for (int i = 0; i < use_count; i++) {
            char *info_msg = build_string("Add use flag dependency: %s\n",
                                          use_flags[i]);
            if (info_msg) {
                print_fn(NULL, NULL, 0, INFO, "%s", info_msg);
                free(info_msg);
            }
            char *dep_key = build_string("%s-depends", use_flags[i]);
            if (dep_key) {
                int dep_count = 0;
                char **fdeps = ymp1b_yaml_get_array(srcdata, dep_key,
                                                    &dep_count);
                for (int j = 0; j < dep_count; j++) {
                    legacy_add_dep(deps, fdeps[j]);
                }
                bridge_free_string_list(fdeps);
                free(dep_key);
            }
        }
        bridge_free_string_list(use_flags);
    }

    size_t dep_count = 0;
    char **dep_items = array_get(deps, &dep_count);
    if (dep_count > 0) {
        array_add(out, "    depends:\n");
        for (size_t i = 0; i < dep_count; i++) {
            char *item = build_string("     - %s\n", dep_items[i]);
            if (item) {
                array_add(out, item);
                free(item);
            }
        }
    }
    if (dep_items) {
        for (size_t i = 0; i < dep_count; i++) {
            free(dep_items[i]);
        }
        free(dep_items);
    }

    if (release[0] == '\0') {
        ymp1b_error_add("Release is not defined.");
    }
    if (version[0] == '\0') {
        ymp1b_error_add("Version is not defined.");
    }
    if (name[0] == '\0') {
        ymp1b_error_add("Name is not defined.");
    }
    bool arch_supported = false;
    int arch_count = 0;
    char **arches = ymp1b_yaml_get_array(srcdata, "arch", &arch_count);
    for (int i = 0; i < arch_count; i++) {
        if (strcmp(arches[i], ARCH) == 0) {
            arch_supported = true;
        }
    }
    bridge_free_string_list(arches);
    if (!arch_supported) {
        ymp1b_error_add("Package architecture is not supported.");
    }
    if (ymp1b_has_error()) {
        array_unref(out);
        array_unref(deps);
        free(metadata);
        free(srcdata);
        free(name);
        free(version);
        free(release);
        free(description);
        return false;
    }
    char *joined = array_get_string(out);
    array_unref(out);
    array_unref(deps);
    char *trimmed = ymp1b_trim(joined ? joined : "");
    free(joined);
    if (package_name) {
        *package_name = build_string("%s_%s_%s", name, version, release);
    }
    create_dir(build_path);
    char *meta_path = build_string("%s/metadata.yaml", build_path);
    if (meta_path) {
        writefile(meta_path, trimmed ? trimmed : "");
        char *msg = build_string("%s\n", meta_path);
        if (msg) {
            ymp1b_log(0, msg);
            free(msg);
        }
        free(meta_path);
    }
    free(trimmed);
    free(metadata);
    free(srcdata);
    free(name);
    free(version);
    free(release);
    free(description);
    return true;
}

char *ymp1b_build_buildpath(const char *src_path) {
    if (!src_path) {
        return NULL;
    }
    ymp1b_init();
    char *ympfile = isdir(src_path)
                        ? build_string("%s/ympbuild", src_path)
                        : strdup(src_path);
    if (!ympfile || !isfile(ympfile)) {
        free(ympfile);
        return NULL;
    }
    char *md5 = calculate_hash(MD5, ympfile);
    free(ympfile);
    if (!md5) {
        return NULL;
    }
    char *builddir = ymp1b_build_dir();
    if (!builddir || strlen(builddir) == 0) {
        free(builddir);
        builddir = strdup("/tmp/ymp-build/");
    }
    if (!builddir) {
        free(md5);
        return NULL;
    }
    size_t len = strlen(builddir);
    char *ret = (len > 0 && builddir[len - 1] == '/')
                    ? build_string("%s%s", builddir, md5)
                    : build_string("%s/%s", builddir, md5);
    free(builddir);
    free(md5);
    if (ret) {
        char *resolved = realpath(ret, NULL);
        if (resolved) {
            free(ret);
            ret = resolved;
        }
    }
    return ret;
}
