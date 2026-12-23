#include <archive.h>
#include <fcntl.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <archive_entry.h>
#include <core/logger.h>
#include <core/ymp.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <utils/archive.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/string.h>

visible Archive *archive_new() {
    Archive *data = calloc(1, sizeof(Archive));
    if (!data) {
        return NULL;
    }
    data->add_list_size = 0;
    data->errors = array_new();
    data->a = array_new();
    data->preserve_perm = false;
    return data;
}

visible void archive_unref(Archive *data) {
    if (!data) {
        return;
    }
    array_unref(data->errors);
    array_unref(data->a);
    free(data->archive_path);
    free(data->target_path);
    if (data->archive) {
        archive_read_free(data->archive);
        data->archive = NULL;
    }
    free(data);
}

visible void archive_set_path(Archive *data, const char *path) {
    if (!data) {
        return;
    }
    free(data->archive_path);
    data->archive_path = path ? strdup(path) : NULL;
}

visible bool archive_load(Archive *data, const char *path) {
    debug("archive load:  %s\n", path);
    if (!data || !path) {
        return false;
    }
    free(data->archive_path);
    data->archive_path = strdup(path);
    if (!data->archive_path) {
        return false;
    }
    if (!archive_is_archive(data, path)) {
        warning(_("%s is not an archive.\n"), path);
        return false;
    }
    archive_set_type(data, "zip", "none");
    return true;
}

static void archive_load_archive(Archive *data) {
    if (data->archive) {
        archive_read_free(data->archive);
        data->archive = NULL;
    }
    // Nothing to reopen when no archive path was configured.
    if (!data->archive_path) {
        return;
    }
    data->archive = archive_read_new();
    if (!data->archive) {
        return;
    }
    archive_read_support_filter_all(data->archive);
    archive_read_support_format_all(data->archive);
    if (archive_read_open_filename(data->archive, data->archive_path, 10240) != ARCHIVE_OK) {
        char *error_msg = build_string("Failed to open archive: %s\n", archive_error_string(data->archive));
        error_add(error_msg);
        free(error_msg);
        archive_read_free(data->archive);
        data->archive = NULL;
    }
}

visible void archive_set_target(Archive *data, const char *target) {
    debug("set archive target:  %s\n", target);
    free(data->target_path);
    data->target_path = strdup(target);
}

visible bool archive_is_archive(Archive *data, const char *path) {
    debug("check is archive:  %s\n", path);
    if (!data || !path) {
        return false;
    }
    if (data->archive) {
        archive_read_free(data->archive);
        data->archive = NULL;
    }
    data->archive = archive_read_new();
    if (!data->archive) {
        return false;
    }
    archive_read_support_filter_all(data->archive);
    archive_read_support_format_all(data->archive);
    int result = archive_read_open_filename(data->archive, path, 10240);
    bool valid = false;
    if (result == ARCHIVE_OK) {
        // libarchive opens arbitrary readable files successfully; probe the
        // first header to distinguish real archives from plain files.
        struct archive_entry *entry = NULL;
        int header = archive_read_next_header(data->archive, &entry);
        if (header == ARCHIVE_OK) {
            valid = true;
        } else if (header == ARCHIVE_EOF) {
            valid = archive_format(data->archive) != 0;
        }
    }
    archive_read_close(data->archive);
    archive_read_free(data->archive);
    data->archive = NULL;
    return valid;
}

visible char **archive_list_files(Archive *data, size_t *len) {
    debug("list archive files\n");
    if (!data) {
        return NULL;
    }
    // Reset the cached listing so repeated calls do not accumulate entries.
    array_clear(data->a);
    archive_load_archive(data);
    if (!data->archive) {
        return NULL;
    }
    struct archive_entry *entry;
    while (archive_read_next_header(data->archive, &entry) == ARCHIVE_OK) {
        array_add(data->a, archive_entry_pathname(entry));
        archive_read_data_skip(data->archive);
    }
    archive_read_close(data->archive);
    archive_read_free(data->archive);
    data->archive = NULL;

    return array_get(data->a, len);
}

