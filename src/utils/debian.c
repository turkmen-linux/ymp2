#include <config.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <utils/archive.h>
#include <utils/array.h>
#include <utils/debian.h>
#include <utils/error.h>
#include <utils/fetcher.h>
#include <utils/file.h>
#include <utils/hash.h>
#include <utils/string.h>
#include <utils/yaml.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

// Free a NULL-terminated array of heap-allocated strings.
static void free_strings(char **list) {
    if (!list) {
        return;
    }
    for (size_t i = 0; list[i]; i++) {
        free(list[i]);
    }
    free(list);
}

// Resolve the target root for Debian storage. Prefer DESTDIR, but fall back
// to lowercase "destdir" when DESTDIR is unset or still the default "/".
static const char *debian_destdir(void) {
    char *dest = get_value("DESTDIR");
    if (!dest || strlen(dest) == 0 || strcmp(dest, "/") == 0) {
        char *lower = get_value("destdir");
        if (lower && strlen(lower) > 0) {
            dest = lower;
        }
    }
    if (!dest || strlen(dest) == 0) {
        return "/";
    }
    return dest;
}

// Build a path under <DESTDIR>/<STORAGE> with the given suffix.
static char *debian_storage_path(const char *suffix) {
    return build_string("%s/%s%s", debian_destdir(), STORAGE, suffix);
}

// Recursively walk `rel` and collect:
//   - paths: all entries (used for tar archives)
//   - files: "sha1 path" manifest lines
//   - md5s:  "md5  path" md5sums lines
//   - links: "path target" symlink lines
// skip_top optionally excludes a top-level entry (e.g. DEBIAN).
static void collect_entries(const char *rel, array *paths, array *files, array *links, array *md5s, const char *skip_top) {
    char *dir = (rel && rel[0]) ? strdup(rel) : strdup(".");
    char **entries = listdir(dir);
    free(dir);
    if (!entries) {
        return;
    }
    for (size_t i = 0; entries[i]; i++) {
        if (strcmp(entries[i], ".") == 0 || strcmp(entries[i], "..") == 0) {
            free(entries[i]);
            continue;
        }
        if ((!rel || rel[0] == '\0') && skip_top && strcmp(entries[i], skip_top) == 0) {
            free(entries[i]);
            continue;
        }
        char *path = (rel && rel[0]) ? build_string("%s/%s", rel, entries[i]) : strdup(entries[i]);
        struct stat st;
        if (lstat(path, &st) != 0) {
            free(path);
            free(entries[i]);
            continue;
        }
        if (paths) {
            array_add(paths, path);
        }
        if (S_ISDIR(st.st_mode)) {
            collect_entries(path, paths, files, links, md5s, NULL);
        } else if (S_ISLNK(st.st_mode)) {
            if (links) {
                char *target = sreadlink(path);
                if (target) {
                    char *line = build_string("%s %s\n", path, target);
                    if (line) {
                        array_add(links, line);
                        free(line);
                    }
                    free(target);
                }
            }
        } else if (S_ISREG(st.st_mode)) {
            if (files || md5s) {
                char *hash = NULL;
                if (md5s) {
                    hash = calculate_md5(path);
                } else {
                    hash = calculate_sha1(path);
                }
                if (hash) {
                    char *line = md5s ? build_string("%s  %s\n", hash, path) : build_string("%s %s\n", hash, path);
                    if (line) {
                        array_add(md5s ? md5s : files, line);
                        free(line);
                    }
                    free(hash);
                }
            }
        }
        free(path);
        free(entries[i]);
    }
    free(entries);
}

// Concatenate all lines from the array and write them to path.
static void write_array_file(const char *path, array *lines) {
    char *data = array_get_string(lines);
    writefile(path, data ? data : "");
    free(data);
}

