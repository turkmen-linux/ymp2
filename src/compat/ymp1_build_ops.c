#include <config.h>
#include <ctype.h>
#include <fcntl.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <utils/archive.h>
#include <utils/array.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/hash.h>
#include <utils/process.h>
#include <utils/string.h>

#include "ymp1_bridge.h"

extern bool ymp1b_legacy_no_src(void);

static void bridge_free_list(char **list) {
    if (!list) {
        return;
    }
    for (size_t i = 0; list[i]; i++) {
        free(list[i]);
    }
    free(list);
}

static char *legacy_path_join(const char *a, const char *b) {
    if (!a || a[0] == '\0') {
        return strdup(b ? b : "");
    }
    if (!b || b[0] == '\0') {
        return strdup(a);
    }
    const char *bb = b;
    while (*bb == '/') {
        bb++;
    }
    size_t alen = strlen(a);
    if (alen > 0 && a[alen - 1] == '/') {
        return build_string("%s%s", a, bb);
    }
    return build_string("%s/%s", a, bb);
}

static void legacy_log_line(int type, const char *message) {
    if (!message) {
        return;
    }
    char *line = build_string("%s\n", message);
    if (line) {
        ymp1b_log(type, line);
        free(line);
    }
}

static int legacy_run_in_dir(const char *dir, char **args, bool silent) {
    char *cwd = getcwd(NULL, 0);
    bool changed = false;
    if (dir && cwd && chdir(dir) == 0) {
        changed = true;
    }
    int status = silent ? run_args_silent(args) : run_args(args);
    if (changed && cwd) {
        if (chdir(cwd) != 0) {
            /* ignore */
        }
    }
    free(cwd);
    return status;
}

static bool legacy_copy_tree_files(const char *src_dir, const char *dst_dir) {
    char **items = find(src_dir);
    size_t base = strlen(src_dir);
    bool ok = true;
    for (size_t i = 0; items && items[i]; i++) {
        if (isdir(items[i]) && !issymlink(items[i])) {
            continue;
        }
        const char *rel = items[i] + base;
        if (*rel == '/') {
            rel++;
        }
        if (*rel == '\0') {
            continue;
        }
        char *target = legacy_path_join(dst_dir, rel);
        if (!target || !copy_file(items[i], target)) {
            ok = false;
        }
        free(target);
        if (!ok) {
            break;
        }
    }
    bridge_free_list(items);
    return ok;
}

static char *legacy_source_name(const char *entry, const char **url_out) {
    const char *url = entry ? entry : "";
    const char *sep = entry ? strstr(entry, "::") : NULL;
    if (sep) {
        if (url_out) {
            *url_out = sep + 2;
        }
        size_t len = (size_t) (sep - entry);
        char *name = calloc(len + 1, sizeof(char));
        if (!name) {
            return NULL;
        }
        memcpy(name, entry, len);
        return name;
    }
    if (url_out) {
        *url_out = url;
    }
    const char *slash = strrchr(url, '/');
    const char *base = slash ? slash + 1 : url;
    return strdup(base);
}

static char *legacy_build_cache_dir(void) {
    char *builddir = ymp1b_build_dir();
    if (!builddir) {
        builddir = strdup("/tmp/ymp-build/");
    }
    size_t len = strlen(builddir);
    while (len > 0 && builddir[len - 1] == '/') {
        builddir[--len] = '\0';
    }
    char *ret = build_string("%s/.cache/", builddir);
    free(builddir);
    return ret;
}

