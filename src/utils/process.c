#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <utils/error.h>
#include <utils/string.h>

visible size_t get_epoch() {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return 1000000 * tv.tv_sec + tv.tv_usec;
}
static bool locked = false;
visible void single_instance() {
    if (locked) {
        return;
    }
    int pid_file = open("/tmp/ymp.pid", O_CREAT | O_RDWR, 0666);
    // If the lock file cannot be opened, continue without single-instance
    // protection rather than crashing.
    if (pid_file < 0) {
        return;
    }
    int rc = flock(pid_file, LOCK_EX | LOCK_NB);
    if (rc) {
        // Only treat contention as "another instance"; other flock errors
        // simply skip locking.
        if (EWOULDBLOCK == errno) {
            close(pid_file);
            error_add("Another ymp instance is already running\n");
            exit(31);
        }
        close(pid_file);
        return;
    }
    locked = true;
}
visible char *which(char *cmd) {
    debug("%s\n", cmd);
    const char *fullPath = getenv("PATH");
    if (!fullPath) {
        fullPath = "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin";
    }
    char *path_copy = strdup(fullPath);
    if (!path_copy) {
        return strdup(cmd);
    }

    struct stat buffer;
    char *fullfilename = calloc(PATH_MAX, sizeof(char));
    if (!fullfilename) {
        free(path_copy);
        return strdup(cmd);
    }

    char *saveptr = NULL;
    char *token = strtok_r(path_copy, ":", &saveptr);
    /* walk through other tokens */
    while (token != NULL) {
        snprintf(fullfilename, PATH_MAX, "%s/%s", token, cmd);
        int exists = stat(fullfilename, &buffer);
        // Only accept regular files the current user is allowed to execute.
        if (exists == 0 && S_ISREG(buffer.st_mode) &&
            access(fullfilename, X_OK) == 0) {
            free(path_copy);
            return fullfilename;
        }
        token = strtok_r(NULL, ":", &saveptr);
    }
    free(fullfilename);
    free(path_copy);
    return strdup(cmd);
}

extern char **environ;
static int run_args_internal(char *args[], bool silent) {
    // Reject an empty command vector before forking.
    if (!args || !args[0]) {
        return 1;
    }
    pid_t pid = fork();
    int status = 0;
    char *tmp = join(" ", args);
    debug("%s\n", tmp);
    free(tmp);
    if (pid == 0) {
        if (silent) {
            int devnull = open("/dev/null", O_WRONLY);
            if (devnull >= 0) {
                dup2(devnull, STDOUT_FILENO);
                dup2(devnull, STDERR_FILENO);
                if (devnull > STDERR_FILENO) {
                    close(devnull);
                }
            }
        }
        execvp(args[0], args);
        perror("exec failed");
        _exit(EXIT_FAILURE);
    } else if (pid > 0) {
        if (waitpid(pid, &status, 0) < 0) {
            error_add("Failed to wait for child process\n");
            return 1;
        }
    } else {
        error_add("Failed to create child process\n");
        return 1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return 1;
}

visible int run_args(char *args[]) {
    return run_args_internal(args, false);
}

visible int run_args_silent(char *args[]) {
    return run_args_internal(args, true);
}