// Extract a .deb archive: unpack the outer ar container, then expand
// control.tar.* into <target>/DEBIAN and data.tar.* into <target>. The inner
// archives and debian-binary are removed after extraction.
visible bool deb_extract(const char *package, const char *target) {
    if (!package || !target) {
        error_add(_("Debian package and target directory must be specified.\n"));
        return false;
    }
    create_dir(target);
    Archive *deb = archive_new();
    if (!deb) {
        error_add(_("Failed to allocate archive for Debian package.\n"));
        return false;
    }
    if (!archive_load(deb, package)) {
        char *msg = build_string(_("Failed to load Debian package: %s\n"), package);
        error_add(msg);
        free(msg);
        archive_unref(deb);
        return false;
    }
    archive_set_target(deb, target);
    archive_extract_all(deb);
    archive_unref(deb);

    bool status = true;
    char **files = listdir(target);
    if (!files) {
        char *msg = build_string(_("Failed to list target directory: %s\n"), target);
        error_add(msg);
        free(msg);
        return false;
    }
    for (size_t i = 0; files[i]; i++) {
        bool is_control = strncmp(files[i], "control.tar.", 12) == 0;
        bool is_data = strncmp(files[i], "data.tar.", 9) == 0;
        bool is_binary = strcmp(files[i], "debian-binary") == 0;
        if (!is_control && !is_data && !is_binary) {
            free(files[i]);
            continue;
        }
        char *path = build_string("%s/%s", target, files[i]);
        if (is_control || is_data) {
            Archive *inner = archive_new();
            if (!inner || !archive_load(inner, path)) {
                char *msg = build_string(_("Failed to load Debian archive entry: %s\n"), path);
                error_add(msg);
                free(msg);
                if (inner) {
                    archive_unref(inner);
                }
                free(path);
                free(files[i]);
                for (size_t k = i + 1; files[k]; k++) {
                    free(files[k]);
                }
                free(files);
                return false;
            }
            char *inner_target = is_control ? build_string("%s/DEBIAN", target) : strdup(target);
            create_dir(inner_target);
            archive_set_target(inner, inner_target);
            if (is_data) {
                inner->preserve_perm = true;
            }
            archive_extract_all(inner);
            archive_unref(inner);
            free(inner_target);
            if (is_control) {
                char *md5sums = build_string("%s/DEBIAN/md5sums", target);
                unlink(md5sums);
                free(md5sums);
            }
        }
        unlink(path);
        free(path);
        free(files[i]);
    }
    free(files);
    return status;
}