bool ymp1b_builder_fetch_sources(const char *ctx, const char *src_path,
                                 const char *build_path) {
    if (!ctx || !build_path) {
        return false;
    }
    ymp1b_init();
    if (ymp1b_legacy_no_src()) {
        return true;
    }
    int source_count = 0;
    char **sources = ymp1b_build_get_array_paths(ctx, src_path, build_path,
                                                 "source", &source_count);
    int sum_count = 0;
    char **sums = ymp1b_build_get_array_paths(ctx, src_path, build_path,
                                              "sha256sums", &sum_count);
    int algo = SHA256;
    const char *algo_name = "sha256sum";
    if (sum_count == 0) {
        legacy_log_line(WARNING, "Ympbuild uses md5sums. Please replace with sha256sums.");
        bridge_free_list(sums);
        sum_count = 0;
        sums = ymp1b_build_get_array_paths(ctx, src_path, build_path,
                                           "md5sums", &sum_count);
        algo = MD5;
        algo_name = "md5sum";
    }
    char *pkg_name = ymp1b_build_get_value_paths(ctx, src_path, build_path,
                                                 "name");
    if (!pkg_name) {
        pkg_name = strdup("");
    }
    char *cache_root = legacy_build_cache_dir();
    char *pkg_cache = legacy_path_join(cache_root, pkg_name);
    create_dir(pkg_cache);
    create_dir(build_path);
    bool ok = true;
    for (int i = 0; i < source_count; i++) {
        const char *entry = sources[i];
        const char *expected = NULL;
        if (i < sum_count && sums[i]) {
            expected = sums[i];
        }
        if (!entry || entry[0] == '\0' || !expected || expected[0] == '\0') {
            continue;
        }
        const char *url = NULL;
        char *name = legacy_source_name(entry, &url);
        if (!name || name[0] == '\0') {
            free(name);
            ok = false;
            continue;
        }
        char *srcfile = legacy_path_join(build_path, name);
        char *cachefile = legacy_path_join(pkg_cache, name);
        char *src_local = src_path ? legacy_path_join(src_path, url) : NULL;
        char *name_local = src_path ? legacy_path_join(src_path, name) : NULL;
        if (isfile(srcfile)) {
            legacy_log_line(INFO, "Source file already exists.");
        } else if (cachefile && isfile(cachefile)) {
            legacy_log_line(INFO, "Source file import from cache.");
            if (!copy_file(cachefile, srcfile)) {
                ok = false;
            }
        } else if (src_local && isfile(src_local)) {
            legacy_log_line(INFO, "Source file copy from package.");
            if (!copy_file(src_local, srcfile)) {
                ok = false;
            }
        } else if (name_local && isfile(name_local)) {
            legacy_log_line(INFO, "Source file copy from package.");
            if (!copy_file(name_local, srcfile)) {
                ok = false;
            }
        } else if (url && (startswith(url, "git@") || endswith(url, ".git"))) {
            char *git_cache = legacy_path_join(pkg_cache, name);
            if (!isdir(git_cache)) {
                char *git = which("git");
                char *args[] = {
                    git ? git : (char *) "git", "clone", "--bare",
                    (char *) url, git_cache, NULL
                };
                int status = get_bool("quiet") ? run_args_silent(args)
                                                : run_args(args);
                free(git);
                if (status != 0) {
                    char *msg = build_string("Failed to clone repository %s",
                                             url);
                    if (msg) {
                        ymp1b_error_add(msg);
                        free(msg);
                    }
                    ok = false;
                }
            }
            if (ok && isdir(git_cache)) {
                char *dotgit = legacy_path_join(srcfile, ".git");
                create_dir(dotgit);
                if (!legacy_copy_tree_files(git_cache, dotgit)) {
                    ok = false;
                }
                free(dotgit);
                if (ok) {
                    char *git = which("git");
                    const char *tool = git ? git : "git";
                    char *cfg_dir = legacy_path_join(srcfile, ".git");
                    char *cfg_args[] = {
                        (char *) tool, "config", "--unset", "core.bare", NULL
                    };
                    legacy_run_in_dir(cfg_dir, cfg_args, true);
                    free(cfg_dir);
                    char *reset_args[] = {
                        (char *) tool, "reset", "--hard", NULL
                    };
                    legacy_run_in_dir(srcfile, reset_args, true);
                    free(git);
                }
            }
            free(git_cache);
        } else if (url && strstr(url, "://") != NULL) {
            char *msg = build_string("Download: %s", url);
            if (msg) {
                legacy_log_line(INFO, msg);
                free(msg);
            }
            if (ymp1b_fetch(url, cachefile) == 0) {
                if (!copy_file(cachefile, srcfile)) {
                    ok = false;
                }
            } else {
                ok = false;
            }
        } else {
            char *msg = build_string("File %s does not exists.", url ? url : "");
            if (msg) {
                ymp1b_error_add(msg);
                free(msg);
            }
            ok = false;
        }

        if (ok) {
            char *hash = isfile(srcfile) ? calculate_hash(algo, srcfile)
                                         : strdup("");
            if (strcmp(expected, "SKIP") != 0 &&
                (!hash || strcmp(hash, expected) != 0)) {
                char *msg = build_string(
                    "%s check failed. Excepted: %s <> Reveiced: %s",
                    algo_name, expected, hash ? hash : "");
                if (msg) {
                    ymp1b_error_add(msg);
                    free(msg);
                }
                if (cachefile && isexists(cachefile)) {
                    remove_all(cachefile);
                }
                if (srcfile && isexists(srcfile)) {
                    remove_all(srcfile);
                }
                ok = false;
            }
            free(hash);
        }
        free(srcfile);
        free(cachefile);
        free(src_local);
        free(name_local);
        free(name);
        if (!ok) {
            break;
        }
    }
    free(pkg_cache);
    free(cache_root);
    free(pkg_name);
    bridge_free_list(sources);
    bridge_free_list(sums);
    return ok && !ymp1b_has_error();
}

