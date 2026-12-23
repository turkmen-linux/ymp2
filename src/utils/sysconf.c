#include <config.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <utils/array.h>
#include <utils/environment.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/process.h>
#include <utils/string.h>
#include <utils/sysconf.h>

static char *sysconf_find_chroot(void) {
    char *chroot_cmd = which("chroot");
    if (chroot_cmd && !strchr(chroot_cmd, '/')) {
        const char *candidates[] = { "/usr/sbin/chroot", "/sbin/chroot", "/usr/bin/chroot", NULL };
        for (size_t c = 0; candidates[c]; c++) {
            if (access(candidates[c], X_OK) == 0) {
                free(chroot_cmd);
                chroot_cmd = strdup(candidates[c]);
                break;
            }
        }
    }
    return chroot_cmd;
}

static void sysconf_refresh_ldconfig(const char *destdir) {
    if (!destdir) {
        return;
    }
    if (strcmp(destdir, "/") == 0) {
        if (access("/sbin/ldconfig", X_OK) == 0) {
            char *args[] = { (char *) "/sbin/ldconfig", NULL };
            run_args_silent(args);
        }
        return;
    }
    char *ldconfig = build_string("%s/sbin/ldconfig", destdir);
    if (!ldconfig || access(ldconfig, X_OK) != 0) {
        free(ldconfig);
        return;
    }
    free(ldconfig);
    char *chroot_cmd = sysconf_find_chroot();
    if (chroot_cmd) {
        char *args[] = { chroot_cmd, (char *) destdir, (char *) "/sbin/ldconfig", NULL };
        run_args_silent(args);
        free(chroot_cmd);
    }
}

// Run executable hook scripts from <DESTDIR>/etc/sysconf.d either directly
// (when DESTDIR is "/") or chrooted into the target root. Hooks run in a
// forked child with a clean environment so parent state stays untouched.
visible int sysconf_run(char **args) {
    (void) args;
    if (geteuid() != 0 || get_bool("no-sysconf") ||
        get_bool("ignore-sysconf")) {
        return 0;
    }
    const char *destdir = get_value("DESTDIR");
    sysconf_refresh_ldconfig(destdir);
    char *sysconfdir = build_string("%s/etc/sysconf.d/", destdir);
    // Collect regular hook files (ignoring hidden entries) and create their
    // per-hook state directories.
    array *hooks = array_new();
    char **entries = listdir(sysconfdir);
    for (size_t i = 0; entries && entries[i]; i++) {
        if (entries[i][0] == '.') {
            free(entries[i]);
            continue;
        }
        char *host = build_string("%s%s", sysconfdir, entries[i]);
        bool is_hook = isfile(host);
        free(host);
        if (!is_hook) {
            free(entries[i]);
            continue;
        }
        array_add(hooks, entries[i]);
        char *state = build_string("%s/%s/sysconf/%s", destdir, STORAGE, entries[i]);
        create_dir(state);
        free(state);
        free(entries[i]);
    }
    free(entries);
    free(sysconfdir);
    // Copy the hook names out as an owned array, then release the wrapper.
    size_t hook_count = 0;
    char **hook_names = array_get(hooks, &hook_count);
    array_unref(hooks);

    // Flush before forking so buffered output is not duplicated in the child.
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {
        // Child: provide a predictable environment for hook scripts.
        clear_env();
        setenv("PATH", "/sbin:/bin:/usr/sbin:/usr/bin", 1);
        setenv("OPERATION", get_value("OPERATION"), 1);
        // Resolve chroot to an absolute binary when targeting another rootfs.
        bool in_chroot = strcmp(destdir, "/") != 0;
        char *chroot_cmd = in_chroot ? sysconf_find_chroot() : NULL;
        char *trigger = build_string("/etc/sysconf.d/");
        int fail_status = 0;
        for (size_t i = 0; hook_names && hook_names[i]; i++) {
            char *hook = build_string("%s%s", trigger, hook_names[i]);
            int rc;
            if (in_chroot) {
                char *fargs[] = { chroot_cmd, (char *) destdir, hook, NULL };
                debug("%s\n", hook);
                rc = run_args(fargs);
            } else {
                char *fargs[] = { hook, NULL };
                debug("%s\n", hook);
                rc = run_args(fargs);
            }
            if (rc != 0) {
                warning(_("Failed to run sysconf: %s\n"), hook_names[i]);
                if (fail_status == 0) {
                    fail_status = (rc > 0 && rc < 256) ? rc : 1;
                }
            }
            free(hook);
        }
        free(trigger);
        free(chroot_cmd);
        // Flush child output before _exit and propagate the hook failure.
        fflush(NULL);
        _exit(fail_status);
    }
    // Parent: wait for the hook runner and release the copied name list.
    int status = 0;
    if (pid > 0) {
        waitpid(pid, &status, 0);
    }
    for (size_t i = 0; hook_names && hook_names[i]; i++) {
        free(hook_names[i]);
    }
    free(hook_names);
    if (pid > 0 && WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return 1;
}

// Run sysconf hooks with OPERATION set to a package lifecycle phase
// (preinst, postinst, prerm, postrm) and restore the previous value.
visible int sysconf_run_phase(const char *phase, char **args) {
    if (!phase) {
        return 0;
    }
    const char *old_value = get_value("OPERATION");
    char *saved = strdup(old_value ? old_value : "");
    set_value("OPERATION", phase);
    int status = sysconf_run(args);
    set_value("OPERATION", saved ? saved : "");
    free(saved);
    if (status != 0) {
        char *msg = build_string(_("Failed to run sysconf phase: %s\n"), phase);
        error_add(msg);
        free(msg);
    }
    return status;
}