// Build a .deb package from a directory tree:
//   - data.tar.xz contains everything except DEBIAN/
//   - control.tar.xz contains DEBIAN/
//   - md5sums is generated for the data files
//   - all three members are wrapped in an ar archive.
visible bool deb_create(const char *path, const char *output) {
    if (!path || !output) {
        error_add(_("Debian package directory and output directory must be specified.\n"));
        return false;
    }
    char curdir[PATH_MAX];
    if (!getcwd(curdir, sizeof(curdir))) {
        error_add(_("Failed to determine current directory.\n"));
        return false;
    }
    char *src = realpath(path, NULL);
    if (!src) {
        warning(_("Debian package directory not found: %s\n"), path);
        char *msg = build_string(_("Debian package directory not found: %s\n"), path);
        error_add(msg);
        free(msg);
        return false;
    }
    if (!isdir(src)) {
        warning(_("Not a directory: %s\n"), src);
        char *msg = build_string(_("Not a directory: %s\n"), src);
        error_add(msg);
        free(msg);
        free(src);
        return false;
    }
    create_dir(output);
    char *out = realpath(output, NULL);
    if (!out) {
        out = strdup(output);
    }
    char *debian_dir = build_string("%s/DEBIAN", src);
    create_dir(debian_dir);

    array *entries = array_new();
    array *md5s = array_new();
    array *control_entries = array_new();
    bool status = false;
    char *datafile = NULL;
    char *controlfile = NULL;
    char *binaryfile = NULL;
    char *target = NULL;

    // Work from inside the source directory so manifest/archive paths are
    // package-relative rather than absolute.
    if (chdir(src) != 0) {
        char *msg = build_string(_("Failed to change directory to: %s\n"), src);
        error_add(msg);
        free(msg);
        goto deb_create_cleanup;
    }
    collect_entries("", entries, NULL, NULL, md5s, "DEBIAN");
    char *md5_path = build_string("%s/md5sums", debian_dir);
    write_array_file(md5_path, md5s);
    free(md5_path);

    datafile = build_string("%s/data.tar.xz", out);
    char **data_list = array_get(entries, NULL);
    Archive *data_archive = archive_new();
    archive_set_type(data_archive, "tar", "xz");
    archive_write(data_archive, datafile, data_list);
    archive_unref(data_archive);
    free_strings(data_list);

    if (chdir(debian_dir) != 0) {
        char *msg = build_string(_("Failed to change directory to: %s\n"), debian_dir);
        error_add(msg);
        free(msg);
        goto deb_create_cleanup;
    }
    collect_entries("", control_entries, NULL, NULL, NULL, NULL);
    controlfile = build_string("%s/control.tar.xz", out);
    char **control_list = array_get(control_entries, NULL);
    Archive *control_archive = archive_new();
    archive_set_type(control_archive, "tar", "xz");
    archive_write(control_archive, controlfile, control_list);
    archive_unref(control_archive);
    free_strings(control_list);

    binaryfile = build_string("%s/debian-binary", out);
    writefile(binaryfile, "2.0\n");

    if (chdir(out) != 0) {
        char *msg = build_string(_("Failed to change directory to: %s\n"), out);
        error_add(msg);
        free(msg);
        goto deb_create_cleanup;
    }
    char *base_copy = strdup(src);
    char *base = basename(base_copy);
    target = build_string("%s/%s.deb", out, base);
    char *deb_files[] = { "debian-binary", "control.tar.xz", "data.tar.xz", NULL };
    Archive *deb_archive = archive_new();
    archive_set_type(deb_archive, "ar", "none");
    archive_write(deb_archive, target, deb_files);
    archive_unref(deb_archive);
    print(_("Creating debian package to: %s\n"), target);
    free(base_copy);
    status = true;

deb_create_cleanup:
    if (debian_dir) {
        free(debian_dir);
    }
    free(src);
    if (datafile) {
        unlink(datafile);
        free(datafile);
    }
    if (controlfile) {
        unlink(controlfile);
        free(controlfile);
    }
    if (binaryfile) {
        unlink(binaryfile);
        free(binaryfile);
    }
    free(target);
    if (out) {
        free(out);
    }
    if (chdir(curdir) != 0) {
        perror("chdir");
    }
    array_unref(entries);
    array_unref(md5s);
    array_unref(control_entries);
    return status;
}

// Cached line array for the downloaded source-package catalog.
static array *catalog_cache = NULL;

// Drop the in-memory catalog cache (called after updating the catalog file).
static void catalog_cache_clear(void) {
    if (catalog_cache) {
        array_unref(catalog_cache);
        catalog_cache = NULL;
    }
}

// Load the catalog file lazily, split it into non-empty lines, and cache the
// result. Reports an error and exits if the catalog has not been generated.
static array *catalog_get_lines(void) {
    if (catalog_cache) {
        return catalog_cache;
    }
    char *catalog_path = debian_storage_path("debian/catalog");
    if (!isfile(catalog_path)) {
        error_add(_("Debian catalog does not found. Please use --update-catalog to update.\n"));
        error(2);
        free(catalog_path);
        return NULL;
    }
    char *data = readfile(catalog_path);
    free(catalog_path);
    if (!data) {
        return NULL;
    }
    array *lines = array_new();
    char **parts = split(data, "\n");
    free(data);
    if (parts) {
        for (size_t i = 0; parts[i]; i++) {
            if (strlen(parts[i]) > 0) {
                array_add(lines, parts[i]);
            }
            free(parts[i]);
        }
        free(parts);
    }
    catalog_cache = lines;
    return catalog_cache;
}