bool ymp1b_builder_extract_sources(const char *ctx, const char *build_path) {
    if (!ctx || !build_path) {
        return false;
    }
    ymp1b_init();
    char *noextract = ymp1b_build_get_value_paths(ctx, NULL, build_path,
                                                  "noextract");
    if (noextract && noextract[0] != '\0') {
        free(noextract);
        return true;
    }
    free(noextract);
    int source_count = 0;
    char **sources = ymp1b_build_get_array_paths(ctx, NULL, build_path,
                                                 "source", &source_count);
    for (int i = 0; i < source_count; i++) {
        const char *entry = sources[i];
        if (!entry || entry[0] == '\0') {
            continue;
        }
        char *name = legacy_source_name(entry, NULL);
        if (!name || name[0] == '\0') {
            free(name);
            continue;
        }
        char *srcfile = legacy_path_join(build_path, name);
        if (srcfile && isfile(srcfile) &&
            ymp1b_archive_is_archive(srcfile)) {
            ymp1b_archive_extract_all(srcfile, build_path);
        }
        free(srcfile);
        free(name);
    }
    bridge_free_list(sources);
    return true;
}

static bool legacy_file_is64bit(const char *path) {
    if (!path) {
        return false;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return false;
    }
    unsigned char hdr[5] = { 0 };
    size_t n = fread(hdr, 1, sizeof(hdr), fp);
    fclose(fp);
    return n == 5 && hdr[4] == 2;
}

static bool legacy_elf_is64bit(const char *path) {
    if (!is_elf(path)) {
        return false;
    }
    return legacy_file_is64bit(path);
}

static void legacy_check_elf_class(const char *dir, bool want64) {
    char **items = find(dir);
    for (size_t i = 0; items && items[i]; i++) {
        if (isdir(items[i]) || !is_elf(items[i])) {
            continue;
        }
        bool is64 = legacy_elf_is64bit(items[i]);
        if (want64 && !is64) {
            char *msg = build_string("File is not 64bit: %s", items[i]);
            if (msg) {
                legacy_log_line(WARNING, msg);
                free(msg);
            }
        } else if (!want64 && is64) {
            char *msg = build_string("File is not 32bit: %s", items[i]);
            if (msg) {
                legacy_log_line(WARNING, msg);
                free(msg);
            }
        }
    }
    bridge_free_list(items);
}