visible void archive_add(Archive *data, const char *path) {
    debug("archive add file: %s\n", path);
    array_add(data->a, path);
}

visible void archive_create(Archive *data) {
    size_t len;
    char **files = array_get(data->a, &len);
    archive_write(data, data->archive_path, files);
    for (size_t i = 0; i < len; i++) {
        free(files[i]);
    }
    free(files);
}

// Reject archive entry names that are absolute or contain ".." components,
// preventing writes outside the extraction root.
static bool archive_path_is_safe(const char *path) {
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
        size_t len = (size_t) (p - start);
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            return false;
        }
    }
    return true;
}

// Verify that a symlink target stays within the extraction root by tracking
// its effective directory depth relative to the entry's location.
static bool archive_symlink_target_is_safe(const char *entry_path, const char *target) {
    if (!target || target[0] == '/') {
        return false;
    }
    int depth = -1;
    for (const char *p = entry_path; *p;) {
        while (*p == '/') {
            p++;
        }
        if (!*p) {
            break;
        }
        while (*p && *p != '/') {
            p++;
        }
        depth++;
    }
    if (depth < 0) {
        depth = 0;
    }
    for (const char *p = target; *p;) {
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
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (--depth < 0) {
                return false;
            }
        } else if (!(len == 1 && start[0] == '.')) {
            depth++;
        }
    }
    return true;
}

// Return true if an absolute path stays inside the extraction root.
static bool archive_path_within_root(const char *root_real, const char *path) {
    size_t root_len = strlen(root_real);
    if (strncmp(path, root_real, root_len) != 0) {
        return false;
    }
    if (root_len > 0 && root_real[root_len - 1] == '/') {
        return true;
    }
    return path[root_len] == '\0' || path[root_len] == '/';
}

// Check that a relative symlink target from link_rel cannot climb above root.
static bool archive_relative_target_safe(const char *link_rel, const char *target) {
    if (!target || target[0] == '\0' || target[0] == '/') {
        return false;
    }
    // Count directory components containing the link.
    int depth = -1;
    for (const char *p = link_rel; *p;) {
        while (*p == '/') {
            p++;
        }
        if (!*p) {
            break;
        }
        while (*p && *p != '/') {
            p++;
        }
        depth++;
    }
    if (depth < 0) {
        depth = 0;
    }
    for (const char *p = target; *p;) {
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
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (--depth < 0) {
                return false;
            }
        } else if (!(len == 1 && start[0] == '.')) {
            depth++;
        }
    }
    return true;
}

// Check each existing parent component of rel for symlinks that escape root.
// Symlinks staying inside the extraction root (such as lib -> lib64) are
// legitimate package payload paths and must remain usable.
static bool archive_parent_has_symlink(const char *root, const char *rel) {
    if (!root || !rel) {
        return true;
    }
    char *root_real = realpath(root, NULL);
    if (!root_real) {
        root_real = strdup(root);
        if (!root_real) {
            return true;
        }
    }
    char *full = build_string("%s/%s", root_real, rel);
    if (!full) {
        free(root_real);
        return true;
    }
    size_t root_len = strlen(root_real);
    bool unsafe = false;
    for (char *p = full + root_len + 1; *p; p++) {
        if (*p != '/') {
            continue;
        }
        *p = '\0';
        struct stat st;
        if (lstat(full, &st) == 0 && S_ISLNK(st.st_mode)) {
            char *resolved = realpath(full, NULL);
            if (resolved) {
                if (!archive_path_within_root(root_real, resolved)) {
                    unsafe = true;
                }
                free(resolved);
            } else {
                char link[PATH_MAX];
                ssize_t len = readlink(full, link, sizeof(link) - 1);
                if (len <= 0) {
                    unsafe = true;
                } else {
                    link[len] = '\0';
                    const char *link_rel = full + root_len + 1;
                    if (!archive_relative_target_safe(link_rel, link)) {
                        unsafe = true;
                    }
                }
            }
        }
        *p = '/';
        if (unsafe) {
            break;
        }
    }
    free(full);
    free(root_real);
    return unsafe;
}