// Map a Debian dependency expression (e.g. "foo (>= 1.0) | bar") to the
// source package name recorded in the catalog. Returns an allocated string.
visible char *find_debian_pkgname_from_catalog(const char *fname) {
    if (!fname) {
        return strdup("");
    }
    char *tmp = strdup(fname);
    if(!tmp){
        return NULL;
    }
    char *sep = strchr(tmp, '|');
    if (sep) {
        *sep = '\0';
    }
    sep = strstr(tmp, " (");
    if (sep) {
        *sep = '\0';
    }
    char *name = strip(tmp);
    free(tmp);
    if (!name || strlen(name) == 0) {
        free(name);
        return strdup("");
    }
    array *lines = catalog_get_lines();
    char *result = NULL;
    if (lines) {
        char *needle = build_string(" %s ", name);
        size_t len = 0;
        char **items = array_get(lines, &len);
        // Guard the allocation and line lookup before scanning the catalog.
        for (size_t i = 0; needle && items && i < len; i++) {
            char *line = build_string("%s ", items[i]);
            if (line && strstr(line, needle)) {
                char *colon = strchr(items[i], ':');
                if (colon) {
                    char *src = calloc(1, (size_t) (colon - items[i]) + 1);
                    if (src) {
                        memcpy(src, items[i], (size_t) (colon - items[i]));
                        result = strip(src);
                        free(src);
                    }
                } else {
                    result = strip(items[i]);
                }
                free(line);
                if (result) {
                    break;
                }
            } else {
                free(line);
            }
        }
        free_strings(items);
        free(needle);
    }
    free(name);
    return result ? result : strdup("");
}

// Decompress a gzip file by piping it through gzip/gunzip in a child process.
static bool gzip_decompress_file(const char *src, const char *dst) {
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0) {
        return false;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(out);
        return false;
    }
    if (pid == 0) {
        int in = open(src, O_RDONLY);
        if (in < 0) {
            _exit(1);
        }
        if (dup2(in, STDIN_FILENO) < 0 || dup2(out, STDOUT_FILENO) < 0) {
            _exit(1);
        }
        if (in != STDIN_FILENO) {
            close(in);
        }
        if (out != STDOUT_FILENO) {
            close(out);
        }
        execlp("gzip", "gzip", "-dc", NULL);
        execlp("gunzip", "gunzip", "-c", NULL);
        _exit(127);
    }
    close(out);
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        return false;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// Download Debian's Sources.gz index, extract Package:/Binary: mappings, and
// rewrite the local catalog as "source : binary1 binary2" lines.
visible bool debian_update_catalog(void) {
    char *mirror = strdup(get_value("mirror"));
    if(!mirror){
        return false;
    }
    if (strlen(mirror) == 0) {
        free(mirror);
        mirror = strdup("https://ftp.debian.org/debian/");
        if(!mirror){
            return false;
        }
    }
    size_t mlen = strlen(mirror);
    while (mlen > 0 && mirror[mlen - 1] == '/') {
        mirror[--mlen] = '\0';
    }
    char *url = build_string("%s/dists/unstable/main/source/Sources.gz", mirror);
    free(mirror);
    char *gz_path = build_string("/tmp/.debian-catalog-%ld.gz", (long) getpid());
    char *raw_path = build_string("/tmp/.debian-catalog-%ld", (long) getpid());
    bool status = false;
    char *data = NULL;
    FILE *out = NULL;
    char *catalog_dir = NULL;
    char *catalog_path = NULL;
    char *src = NULL;

    if (!fetch(url, gz_path)) {
        warning(_("Failed to fetch debian repository index.\n"));
        error_add(_("Failed to fetch debian repository index.\n"));
        goto debian_update_catalog_cleanup;
    }
    if (!gzip_decompress_file(gz_path, raw_path)) {
        warning(_("Failed to decompress debian repository index.\n"));
        error_add(_("Failed to decompress debian repository index.\n"));
        goto debian_update_catalog_cleanup;
    }
    data = readfile(raw_path);
    if (!data) {
        warning(_("Failed to read debian repository index.\n"));
        error_add(_("Failed to read debian repository index.\n"));
        goto debian_update_catalog_cleanup;
    }
    catalog_dir = debian_storage_path("debian/");
    create_dir(catalog_dir);
    catalog_path = debian_storage_path("debian/catalog");
    out = fopen(catalog_path, "w");
    if (!out) {
        warning(_("Failed to write debian repository catalog.\n"));
        char *msg = build_string(_("Failed to write debian repository catalog: %s\n"), catalog_path);
        error_add(msg);
        free(msg);
        goto debian_update_catalog_cleanup;
    }
    // Parse stanza-by-stanza: remember the Package field and emit one catalog
    // line per Binary field.
    char *line = data;
    while (line && *line) {
        char *newline = strchr(line, '\n');
        if (newline) {
            *newline = '\0';
        }
        if (startswith(line, "Package:")) {
            free(src);
            src = strip(line + 8);
        } else if (startswith(line, "Binary:") && src) {
            char *bin = strip(line + 7);
            if (bin && strlen(bin) > 0) {
                char *spaced = str_replace(bin, ", ", " ");
                char *commas = str_replace(spaced, ",", " ");
                char *cleaned = str_replace(commas, "/", "");
                char *value = strip(cleaned);
                if (value && strlen(value) > 0) {
                    fprintf(out, "%s : %s \n", src, value);
                }
                free(value);
                free(cleaned);
                free(commas);
                free(spaced);
            }
            free(bin);
        }
        line = newline ? newline + 1 : NULL;
    }
    catalog_cache_clear();
    status = true;

debian_update_catalog_cleanup:
    if (out) {
        fclose(out);
    }
    free(src);
    free(data);
    free(catalog_path);
    free(catalog_dir);
    unlink(gz_path);
    unlink(raw_path);
    free(gz_path);
    free(raw_path);
    free(url);
    return status;
}