bool ymp1b_builder_process_binaries_paths(const char *ctx, const char *src_path,
                                          const char *build_path) {
    if (!build_path) {
        return false;
    }
    ymp1b_init();
    char *output = legacy_path_join(build_path, "output");
    const char *garbage_dirs[] = {
        "/var/lib/ymp", "/tmp", "/run", "/dev", "/data", "/home", NULL
    };
    for (size_t i = 0; garbage_dirs[i]; i++) {
        char *path = build_string("%s%s", output, garbage_dirs[i]);
        if (path && isdir(path)) {
            remove_all(path);
        }
        free(path);
    }
    char *dontstrip = ymp1b_build_get_value_paths(ctx, src_path, build_path,
                                                  "dontstrip");
    bool strip_binaries = (!dontstrip || dontstrip[0] == '\0');
    free(dontstrip);
    if (strip_binaries) {
        char *objcopy = which("objcopy");
        char *strip = which("strip");
        char **items = find(output);
        for (size_t i = 0; items && items[i]; i++) {
            if (endswith(items[i], ".a") || endswith(items[i], ".o") ||
                !is_elf(items[i])) {
                continue;
            }
            char *obj_args[] = {
                objcopy ? objcopy : (char *) "objcopy",
                "-R", ".comment", "-R", ".note",
                "-R", ".debug_info", "-R", ".debug_aranges",
                "-R", ".debug_pubnames", "-R", ".debug_pubtypes",
                "-R", ".debug_abbrev", "-R", ".debug_line",
                "-R", ".debug_str", "-R", ".debug_ranges",
                "-R", ".debug_loc", items[i], NULL
            };
            char *strip_args[] = {
                strip ? strip : (char *) "strip", items[i], NULL
            };
            if (get_bool("quiet")) {
                run_args_silent(obj_args);
                run_args_silent(strip_args);
            } else {
                run_args(obj_args);
                run_args(strip_args);
            }
        }
        bridge_free_list(items);
        free(objcopy);
        free(strip);
    }
    const struct {
        const char *subpath;
        bool want64;
    } libdirs[] = {
        { "/lib64", true },
        { "/usr/lib64", true },
        { "/lib32", false },
        { "/usr/lib32", false },
    };
    for (size_t i = 0; i < sizeof(libdirs) / sizeof(libdirs[0]); i++) {
        char *dir = legacy_path_join(build_path, libdirs[i].subpath);
        legacy_check_elf_class(dir, libdirs[i].want64);
        free(dir);
        char *outdir = legacy_path_join(output, libdirs[i].subpath);
        legacy_check_elf_class(outdir, libdirs[i].want64);
        free(outdir);
    }
    char *info_dir = legacy_path_join(output, "usr/share/info/dir");
    if (info_dir && isfile(info_dir)) {
        unlink(info_dir);
    }
    free(info_dir);
    char **items = find(output);
    for (size_t i = 0; items && items[i]; i++) {
        if (endswith(items[i], ".pyc")) {
            unlink(items[i]);
        }
    }
    bridge_free_list(items);
    const char *wrong_dirs[] = {
        "/usr/local/", "/usr/etc/", "/share/", "/usr/var/", NULL
    };
    for (size_t i = 0; wrong_dirs[i]; i++) {
        char *path = build_string("%s%s", output, wrong_dirs[i]);
        if (path && isdir(path)) {
            char *msg = build_string("Files in %s detected.", wrong_dirs[i]);
            if (msg) {
                legacy_log_line(WARNING, msg);
                free(msg);
            }
        }
        free(path);
    }
    free(output);
    return true;
}

static char *legacy_fixed_symlink(const char *source, const char *target) {
    char **parts = calloc(strlen(source ? source : "") + 2, sizeof(char *));
    int count = 0;
    if (parts) {
        const char *p = source ? source : "";
        while (*p) {
            while (*p == '/') {
                p++;
            }
            if (!*p) {
                break;
            }
            const char *start = p;
            while (*p && *p != '/') {
                p++;
            }
            size_t len = (size_t) (p - start);
            char *part = calloc(len + 1, sizeof(char));
            if (!part) {
                break;
            }
            memcpy(part, start, len);
            parts[count++] = part;
        }
    }
    size_t ret_cap = (size_t) (count > 0 ? count : 1) * 3 + strlen(target ? target : "") + 8;
    char *ret = calloc(ret_cap, sizeof(char));
    if (!ret) {
        for (int i = 0; i < count; i++) {
            free(parts[i]);
        }
        free(parts);
        return NULL;
    }
    size_t pos = 0;
    for (int i = count - 1; i > 0; i--) {
        memcpy(ret + pos, "../", 3);
        pos += 3;
    }
    if (target && target[0] == '/') {
        if (pos == 0) {
            ret[pos++] = '.';
        } else {
            pos--;
        }
    }
    const char *t = target ? target : "";
    size_t tlen = strlen(t);
    if (pos + tlen + 1 > ret_cap) {
        char *grown = realloc(ret, pos + tlen + 1);
        if (grown) {
            ret = grown;
        }
    }
    memcpy(ret + pos, t, tlen + 1);
    for (int i = 0; i < count; i++) {
        free(parts[i]);
    }
    free(parts);
    return ret;
}

