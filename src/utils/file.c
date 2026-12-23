#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <limits.h>
#include <sched.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <utils/array.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/string.h>

visible bool isdir(const char *path) {
    debug("check is directory: %s\n", path);
    if (path == NULL || issymlink(path)) {
        return false;
    }
    DIR *dir = opendir(path);
    if (dir) {
        closedir(dir);
        return true;
    }
    return false;
}

visible void create_dir(const char *dir) {
    debug("create directory: %s\n", dir);
    if (!dir || dir[0] == '\0') {
        return;
    }
    char tmp[PATH_MAX];
    char *p = NULL;
    // Refuse truncated paths instead of creating the wrong directory.
    int written = snprintf(tmp, sizeof(tmp), "%s", dir);
    if (written < 0 || (size_t) written >= sizeof(tmp)) {
        return;
    }
    size_t len = strlen(tmp);

    // Remove trailing slash if present, but keep the root directory "/".
    if (len > 1 && tmp[len - 1] == '/') {
        tmp[len - 1] = '\0';
    }

    // Create directories in the path
    for (p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';         // Temporarily terminate the string
            mkdir(tmp, 0755);  // Create the directory
            *p = '/';          // Restore the string
        }
    }
    mkdir(tmp, 0755);  // Create the final directory
}

visible char **listdir(const char *path) {
    debug("list directory: %s\n", path);
    DIR *dp;
    dp = opendir(path);
    array *a = array_new();
    if (dp != NULL) {
        struct dirent *ep;
        while ((ep = readdir(dp))) {
            array_add(a, ep->d_name);
        }
        (void) closedir(dp);
    }
    size_t len = 0;
    char **dirs = array_get(a, &len);
    array_unref(a);
    return dirs;
}

static void find_operation(array *array, const char *path) {
    debug("find files from: %s\n", path);
    char **inodes = listdir(path);
    int i = 0;
    while (inodes[i]) {
        if (iseq(inodes[i], "..") || iseq(inodes[i], ".")) {
            free(inodes[i]);
            i++;
            continue;
        }
        char *inode = build_string("%s/%s", path, inodes[i]);
        if (isdir(inode)) {
            find_operation(array, inode);
        } else {
            array_add(array, inode);
        }
        free(inode);
        free(inodes[i]);
        i++;
    }
    free(inodes);
}

visible char **find(const char *path) {
    debug("find files: %s\n", path);
    array *a = array_new();
    find_operation(a, path);
    size_t len;
    char **list = array_get(a, &len);
    array_unref(a);
    return list;
}

visible void format_size(char *buf, size_t buf_len, size_t bytes) {
    if (bytes >= 1024 * 1024 * 1024) {
        snprintf(buf, buf_len, "%zu.%zuGB", bytes / (1024 * 1024 * 1024),
                 (bytes % (1024 * 1024 * 1024)) / (1024 * 1024 * 102));
    } else if (bytes >= 1024 * 1024) {
        snprintf(buf, buf_len, "%zu.%zuMB", bytes / (1024 * 1024),
                 (bytes % (1024 * 1024)) / (1024 * 102));
    } else if (bytes >= 1024) {
        snprintf(buf, buf_len, "%zu.%zuKB", bytes / 1024,
                 (bytes % 1024) / 102);
    } else {
        snprintf(buf, buf_len, "%zuB", bytes);
    }
}