// Normalize dependency names using /etc/debian-names.yaml (or the bundled
// resource), map python3-* to py3-*, and remove duplicates.
static array *debian_packagename_fix(array *names) {
    array *result = array_new();
    char *data = NULL;
    bool own_data = false;
    if (isfile("/etc/debian-names.yaml")) {
        data = readfile("/etc/debian-names.yaml");
        own_data = true;
    } else {
        char *res = readfile(":/debian-names.yaml");
        if (res && strlen(res) > 0) {
            data = res;
            own_data = true;
        } else {
            free(res);
        }
    }
    char *area = NULL;
    if (data && yaml_has_area(data, "debian")) {
        area = yaml_get_area(data, "debian");
    }
    size_t len = 0;
    char **items = array_get(names, &len);
    for (size_t i = 0; i < len; i++) {
        char *key = strip(items[i]);
        if (!key || strlen(key) == 0) {
            free(key);
            continue;
        }
        char *fname = NULL;
        if (area) {
            char *mapped = yaml_get_value(area, key);
            if (mapped) {
                char *trimmed = strip(mapped);
                free(mapped);
                if (trimmed && strlen(trimmed) > 0) {
                    fname = trimmed;
                } else {
                    free(trimmed);
                }
            }
        }
        if (!fname) {
            fname = strdup(key);
        }
        if (startswith(fname, "python3-")) {
            char *fixed = str_replace(fname, "python3-", "py3-");
            free(fname);
            fname = fixed;
        }
        if (fname && strlen(fname) > 0) {
            array_add(result, fname);
        }
        free(fname);
        free(key);
    }
    free_strings(items);
    free(area);
    if (own_data) {
        free(data);
    }
    array_uniq(result);
    return result;
}