bool ymp1b_builder_generate_files(const char *build_path) {
    if (!build_path) {
        return false;
    }
    ymp1b_init();
    char *output = legacy_path_join(build_path, "output");
    bool unsafe = get_bool("unsafe");
    char **root_entries = ymp1b_listdir(output, NULL);
    for (size_t i = 0; root_entries && root_entries[i]; i++) {
        const char *name = root_entries[i];
        if (!name || strcmp(name, "metadata.yaml") == 0 ||
            strcmp(name, "icon.svg") == 0) {
            continue;
        }
        char *fpath = legacy_path_join(output, name);
        if (fpath && issymlink(fpath)) {
            free(fpath);
            continue;
        }
        if (!unsafe && fpath && isfile(fpath)) {
            char *msg = build_string("Files are not allowed in root directory: /%s",
                                     name);
            if (msg) {
                ymp1b_error_add(msg);
                free(msg);
            }
        }
        free(fpath);
    }
    bridge_free_list(root_entries);
    char **items = find(output);
    size_t out_len = strlen(output);
    array *files = array_new();
    array *links = array_new();
    if (!files || !links) {
        if (files) {
            array_unref(files);
        }
        if (links) {
            array_unref(links);
        }
        bridge_free_list(items);
        free(output);
        return false;
    }
    for (size_t i = 0; items && items[i]; i++) {
        const char *full = items[i];
        if (strchr(full, ' ') != NULL) {
            continue;
        }
        if (isdir(full) && !issymlink(full)) {
            continue;
        }
        if (!unsafe && isfile(full) && filesize(full) == 0) {
            char *msg = build_string("Empty file detected: %s", full);
            if (msg) {
                legacy_log_line(WARNING, msg);
                free(msg);
            }
        }
        const char *rel = full + out_len;
        if (*rel == '/') {
            rel++;
        }
        if (issymlink(full)) {
            char *link = ymp1b_sreadlink(full);
            if (!unsafe && link && link[0] == '/') {
                char *fixed = legacy_fixed_symlink(rel, link);
                char *msg = build_string(
                    "Absolute path symlink is not allowed:\n    %s => %s (%s)",
                    rel, link, fixed ? fixed : "");
                if (msg) {
                    ymp1b_error_add(msg);
                    free(msg);
                }
                free(fixed);
                free(link);
                continue;
            }
            char *parent = strdup(full);
            char *dir = parent ? dirname(parent) : NULL;
            char *resolved = dir && link ? legacy_path_join(dir, link) : NULL;
            if (!unsafe && link && link[0] != '\0' && resolved &&
                !isexists(resolved)) {
                char *msg = build_string(
                    "Broken symlink detected:\n    %s => %s", full, link);
                if (msg) {
                    ymp1b_error_add(msg);
                    free(msg);
                }
                free(resolved);
                free(parent);
                free(link);
                continue;
            }
            free(resolved);
            free(parent);
            char *entry = build_string("%s %s", rel, link ? link : "");
            if (entry) {
                array_add(links, entry);
                free(entry);
            }
            free(link);
        } else {
            if (strcmp(rel, "metadata.yaml") == 0 ||
                strcmp(rel, "icon.svg") == 0) {
                continue;
            }
            char *hash = calculate_hash(SHA1, full);
            char *entry = build_string("%s %s", hash ? hash : "", rel);
            if (entry) {
                array_add(files, entry);
                free(entry);
            }
            free(hash);
        }
    }
    bridge_free_list(items);
    if (ymp1b_has_error()) {
        array_unref(files);
        array_unref(links);
        free(output);
        return false;
    }
    size_t line_count = 0;
    char **lines = array_get(files, &line_count);
    char *files_str = lines ? join("\n", lines) : strdup("");
    if (lines) {
        for (size_t i = 0; i < line_count; i++) {
            free(lines[i]);
        }
        free(lines);
    }
    lines = array_get(links, &line_count);
    char *links_str = lines ? join("\n", lines) : strdup("");
    if (lines) {
        for (size_t i = 0; i < line_count; i++) {
            free(lines[i]);
        }
        free(lines);
    }
    char *files_data = build_string("%s%s", files_str ? files_str : "",
                                    (files_str && files_str[0]) ? "\n" : "");
    char *links_data = build_string("%s%s", links_str ? links_str : "",
                                    (links_str && links_str[0]) ? "\n" : "");
    char *files_path = legacy_path_join(build_path, "files");
    char *links_path = legacy_path_join(build_path, "links");
    writefile(files_path, files_data ? files_data : "");
    writefile(links_path, links_data ? links_data : "");
    free(files_path);
    free(links_path);
    free(files_data);
    free(links_data);
    free(files_str);
    free(links_str);
    array_unref(files);
    array_unref(links);
    free(output);
    return true;
}