static void archive_extract_fn(Archive *data, const char *path, bool all) {
    archive_load_archive(data);
    if (!data->archive) {
        return;
    }
    if (data->target_path == NULL) {
        error_add("Archive target path is not set\n");
        // Close the archive instead of terminating the whole process.
        archive_read_close(data->archive);
        archive_read_free(data->archive);
        data->archive = NULL;
        return;
    }
    struct archive_entry *entry;
    while (archive_read_next_header(data->archive, &entry) == ARCHIVE_OK) {
        const char *entry_path = archive_entry_pathname(entry);
        char *target_file = NULL;
        if (!entry_path || strlen(entry_path) == 0) {
            continue;
        }
        // Skip unsafe paths rather than extracting them and report an error.
        if (!archive_path_is_safe(entry_path)) {
            warning(_("Skipping unsafe archive entry: %s\n"), entry_path);
            error_add("Unsafe archive entry path\n");
            continue;
        }
        if (strcmp(entry_path, path) != 0 && !all) {
            continue;
        }
        // Never write through a pre-existing symlink in the destination tree.
        if (archive_parent_has_symlink(data->target_path, entry_path)) {
            warning(_("Skipping archive entry through symlink: %s\n"), entry_path);
            error_add("Archive entry traverses a symbolic link\n");
            continue;
        }
        target_file = build_string("%s/%s", data->target_path, entry_path);
        if (!target_file) {
            continue;
        }
        info(_("Extracting: %s\n"), entry_path);
        mode_t mode = archive_entry_filetype(entry);
        if (S_ISDIR(mode)) {
            // Replace existing non-directory entries so the directory can be
            // created safely at this path.
            if (issymlink(target_file) || isfile(target_file)) {
                unlink(target_file);
            }
            if (!isdir(target_file)) {
                create_dir(target_file);
            }
            free(target_file);
            continue;
        }
        char *dir = strdup(target_file);
        if (dir) {
            char *parent = dirname(dir);
            if (!isdir(parent)) {
                create_dir(parent);
            }
            free(dir);
        }
        if (issymlink(target_file) || isfile(target_file)) {
            unlink(target_file);
        }
        if (S_ISLNK(mode)) {
            if (isdir(target_file)) {
                free(target_file);
                continue;
            }
            const char *link_target = archive_entry_symlink(entry);
            // Refuse links with no target or a target that escapes the root.
            if (link_target == NULL ||
                !archive_symlink_target_is_safe(entry_path, link_target)) {
                warning(_("Skipping unsafe symbolic link: %s\n"), entry_path);
                error_add("Unsafe symbolic link target\n");
                free(target_file);
                continue;
            }
            if (symlink(link_target, target_file) != 0) {
                char *error_msg = build_string("Failed to create symbolic link: %s -> %s\n", target_file, link_target);
                error_add(error_msg);
                free(error_msg);
                free(target_file);
                goto extract_cleanup;
            }
            free(target_file);
            continue;
        } else if (S_ISREG(mode)) {
            FILE *file = fopen(target_file, "wb");
            if (file == NULL) {
                char *error_msg = build_string("Failed to open file for writing: %s\n", target_file);
                error_add(error_msg);
                free(error_msg);
                free(target_file);
                goto extract_cleanup;
            }
            char buffer[4096];
            ssize_t size;
            while ((size = archive_read_data(data->archive, buffer, sizeof(buffer))) > 0) {
                if (fwrite(buffer, 1, (size_t) size, file) != (size_t) size) {
                    error_add("Failed to write archive entry\n");
                    break;
                }
            }
            if (size < 0) {
                error_add("Failed to read archive entry data\n");
            }
            mode_t perm = archive_entry_perm(entry);
            fclose(file);
            if (data->preserve_perm) {
                chmod(target_file, perm);
            } else {
                chmod(target_file, 0755);
            }
            free(target_file);
        } else {
            print(_("Skip unsupported archive entry: %s\n"), entry_path);
            free(target_file);
        }
    }
extract_cleanup:
    // Single cleanup path for normal completion and fatal extraction errors.
    if (data->archive) {
        archive_read_close(data->archive);
        archive_read_free(data->archive);
        data->archive = NULL;
    }
}