visible void writefile(const char *path, const char *data) {
    debug("write to file: %s\n", path);
    FILE *file = fopen(path, "w");
    if (file == NULL) {
        perror("Error opening file");
        char *msg = build_string("Failed to open file for writing: %s\n", path ? path : "");
        error_add(msg);
        free(msg);
        return;
    }

    size_t length = strlen(data);
    size_t written = fwrite(data, sizeof(char), length, file);
    if (written != length) {
        perror("Error writing to file");
        char *msg = build_string("Failed to write file: %s\n", path ? path : "");
        error_add(msg);
        free(msg);
    }

    fclose(file);
}
visible char *getoutput_unshare(char *argv[], int flags) {
    int pipefd[2];
    if (pipe(pipefd) == -1) {
        perror("pipe");
        return NULL;
    }
    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        close(pipefd[0]);
        close(pipefd[1]);
        return NULL;
    }
    bool nosandbox = get_bool("no-sandbox");
    if (pid == 0) {  // Child process
        // Close the read end of the pipe
        close(pipefd[0]);

        // Redirect stdout to the write end of the pipe
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);  // Close the original write end

        // unshare flags; fail the command if namespace isolation fails.
        if (!nosandbox && flags != 0 && unshare(flags) < 0) {
            _exit(EXIT_FAILURE);
        }
        // Execute the command
        execvp(argv[0], argv);

        // If execvp returns, it must have failed
        perror("execvp");
        _exit(EXIT_FAILURE);
    } else {  // Parent process
        // Close the write end of the pipe
        close(pipefd[1]);

        // Read the output from the read end of the pipe
        char *ret = NULL;
        size_t bufsize = 1024;
        ret = calloc(bufsize, sizeof(char));
        if (!ret) {
            perror("Memory allocation error");
            error_add("Failed to allocate memory for command output\n");
            close(pipefd[0]);
            int status;
            wait(&status);
            return NULL;
        }

        size_t total_read = 0;
        char buff[1024];
        ssize_t bytes_read;
        while ((bytes_read = read(pipefd[0], buff, sizeof(buff) - 1)) > 0) {
            buff[bytes_read] = '\0';  // Null-terminate the buffer
            size_t len = total_read + bytes_read + 1;
            if (len > bufsize) {
                // Resize buffer if needed
                bufsize = len * 2;
                char *tmp = realloc(ret, bufsize);
                if (!tmp) {
                    perror("Memory reallocation error");
                    error_add("Failed to reallocate memory for command output\n");
                    free(ret);
                    close(pipefd[0]);
                    int status;
                    wait(&status);
                    return NULL;
                }
                ret = tmp;
            }
            strncat(ret, buff, bytes_read);
            total_read += bytes_read;
        }

        close(pipefd[0]);  // Close the read end of the pipe

        // Wait for the child process to finish
        int status;
        wait(&status);

        // Trim the buffer to the actual size needed
        char *trimmed = realloc(ret, (strlen(ret) + 1) * sizeof(char));
        if (trimmed) {
            ret = trimmed;
        }

        return ret;
    }
}

visible bool copy_file(const char *sourceFile, const char *destFile) {
    debug("Copy file: %s -> %s\n", sourceFile, destFile);
    int source, dest;
    // A smaller stack buffer keeps copy_file safe on threads with modest stacks.
    char buffer[64 * 1024];
    ssize_t bytesRead;

    struct stat statbuf;

    // Check if the source file is a symlink
    if (lstat(sourceFile, &statbuf) < 0) {
        perror("Error getting file status");
        char *msg = build_string("Failed to access source file: %s\n", sourceFile ? sourceFile : "");
        error_add(msg);
        free(msg);
        return false;
    }

    // If it's a symlink, read the target
    if (S_ISLNK(statbuf.st_mode)) {
        char target[PATH_MAX];
        ssize_t len = readlink(sourceFile, target, sizeof(target) - 1);
        if (len < 0) {
            perror("Error reading symlink");
            char *msg = build_string("Failed to read symbolic link: %s\n", sourceFile ? sourceFile : "");
            error_add(msg);
            free(msg);
            return false;
        }
        target[len] = '\0';
        // Create a symbolic link
        if (symlink(target, destFile) == -1) {
            perror("Error creating symlink");
            char *msg = build_string("Failed to create symbolic link: %s\n", destFile ? destFile : "");
            error_add(msg);
            free(msg);
            return false;
        }
        return true;
    }

    // Open the source file in read-only mode
    source = open(sourceFile, O_RDONLY);
    if (source < 0) {
        perror("Error opening source file");
        char *msg = build_string("Failed to open source file: %s\n", sourceFile ? sourceFile : "");
        error_add(msg);
        free(msg);
        return false;
    }

    // Create destination file directory
    char *dir = strdup(destFile);
    if (!dir) {
        close(source);
        return false;
    }
    char *parent = dirname(dir);
    create_dir(parent);
    free(dir);

    // Open the destination file in write-only mode, create it if it doesn't exist
    dest = open(destFile, O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
    if (dest < 0) {
        perror("Error opening destination file");
        char *msg = build_string("Failed to open destination file: %s\n", destFile ? destFile : "");
        error_add(msg);
        free(msg);
        close(source);
        return false;
    }

    // Copy the file content, retrying interrupted calls and handling partial
    // writes so the entire source is copied without data loss.
    while (1) {
        bytesRead = read(source, buffer, sizeof(buffer));
        if (bytesRead < 0 && errno == EINTR) {
            continue;
        }
        if (bytesRead <= 0) {
            break;
        }
        ssize_t offset = 0;
        while (offset < bytesRead) {
            ssize_t written = write(dest, buffer + offset, (size_t) (bytesRead - offset));
            if (written < 0) {
                if (errno == EINTR) {
                    continue;
                }
                perror("Error writing file");
                char *msg = build_string("Failed to write destination file: %s\n", destFile ? destFile : "");
                error_add(msg);
                free(msg);
                close(source);
                close(dest);
                return false;
            }
            if (written == 0) {
                char *msg = build_string("Failed to write destination file: %s\n", destFile ? destFile : "");
                error_add(msg);
                free(msg);
                close(source);
                close(dest);
                return false;
            }
            offset += written;
        }
    }
    if (bytesRead < 0) {
        char *msg = build_string("Failed to read source file: %s\n", sourceFile ? sourceFile : "");
        error_add(msg);
        free(msg);
        close(source);
        close(dest);
        return false;
    }

    // Close the files
    close(source);
    close(dest);
    // Preserve the source file permissions.
    chmod(destFile, statbuf.st_mode & 07777);
    return true;
}

// Function to copy a directory recursively
visible bool copy_directory(const char *sourceDir, const char *destDir) {
    struct stat st;
    if (stat(sourceDir, &st) != 0) {
        print(_("Error accessing source directory: %s\n"), sourceDir);
        return false;
    }

    // Create the destination directory
    if (!isdir(destDir) && mkdir(destDir, st.st_mode) != 0) {
        print(_("Error creating destination directory: %s\n"), destDir);
        return false;
    }

    DIR *dir = opendir(sourceDir);
    if (dir == NULL) {
        print(_("Error opening source directory: %s\n"), sourceDir);
        return false;
    }

    const struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        // Skip the "." and ".." entries
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }

        // Allocate child paths dynamically so deep or long paths are not cut
        // off by fixed-size stack buffers.
        char *sourcePath = build_string("%s/%s", sourceDir, entry->d_name);
        char *destPath = build_string("%s/%s", destDir, entry->d_name);
        if (!sourcePath || !destPath) {
            free(sourcePath);
            free(destPath);
            closedir(dir);
            return false;
        }
        // lstat identifies real directories without following symlinked ones.
        struct stat entry_st;
        bool is_dir = lstat(sourcePath, &entry_st) == 0 && S_ISDIR(entry_st.st_mode);
        bool ok = is_dir ? copy_directory(sourcePath, destPath)
                         : copy_file(sourcePath, destPath);
        free(sourcePath);
        free(destPath);
        if (!ok) {
            closedir(dir);
            return false;
        }
    }

    closedir(dir);
    return true;
}