char *ymp1b_builder_create_source_archive(const char *ctx, const char *src_path,
                                         const char *build_path,
                                         char **package_name) {
    if (package_name) {
        *package_name = NULL;
    }
    if (!ctx || !src_path || !build_path) {
        return NULL;
    }
    ymp1b_init();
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
    if (!name) {
        name = strdup("");
    }
    if (!version) {
        version = strdup("");
    }
    if (!release) {
        release = strdup("");
    }
    if (package_name) {
        *package_name = build_string("%s_%s_%s", name, version, release);
    }
    char *unsafe_value = ymp1b_build_get_value_paths(ctx, src_path, build_path,
                                                     "unsafe");
    bool unsafe = get_bool("unsafe") ||
                  (unsafe_value && unsafe_value[0] != '\0');
    free(unsafe_value);
    char *final_meta = NULL;
    if (unsafe) {
        final_meta = build_string("%s%s""    unsafe: true\n", metadata,
                                  (metadata[0] && metadata[strlen(metadata) - 1] != '\n')
                                      ? "\n"
                                      : "");
    } else {
        final_meta = strdup(metadata);
    }
    char *stripped = strip(final_meta ? final_meta : "");
    char *content = build_string("%s\n", stripped ? stripped : "");
    free(stripped);
    free(final_meta);
    create_dir(build_path);
    char *meta_path = legacy_path_join(build_path, "metadata.yaml");
    writefile(meta_path, content ? content : "");
    free(meta_path);
    free(content);

    if (isdir(src_path)) {
        char *ympfile_src = legacy_path_join(src_path, "ympbuild");
        char *ympfile_dst = legacy_path_join(build_path, "ympbuild");
        if (isfile(ympfile_src)) {
            copy_file(ympfile_src, ympfile_dst);
        }
        free(ympfile_src);
        free(ympfile_dst);
        int source_count = 0;
        char **sources = ymp1b_build_get_array_paths(ctx, src_path, build_path,
                                                     "source", &source_count);
        for (int i = 0; i < source_count; i++) {
            const char *entry = sources[i];
            if (!entry || entry[0] == '\0' || endswith(entry, ".ymp")) {
                continue;
            }
            char *local = NULL;
            if (entry[0] == '/') {
                if (isfile(entry)) {
                    local = strdup(entry);
                }
            } else {
                char *candidate = legacy_path_join(src_path, entry);
                if (isfile(candidate)) {
                    local = candidate;
                } else {
                    free(candidate);
                    char *base = legacy_source_name(entry, NULL);
                    char *by_name = base ? legacy_path_join(src_path, base) : NULL;
                    free(base);
                    if (by_name && isfile(by_name)) {
                        local = by_name;
                    } else {
                        free(by_name);
                    }
                }
            }
            if (local) {
                const char *rel = entry;
                size_t prefix = strlen(src_path);
                if (strncmp(entry, src_path, prefix) == 0 &&
                    entry[prefix] == '/') {
                    rel = entry + prefix + 1;
                }
                while (*rel == '/') {
                    rel++;
                }
                if (*rel == '\0') {
                    char *base = legacy_source_name(local, NULL);
                    char *target = base ? legacy_path_join(build_path, base)
                                        : NULL;
                    if (base && target) {
                        char *parent = strdup(target);
                        if (parent) {
                            create_dir(dirname(parent));
                            free(parent);
                        }
                        copy_file(local, target);
                    }
                    free(base);
                    free(target);
                } else {
                    char *target = legacy_path_join(build_path, rel);
                    if (target) {
                        char *parent = strdup(target);
                        if (parent) {
                            create_dir(dirname(parent));
                            free(parent);
                        }
                        copy_file(local, target);
                    }
                    free(target);
                }
                free(local);
            }
        }
        bridge_free_list(sources);
    }

    char *source_zip = legacy_path_join(build_path, "source.zip");
    Archive *bundle = archive_new();
    if (!bundle) {
        free(source_zip);
        free(metadata);
        free(srcdata);
        free(name);
        free(version);
        free(release);
        return NULL;
    }
    archive_set_path(bundle, source_zip);
    archive_set_type(bundle, "zip", "none");
    char *cwd = getcwd(NULL, 0);
    if (cwd && chdir(build_path) == 0) {
        archive_add(bundle, "metadata.yaml");
        char **items = find(build_path);
        size_t base = strlen(build_path);
        for (size_t i = 0; items && items[i]; i++) {
            const char *rel = items[i] + base;
            if (*rel == '/') {
                rel++;
            }
            if (*rel == '\0' || strcmp(rel, "metadata.yaml") == 0 ||
                strcmp(rel, "source.zip") == 0 || startswith(rel, "output")) {
                continue;
            }
            archive_add(bundle, rel);
        }
        bridge_free_list(items);
        archive_create(bundle);
        if (chdir(cwd) != 0) {
            /* ignore */
        }
    } else {
        archive_create(bundle);
    }
    free(cwd);
    archive_unref(bundle);
    free(metadata);
    free(srcdata);
    free(name);
    free(version);
    free(release);
    return source_zip;
}