// Move Debian maintainer scripts into the payload and install a sysconf
// dispatcher that forwards the active OPERATION phase to the matching script.
static bool create_debian_sysconf_hook(const char *path, const char *name) {
    if (!path || !name || name[0] == '\0' || strchr(name, '/') != NULL ||
        strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        return true;
    }
    static const char *phases[] = { "preinst", "postinst", "prerm", "postrm", NULL };
    bool any = false;
    char *hook_root = build_string("%s/etc/ymp/debian/%s", path, name);
    if (!hook_root) {
        return false;
    }
    for (size_t i = 0; phases[i]; i++) {
        char *src = build_string("%s/DEBIAN/%s", path, phases[i]);
        if (!src) {
            free(hook_root);
            return false;
        }
        if (isfile(src)) {
            create_dir(hook_root);
            char *dst = build_string("%s/%s", hook_root, phases[i]);
            if (!dst || !move_file(src, dst)) {
                char *msg = build_string(_("Failed to install Debian hook: %s\n"), phases[i]);
                error_add(msg);
                free(msg);
                free(dst);
                free(src);
                free(hook_root);
                return false;
            }
            chmod(dst, 0755);
            free(dst);
            any = true;
        }
        free(src);
    }
    free(hook_root);
    if (!any) {
        return true;
    }
    char *sysconfdir = build_string("%s/etc/sysconf.d", path);
    char *hook = sysconfdir ? build_string("%s/%s", sysconfdir, name) : NULL;
    char *script = build_string(
        "#!/bin/sh\n"
        "case \"$OPERATION\" in\n"
        "  preinst|postinst|prerm|postrm)\n"
        "    hook=\"/etc/ymp/debian/%s/$OPERATION\"\n"
        "    if [ -x \"$hook\" ]; then exec \"$hook\" \"$@\"; fi\n"
        "    ;;\n"
        "esac\n"
        "exit 0\n",
        name);
    if (!sysconfdir || !hook || !script) {
        free(sysconfdir);
        free(hook);
        free(script);
        return false;
    }
    create_dir(sysconfdir);
    writefile(hook, script);
    chmod(hook, 0755);
    free(script);
    free(hook);
    free(sysconfdir);
    return true;
}

// Convert an extracted Debian tree's DEBIAN/control file into ymp's
// metadata.yaml format, including normalized dependency entries.
visible bool create_debian_metadata(const char *path) {
    if (!path) {
        error_add(_("Debian package path must be specified.\n"));
        return false;
    }
    char *control_path = build_string("%s/DEBIAN/control", path);
    char *control = NULL;
    if (isfile(control_path)) {
        control = readfile(control_path);
    }
    if (!control) {
        warning(_("Debian control file not found: %s\n"), control_path);
        char *msg = build_string(_("Debian control file not found: %s\n"), control_path);
        error_add(msg);
        free(msg);
        free(control_path);
        return false;
    }
    array *meta = array_new();
    array_add(meta, "ymp:\n");
    array_add(meta, "  package:\n");
    char *name = NULL;
    char **lines = split(control, "\n");
    for (size_t i = 0; lines && lines[i]; i++) {
        char *colon = strchr(lines[i], ':');
        if (!colon) {
            continue;
        }
        char *var_raw = calloc(1, (size_t) (colon - lines[i]) + 1);
        if (!var_raw) {
            continue;
        }
        memcpy(var_raw, lines[i], (size_t) (colon - lines[i]));
        char *var = strip(var_raw);
        free(var_raw);
        char *val = strip(colon + 1);
        // Ignore malformed control-file fields with missing key or value.
        if (!var || !val) {
            free(var);
            free(val);
            continue;
        }
        if (iseq(var, "Package")) {
            free(name);
            name = strdup(val);
            char *out = build_string("    name: %s\n", val);
            array_add(meta, out);
            free(out);
        } else if (iseq(var, "Version")) {
            char *out = build_string("    version: %s\n", val);
            array_add(meta, out);
            free(out);
            array_add(meta, "    release: 1\n");
        } else if (iseq(var, "Description")) {
            char *out = build_string("    description: %s\n", val);
            array_add(meta, out);
            free(out);
        } else if (iseq(var, "Depends")) {
            array_add(meta, "    depends:\n");
            array *deps = array_new();
            char **parts = split(val, ",");
            for (size_t d = 0; parts && parts[d]; d++) {
                char *dep_input = strip(parts[d]);
                if (!dep_input || strlen(dep_input) == 0) {
                    free(dep_input);
                    continue;
                }
                char *fdep = find_debian_pkgname_from_catalog(dep_input);
                if (fdep && strlen(fdep) > 0 && (!name || strcmp(fdep, name) != 0)) {
                    array_add(deps, fdep);
                }
                free(fdep);
                free(dep_input);
            }
            free_strings(parts);
            array *fixed = debian_packagename_fix(deps);
            array_unref(deps);
            size_t dlen = 0;
            char **fitems = array_get(fixed, &dlen);
            for (size_t d = 0; d < dlen; d++) {
                char *out = build_string("      - %s\n", fitems[d]);
                array_add(meta, out);
                free(out);
            }
            free_strings(fitems);
            array_unref(fixed);
        }
        free(var);
        free(val);
    }
    free_strings(lines);
    char *arch = build_string("    arch: %s\n", ARCH);
    array_add(meta, arch);
    free(arch);
    array_add(meta, "    unsafe: true\n");
    array_add(meta, "    group:\n");
    array_add(meta, "      - debian\n");
    array_add(meta, "      - unsafe\n");

    if (!create_debian_sysconf_hook(path, name)) {
        free(name);
        array_unref(meta);
        free(control);
        free(control_path);
        return false;
    }
    char *metadata_path = build_string("%s/metadata.yaml", path);
    write_array_file(metadata_path, meta);
    char *debian_dir = build_string("%s/DEBIAN/", path);
    remove_all(debian_dir);
    free(debian_dir);
    free(metadata_path);
    free(name);
    array_unref(meta);
    free(control);
    free(control_path);
    return true;
}