visible void archive_extract_all(Archive *data) {
    archive_extract_fn(data, "", true);
}
visible void archive_extract(Archive *data, const char *path) {
    archive_extract_fn(data, path, false);
}

visible char *archive_readfile(Archive *data, const char *file_path) {
    debug("archive read file: %s\n", file_path);
    if (!data || !file_path) {
        return NULL;
    }
    archive_load_archive(data);
    if (!data->archive) {
        return NULL;
    }
    struct archive_entry *entry;
    char *ret = NULL;
    while (archive_read_next_header(data->archive, &entry) == ARCHIVE_OK) {
        const char *entry_path = archive_entry_pathname(entry);
        if (!entry_path || strcmp(entry_path, file_path) != 0)
            continue;
        // Bound the allocation using the entry size and reject negative sizes.
        la_int64_t entry_size = archive_entry_size(entry);
        if (entry_size < 0 || entry_size > (la_int64_t) (512UL * 1024 * 1024)) {
            error_add("Invalid or oversized archive entry\n");
            break;
        }
        size_t size = (size_t) entry_size;
        ret = (char *) calloc(1, size + 1);
        if (ret == NULL) {
            char *error_msg = build_string("Memory allocation failed\n");
            error_add(error_msg);
            free(error_msg);
            break;
        }
        ssize_t bytes_read = archive_read_data(data->archive, ret, size);
        if (bytes_read < 0) {
            char *error_msg = build_string("Failed to read file: %s\n", archive_error_string(data->archive));
            error_add(error_msg);
            free(error_msg);
            free(ret);
            ret = NULL;
            break;
        }
        ret[bytes_read] = '\0';
        break;
    }
    archive_read_close(data->archive);
    archive_read_free(data->archive);
    data->archive = NULL;
    return ret;
}

#include <sys/stat.h>

visible void archive_set_type(Archive *data, const char *form, const char *filt) {
    debug("archive type changed: %s %s\n", form, filt);
    if (strcmp(form, "zip") == 0)
        data->aformat = zip;
    else if (strcmp(form, "tar") == 0)
        data->aformat = tar;
    else if (strcmp(form, "p7zip") == 0)
        data->aformat = p7zip;
    else if (strcmp(form, "cpio") == 0)
        data->aformat = cpio;
    else if (strcmp(form, "ar") == 0)
        data->aformat = ar;

    if (strcmp(filt, "none") == 0)
        data->afilter = filter_none;
    else if (strcmp(filt, "gzip") == 0)
        data->afilter = filter_gzip;
    else if (strcmp(filt, "xz") == 0)
        data->afilter = filter_xz;
}