static bool legacy_create_data_file(const char *build_path) {
    const char *compress = get_value("compress");
    const char *tarname = "/data.tar.gz";
    const char *form_filter = "gzip";
    if (compress && strcmp(compress, "none") == 0) {
        tarname = "/data.tar";
        form_filter = "none";
    } else if (compress && strcmp(compress, "xz") == 0) {
        tarname = "/data.tar.xz";
        form_filter = "xz";
    }
    char *data_name = build_string("%s%s", build_path, tarname);
    char *output = legacy_path_join(build_path, "output");
    if (!data_name || !output) {
        free(data_name);
        free(output);
        return false;
    }
    Archive *bundle = archive_new();
    if (!bundle) {
        free(data_name);
        free(output);
        return false;
    }
    archive_set_path(bundle, data_name);
    archive_set_type(bundle, "tar", form_filter);
    char **items = ymp1b_find(output, NULL);
    size_t out_len = strlen(output);
    int count = 0;
    char *cwd = getcwd(NULL, 0);
    bool changed = cwd && chdir(output) == 0;
    for (size_t i = 0; items && items[i]; i++) {
        const char *full = items[i];
        if (isdir(full) && !issymlink(full)) {
            continue;
        }
        const char *rel = full + out_len;
        if (*rel == '/') {
            rel++;
        }
        if (*rel == '\0' || strcmp(rel, "files") == 0 ||
            strcmp(rel, "links") == 0 ||
            strcmp(rel, "metadata.yaml") == 0 ||
            strcmp(rel, "icon.svg") == 0) {
            continue;
        }
        archive_add(bundle, rel);
        count++;
    }
    if (count != 0) {
        archive_create(bundle);
    }
    if (changed && cwd) {
        if (chdir(cwd) != 0) {
            /* ignore */
        }
    }
    free(cwd);
    archive_unref(bundle);
    bridge_free_list(items);
    char *hash = isfile(data_name) ? calculate_hash(SHA1, data_name)
                                   : strdup("");
    uint64_t size = isfile(data_name) ? filesize(data_name) : 0;
    char *meta_path = legacy_path_join(build_path, "metadata.yaml");
    char *meta = ymp1b_readfile_raw(meta_path);
    if (!meta) {
        meta = strdup("");
    }
    size_t mlen = strlen(meta);
    char *new_data = build_string(
        "%s%s    archive-hash: %s\n    arch: %s\n    archive-size: %llu\n",
        meta, (mlen > 0 && meta[mlen - 1] != '\n') ? "\n" : "",
        hash ? hash : "", ARCH, (unsigned long long) size);
    char *trimmed = ymp1b_trim(new_data ? new_data : "");
    writefile(meta_path, trimmed ? trimmed : "");
    free(trimmed);
    free(new_data);
    free(meta);
    free(meta_path);
    free(hash);
    free(data_name);
    free(output);
    return true;
}

char *ymp1b_builder_create_binary_package(const char *build_path) {
    if (!build_path) {
        return NULL;
    }
    ymp1b_init();
    legacy_create_data_file(build_path);
    char *package_zip = legacy_path_join(build_path, "package.zip");
    Archive *bundle = archive_new();
    if (!bundle) {
        free(package_zip);
        return NULL;
    }
    archive_set_path(bundle, package_zip);
    archive_set_type(bundle, "zip", "none");
    char *cwd = getcwd(NULL, 0);
    if (cwd && chdir(build_path) == 0) {
        const char *required[] = {
            "metadata.yaml", "files", "links", NULL
        };
        for (size_t i = 0; required[i]; i++) {
            char *full = legacy_path_join(build_path, required[i]);
            if (full && isfile(full)) {
                archive_add(bundle, required[i]);
            }
            free(full);
        }
        char *icon = legacy_path_join(build_path, "icon.svg");
        if (icon && isfile(icon)) {
            archive_add(bundle, "icon.svg");
        }
        free(icon);
        char **entries = ymp1b_listdir(build_path, NULL);
        for (size_t i = 0; entries && entries[i]; i++) {
            const char *name = entries[i];
            if (!name || !startswith(name, "data")) {
                continue;
            }
            char *full = legacy_path_join(build_path, name);
            if (full && isfile(full)) {
                archive_add(bundle, name);
            }
            free(full);
        }
        bridge_free_list(entries);
        archive_create(bundle);
        if (chdir(cwd) != 0) {
            /* ignore */
        }
    } else {
        archive_create(bundle);
    }
    free(cwd);
    archive_unref(bundle);
    return package_zip;
}