visible bool move_file(const char *src, const char *dest) {
    debug("Move file: %s -> %s\n", src, dest);
    int status = rename(src, dest);
    if (status < 0) {
        struct stat st;
        bool moved = lstat(src, &st) == 0 && S_ISDIR(st.st_mode)
                         ? (copy_directory(src, dest) && remove_all(src))
                         : (copy_file(src, dest) && unlink(src) == 0);
        if (!moved) {
            perror("Failed to move file!");
            char *msg = build_string("Failed to move file: %s -> %s\n", src ? src : "", dest ? dest : "");
            error_add(msg);
            free(msg);
            return false;
        }
    }
    return true;
}

visible char *sreadlink(const char *path) {
    // Grow the buffer until readlink reports that the whole target fit.
    size_t bufsize = 256;
    char *buf = calloc(bufsize, sizeof(char));
    if (buf == NULL) {
        perror("calloc");
        return NULL;
    }

    while (1) {
        ssize_t len = readlink(path, buf, bufsize - 1);
        if (len == -1) {
            perror("readlink");
            free(buf);
            return NULL;
        }
        if ((size_t) len < bufsize - 1) {
            buf[len] = '\0';
            return buf;
        }
        // Cap growth to avoid unbounded allocation on pathological links.
        if (bufsize >= 1024 * 1024) {
            free(buf);
            return NULL;
        }
        bufsize *= 2;
        char *tmp = realloc(buf, bufsize);
        if (!tmp) {
            free(buf);
            return NULL;
        }
        buf = tmp;
    }
}

visible bool remove_all(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) {
        print(_("Cannot access: %s\n"), path);
        return false;
    }

    // Check is directory
    if (S_ISDIR(st.st_mode)) {
        DIR *dir = opendir(path);
        if (!dir) {
            perror(path);  // Failed to open directory
            return false;
        }

        // Look for sub directories
        const struct dirent *e;
        while ((e = readdir(dir))) {
            // Skip ./ and ../
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) {
                continue;
            }

            // Remove each child using an allocated path to avoid truncation.
            char *child = build_string("%s/%s", path, e->d_name);
            if (!child) {
                closedir(dir);
                return false;
            }
            bool removed = remove_all(child);
            free(child);
            if (!removed) {
                closedir(dir);
                return false;
            }
        }
        closedir(dir);

        // Remove empty directory
        if (rmdir(path) != 0) {
            perror(path);  // remove error
            return false;
        }
    } else {
        // Remove file
        if (unlink(path) != 0) {
            perror(path);  // remove error
            return false;
        }
    }
    return true;
}

visible bool is_elf(const char *path) {
    debug("is elf: %s\n", path);
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return false;
    }
    // Zero-initialize and require a full ELF magic read before comparing.
    char buf[4] = { 0 };
    size_t rc = fread(buf, sizeof(char), 4, f);
    fclose(f);
    if (rc != 4) {
        return false;
    }
    return (buf[0] == '\x7f' && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F');
}
