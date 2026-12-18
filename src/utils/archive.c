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
    data->preserve_perm = true;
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
    archive_read_close(data->archive);
    archive_read_free(data->archive);
    data->archive = NULL;
    return result == ARCHIVE_OK;
}

visible char **archive_list_files(Archive *data, size_t *len) {
    debug("list archive files\n");
    if (!data) {
        return NULL;
    }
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

static void archive_extract_fn(Archive *data, const char *path, bool all) {
    archive_load_archive(data);
    if (!data->archive) {
        return;
    }
    if (data->target_path == NULL) {
        error_add("Archive target path is not set\n");
        error(3);
        return;
    }
    struct archive_entry *entry;
    while (archive_read_next_header(data->archive, &entry) == ARCHIVE_OK) {
        const char *entry_path = archive_entry_pathname(entry);
        char *target_file = NULL;
        if (strlen(entry_path) == 0) {
            continue;
        } else if (strcmp(entry_path, path) != 0 && !all) {
            continue;
        }
        target_file = build_string("%s/%s", data->target_path, entry_path);
        info(_("Extracting: %s\n"), entry_path);
        /* Check if entry is a directory */
        mode_t mode = archive_entry_filetype(entry);
        if (S_ISDIR(mode)) {
            /* Create the directory if it doesn't exist */
            if (access(target_file, F_OK) != -1) {
                free(target_file);
                continue;
            }
            create_dir(target_file);
            free(target_file);
            continue;
        }
        char *dir = strdup(target_file);
        char *parent = dirname(dir);
        if (!isdir(parent)) {
            create_dir(parent);
        }
        free(dir);
        if (issymlink(target_file) || isfile(target_file)) {
            unlink(target_file);
        }
        if (S_ISLNK(mode)) {
            if (isdir(target_file)) {
                free(target_file);
                continue;
            }
            const char *link_target = archive_entry_symlink(entry);
            if (link_target != NULL) {
                if (symlink(link_target, target_file) != 0) {
                    char *error_msg = build_string("Failed to create symbolic link: %s -> %s\n", target_file, link_target);
                    error_add(error_msg);
                    free(error_msg);
                    free(target_file);
                    error(3);
                }
                free(target_file);
                continue;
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
                error(3);
            }
            char buffer[4096];
            ssize_t size;
            while ((size = archive_read_data(data->archive, buffer, sizeof(buffer))) > 0) {
                fwrite(buffer, 1, size, file);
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
    archive_read_close(data->archive);
    archive_read_free(data->archive);
    data->archive = NULL;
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
        size_t size = archive_entry_size(entry);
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
        entry = archive_entry_new();
        archive_entry_set_pathname(entry, *filename);
        archive_entry_set_mtime(entry, st.st_mtime, 0);
        archive_entry_set_perm(entry, st.st_mode & 07777);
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
        }
        if (has_error()) {
            archive_entry_free(entry);
            error(2);
            archive_write_close(a);
            archive_write_free(a);
            return;
        }
        archive_write_header(a, entry);
        if (S_ISREG(st.st_mode)) {
            fd = open(*filename, O_RDONLY);
            if (fd >= 0) {
                while ((len = read(fd, buff, sizeof(buff))) > 0) {
                    archive_write_data(a, buff, len);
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