static bool legacy_args_contains(char **args, int args_len, const char *name) {
    if (!args || !name) {
        return false;
    }
    int count = args_len;
    if (count < 0) {
        count = 0;
        while (args[count]) {
            count++;
        }
    }
    for (int i = 0; i < count; i++) {
        if (args[i] && strcmp(args[i], name) == 0) {
            return true;
        }
    }
    return false;
}

int ymp1b_builder_check_dependencies(const char *ctx, const char *src_path,
                                     const char *build_path, char **args,
                                     int args_len) {
    if (get_bool("ignore-dependency")) {
        legacy_log_line(WARNING, "Dependency check disabled");
        return 1;
    }
    if (!ctx) {
        return 1;
    }
    ymp1b_init();
    char *metadata = ymp1b_build_metadata_paths(ctx, src_path, build_path);
    char *srcdata = metadata ? ymp1b_yaml_get_area(metadata, "ymp.source")
                             : NULL;
    if (!srcdata) {
        free(metadata);
        return 1;
    }
    char *name = ymp1b_yaml_get_value(srcdata, "name");
    if (!name) {
        name = strdup("");
    }
    array *deps = array_new();
    if (deps) {
        int count = 0;
        char **items = ymp1b_yaml_get_array(srcdata, "makedepends", &count);
        for (int i = 0; i < count; i++) {
            array_add(deps, items[i]);
        }
        bridge_free_list(items);
        items = ymp1b_yaml_get_array(srcdata, "depends", &count);
        for (int i = 0; i < count; i++) {
            array_add(deps, items[i]);
        }
        bridge_free_list(items);
        int use_count = 0;
        char **flags = ymp1b_build_use_flags(ctx, src_path, build_path,
                                             &use_count);
        for (int i = 0; i < use_count; i++) {
            char *key = build_string("%s-depends", flags[i]);
            if (key) {
                items = ymp1b_yaml_get_array(srcdata, key, &count);
                for (int j = 0; j < count; j++) {
                    array_add(deps, items[j]);
                }
                bridge_free_list(items);
                free(key);
            }
        }
        bridge_free_list(flags);
    }
    int dep_count = 0;
    char **dep_list = deps ? array_get(deps, NULL) : NULL;
    if (dep_list) {
        dep_count = 0;
        while (dep_list[dep_count]) {
            dep_count++;
        }
    }
    int resolved_count = 0;
    char **resolved = dep_count > 0
                          ? ymp1b_resolve_packages(dep_list, dep_count, false,
                                                   &resolved_count)
                          : NULL;
    array *need = array_new();
    for (int i = 0; resolved && resolved[i]; i++) {
        const char *pkg = resolved[i];
        if (!pkg || pkg[0] == '\0') {
            continue;
        }
        if (strcmp(pkg, name) == 0 ||
            legacy_args_contains(args, args_len, pkg) ||
            ymp1b_package_is_installed_name(pkg)) {
            continue;
        }
        if (need) {
            array_add(need, pkg);
        }
    }
    size_t need_count = 0;
    char **need_list = need ? array_get(need, &need_count) : NULL;
    if (need_count > 0) {
        char *joined = join(" ", need_list);
        if (get_bool("install")) {
            char **install_args = calloc(need_count + 1, sizeof(char *));
            if (install_args) {
                for (size_t i = 0; i < need_count; i++) {
                    install_args[i] = need_list[i];
                }
                int status = ymp1b_run_operation("install", install_args);
                free(install_args);
                if (status != 0) {
                    ymp1b_error_add("Packages build canceled.");
                }
            }
        } else if (joined) {
            char *msg = build_string("Packages is not installed: %s", joined);
            if (msg) {
                ymp1b_error_add(msg);
                free(msg);
            }
        }
        free(joined);
    }
    if (need_list) {
        for (size_t i = 0; i < need_count; i++) {
            free(need_list[i]);
        }
        free(need_list);
    }
    if (need) {
        array_unref(need);
    }
    if (resolved) {
        bridge_free_list(resolved);
    }
    if (dep_list) {
        for (int i = 0; i < dep_count; i++) {
            free(dep_list[i]);
        }
        free(dep_list);
    }
    if (deps) {
        array_unref(deps);
    }
    free(name);
    free(srcdata);
    free(metadata);
    return !ymp1b_has_error();
}