visible void archive_write(const Archive *data, const char *outname, char **filename) {
    struct archive *a;
    struct archive_entry *entry;
    struct stat st;
    char buff[8192];
    ssize_t len;
    int fd;
    int e;

    a = archive_write_new();
    /* compress format */
    if (data->afilter == filter_gzip) {
        archive_write_add_filter_gzip(a);
    } else if (data->afilter == filter_xz) {
        archive_write_add_filter_xz(a);
    } else {
        archive_write_add_filter_none(a);
    }
    /* archive format */
    if (data->aformat == tar) {
        e = (archive_write_set_format_gnutar(a) != ARCHIVE_OK);
    } else if (data->aformat == p7zip) {
        e = (archive_write_set_format_7zip(a) != ARCHIVE_OK);
    } else if (data->aformat == cpio) {
        e = (archive_write_set_format_cpio(a) != ARCHIVE_OK);
    } else if (data->aformat == ar) {
        e = (archive_write_set_format_ar_bsd(a) != ARCHIVE_OK);
    } else {
        e = (archive_write_set_format_zip(a) != ARCHIVE_OK);
    }
    if (e) {
        error_add("Libarchive error!\n");
        archive_write_free(a);
        return;
    }

    if (archive_write_open_filename(a, outname) != ARCHIVE_OK) {
        char *error_msg = build_string("Failed to open archive for writing: %s\n", archive_error_string(a));
        error_add(error_msg);
        free(error_msg);
        archive_write_free(a);
        return;
    }

    while (*filename) {
        debug("archive write : %s\n", filename[0]);
        if (lstat(*filename, &st) != 0) {
            warning(_("Non-existent entry detected: %s\n"), *filename);
            filename++;
            continue;
        }
        // Store entry names without absolute roots or unsafe relative
        // prefixes so archives created from absolute paths stay extractable.
        const char *entry_path = *filename;
        while (*entry_path == '/') {
            entry_path++;
        }
        while (entry_path[0] == '.' && entry_path[1] == '.' && entry_path[2] == '/') {
            entry_path += 3;
        }
        while (entry_path[0] == '.' && entry_path[1] == '/') {
            entry_path += 2;
        }
        while (*entry_path == '/') {
            entry_path++;
        }
        if (*entry_path == '\0') {
            entry_path = ".";
        }
        entry = archive_entry_new();
        archive_entry_set_pathname(entry, entry_path);
        archive_entry_set_mtime(entry, st.st_mtime, 0);
        archive_entry_set_perm(entry, st.st_mode & 07777);
        bool entry_error = false;
        if (S_ISBLK(st.st_mode)) {
            archive_entry_set_filetype(entry, AE_IFBLK);
            archive_entry_set_size(entry, 0);
        } else if (S_ISCHR(st.st_mode)) {
            archive_entry_set_filetype(entry, AE_IFCHR);
            archive_entry_set_size(entry, 0);
        } else if (S_ISDIR(st.st_mode)) {
            archive_entry_set_filetype(entry, AE_IFDIR);
            archive_entry_set_size(entry, 0);
        } else if (S_ISFIFO(st.st_mode)) {
            archive_entry_set_filetype(entry, AE_IFIFO);
            archive_entry_set_size(entry, 0);
        } else if (S_ISLNK(st.st_mode)) {
            char link[PATH_MAX];
            len = readlink(*filename, link, sizeof(link) - 1);
            if (len < 0) {
                error_add("Failed to create archive\n");
                archive_entry_free(entry);
                break;
            }
            link[len] = '\0';
            archive_entry_set_filetype(entry, AE_IFLNK);
            archive_entry_set_symlink(entry, link);
            archive_entry_set_size(entry, 0);
        } else if (S_ISREG(st.st_mode)) {
            archive_entry_set_filetype(entry, AE_IFREG);
            archive_entry_set_size(entry, st.st_size);
        } else if (S_ISSOCK(st.st_mode)) {
            archive_entry_set_filetype(entry, AE_IFSOCK);
            archive_entry_set_size(entry, 0);
        } else {
            archive_entry_set_filetype(entry, AE_IFREG);
            archive_entry_set_size(entry, 0);
            error_add("Failed to create archive\n");
            entry_error = true;
        }
        if (entry_error) {
            archive_entry_free(entry);
            archive_write_close(a);
            archive_write_free(a);
            return;
        }
        // Stop if libarchive refuses the entry header.
        if (archive_write_header(a, entry) != ARCHIVE_OK) {
            error_add("Failed to write archive header\n");
            archive_entry_free(entry);
            break;
        }
        if (S_ISREG(st.st_mode)) {
            fd = open(*filename, O_RDONLY);
            if (fd >= 0) {
                // Propagate short writes instead of silently producing a
                // truncated archive.
                while ((len = read(fd, buff, sizeof(buff))) > 0) {
                    if (archive_write_data(a, buff, (size_t) len) != len) {
                        error_add("Failed to write archive data\n");
                        break;
                    }
                }
                close(fd);
            }
        }
        archive_entry_free(entry);
        filename++;
    }
    archive_write_close(a);
    archive_write_free(a);
}
