#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <sys/stat.h>
#include <utils/archive.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/string.h>

static VariableManager *vars;

// Comparator for sorting directory entries alphabetically.
static int name_compare(const void *a, const void *b) {
    const char *sa = *(const char *const *) a;
    const char *sb = *(const char *const *) b;
    return strcmp(sa, sb);
}

// Add a file or directory tree to the archive recursively. Directory entries
// are sorted so archive output is deterministic.
static bool compress_add_path(Archive *archive, const char *path, bool ar_format) {
    struct stat st;
    if (!path || lstat(path, &st) != 0) {
        char *msg = build_string(_("File not found: %s\n"), path ? path : "");
        error_add(msg);
        free(msg);
        return false;
    }
    if (!S_ISDIR(st.st_mode)) {
        // The ar format only stores regular file members.
        if (ar_format && !S_ISREG(st.st_mode)) {
            return true;
        }
        archive_add(archive, path);
        return true;
    }
    if (!ar_format) {
        archive_add(archive, path);
    }
    char **entries = listdir(path);
    if (!entries) {
        return true;
    }
    size_t count = 0;
    while (entries[count]) {
        count++;
    }
    qsort(entries, count, sizeof(char *), name_compare);
    bool ok = true;
    for (size_t i = 0; entries[i]; i++) {
        // Skip the "." and ".." entries returned by listdir().
        if (iseq(entries[i], ".") || iseq(entries[i], "..")) {
            free(entries[i]);
            continue;
        }
        char *child = build_string("%s/%s", path, entries[i]);
        if (!compress_add_path(archive, child, ar_format)) {
            ok = false;
        }
        free(child);
        free(entries[i]);
    }
    free(entries);
    return ok;
}

// Map user-facing archive type names to libarchive type names; empty defaults
// to zip and unknown values are rejected with NULL.
static const char *normalize_type(const char *value) {
    if (!value || strlen(value) == 0) {
        return "zip";
    }
    if (iseq(value, "zip") || iseq(value, "tar") || iseq(value, "p7zip") ||
        iseq(value, "cpio") || iseq(value, "ar")) {
        return value;
    }
    if (iseq(value, "7z") || iseq(value, "7zip")) {
        return "p7zip";
    }
    return NULL;
}

// Normalize compression algorithm aliases; empty or "none" means no filter.
static const char *normalize_algorithm(const char *value) {
    if (!value || strlen(value) == 0 || iseq(value, "none")) {
        return "none";
    }
    if (iseq(value, "gzip") || iseq(value, "gz")) {
        return "gzip";
    }
    if (iseq(value, "xz")) {
        return "xz";
    }
    return NULL;
}

static int compress_main(char **args) {
    if (!args || !args[0]) {
        error_add(_("Output archive is not specified.\n"));
        return 1;
    }
    const char *type = normalize_type(variable_get_value(vars, "type"));
    if (!type) {
        error_add(_("Unsupported archive format.\n"));
        return 1;
    }
    const char *algorithm = normalize_algorithm(variable_get_value(vars, "algorithm"));
    if (!algorithm) {
        error_add(_("Unsupported compression algorithm.\n"));
        return 1;
    }

    Archive *archive = archive_new();
    if (!archive) {
        error_add(_("Failed to allocate archive.\n"));
        return 1;
    }
    // args[0] is the output archive; remaining arguments are input paths.
    archive_set_path(archive, args[0]);
    archive_set_type(archive, type, algorithm);
    bool ar_format = iseq(type, "ar");
    bool status = true;
    for (size_t i = 1; args[i]; i++) {
        if (!compress_add_path(archive, args[i], ar_format)) {
            status = false;
        }
    }
    if (status) {
        archive_create(archive);
    }
    archive_unref(archive);
    return status ? 0 : 1;
}

// Register the "compress" operation and its CLI options.
visible void plugin_init(Ymp *ymp) {
    vars = ymp->variables;
    Operation op;
    memset(&op, 0, sizeof(op));
    op.name = "compress";
    op.alias = "prs";
    op.description = _("Compress file or directories.");
    op.min_args = 1;
    op.help = help_new();
    help_add_parameter(op.help, "--algorithm", _("compress algorithm"));
    help_add_parameter(op.help, "--type", _("archive format"));
    help_add_string(op.help, _("OUTPUT [FILE...] : output archive and entries"));
    op.call = (callback) compress_main;
    operation_register(ymp->manager, op);
}