// Choose the output .ymp path for a converted Debian package, using --output
// or --target when set, otherwise beside the source .deb file.
static char *debian_convert_target(const char *file) {
    char *real = realpath(file, NULL);
    const char *src = real ? real : file;
    char *copy = strdup(src);
    if (endswith(copy, ".deb")) {
        copy[strlen(copy) - 4] = '\0';
    }
    char *base_copy = strdup(copy);
    char *base = basename(base_copy);
    char *target = NULL;
    char *output = get_value("output");
    if (!output || strlen(output) == 0) {
        output = get_value("target");
    }
    if (output && strlen(output) > 0) {
        create_dir(output);
        target = build_string("%s/%s.ymp", output, base);
    } else {
        target = build_string("%s.ymp", copy);
    }
    free(base_copy);
    free(copy);
    free(real);
    return target;
}

// Convert a .deb into a ymp package archive. The generated package contains
// metadata.yaml, file/link manifests, and data.tar.gz with the payload.
// Returns the allocated output path on success or NULL on failure.
visible char *debian_convert_package(const char *file) {
    if (!file) {
        error_add(_("Debian package file must be specified.\n"));
        return NULL;
    }
    char *real = realpath(file, NULL);
    if (!real) {
        warning(_("Debian package not found: %s\n"), file);
        char *msg = build_string(_("Debian package not found: %s\n"), file);
        error_add(msg);
        free(msg);
        return NULL;
    }
    char *base_copy = strdup(real);
    char *base = basename(base_copy);
    char *build_root = build_string("%s%s", get_value("BUILD_DIR"), base);
    free(base_copy);
    if (isdir(build_root)) {
        remove_all(build_root);
    }
    create_dir(build_root);

    char curdir[PATH_MAX];
    if (!getcwd(curdir, sizeof(curdir))) {
        error_add(_("Failed to determine current directory.\n"));
        free(real);
        free(build_root);
        return NULL;
    }
    char *output = build_string("%s/output", build_root);
    char *metadata_out = build_string("%s/metadata.yaml", build_root);
    char *metadata_in = build_string("%s/metadata.yaml", output);
    char *files_out = build_string("%s/files", build_root);
    char *links_out = build_string("%s/links", build_root);
    char *datafile = build_string("%s/data.tar.gz", build_root);
    char *pkgzip = build_string("%s/package.zip", build_root);
    array *paths = NULL;
    array *files = NULL;
    array *links = NULL;
    char *target = NULL;
    bool ok = false;

    // Extract, generate metadata and manifests, then package into a zip.
    if (!deb_extract(real, output)) {
        goto convert_cleanup;
    }
    if (!create_debian_metadata(output)) {
        goto convert_cleanup;
    }
    if (!move_file(metadata_in, metadata_out)) {
        char *msg = build_string(_("Failed to move Debian metadata file to: %s\n"), metadata_out);
        error_add(msg);
        free(msg);
        goto convert_cleanup;
    }
    if (chdir(output) != 0) {
        char *msg = build_string(_("Failed to change directory to: %s\n"), output);
        error_add(msg);
        free(msg);
        goto convert_cleanup;
    }
    paths = array_new();
    files = array_new();
    links = array_new();
    collect_entries("", paths, files, links, NULL, "DEBIAN");
    write_array_file(files_out, files);
    write_array_file(links_out, links);

    char **path_list = array_get(paths, NULL);
    Archive *data_archive = archive_new();
    archive_set_type(data_archive, "tar", "gzip");
    archive_write(data_archive, datafile, path_list);
    archive_unref(data_archive);
    free_strings(path_list);
    if (chdir(curdir) != 0) {
        error_add(_("Failed to restore working directory.\n"));
        goto convert_cleanup;
    }

    char *hash = calculate_sha1(datafile);
    if (!hash) {
        error_add(_("Failed to calculate Debian package archive hash.\n"));
        goto convert_cleanup;
    }
    FILE *meta = fopen(metadata_out, "a");
    if (meta) {
        fprintf(meta, "    archive-hash: %s\n", hash);
        fprintf(meta, "    archive-size: %llu\n", (unsigned long long) filesize(datafile));
        fclose(meta);
    } else {
        error_add(_("Failed to append archive information to Debian metadata.\n"));
    }
    free(hash);

    if (chdir(build_root) != 0) {
        error_add(_("Failed to change to Debian build directory.\n"));
        goto convert_cleanup;
    }
    char *zip_files[] = { "metadata.yaml", "files", "links", "data.tar.gz", NULL };
    Archive *zip_archive = archive_new();
    archive_set_type(zip_archive, "zip", "none");
    archive_write(zip_archive, pkgzip, zip_files);
    archive_unref(zip_archive);
    if (chdir(curdir) != 0) {
        error_add(_("Failed to restore working directory.\n"));
        goto convert_cleanup;
    }

    target = debian_convert_target(real);
    if (target && move_file(pkgzip, target)) {
        print(_("Creating ymp package to: %s\n"), target);
        ok = true;
    } else {
        if (target) {
            char *msg = build_string(_("Failed to move converted package to: %s\n"), target);
            error_add(msg);
            free(msg);
        } else {
            error_add(_("Failed to determine output package path.\n"));
        }
        free(target);
        target = NULL;
    }

convert_cleanup:
    // Restore cwd, free temporary arrays/paths, and remove the build root.
    if (chdir(curdir) != 0) {
        perror("chdir");
    }
    if (paths) {
        array_unref(paths);
    }
    if (files) {
        array_unref(files);
    }
    if (links) {
        array_unref(links);
    }
    free(metadata_in);
    free(metadata_out);
    free(output);
    free(files_out);
    free(links_out);
    free(datafile);
    free(pkgzip);
    remove_all(build_root);
    free(build_root);
    free(real);
    return ok ? target : NULL;
}

// Simple success/failure wrapper around debian_convert_package().
visible bool debian_convert(const char *file) {
    char *target = debian_convert_package(file);
    if (!target) {
        return false;
    }
    free(target);
    return true;
}
