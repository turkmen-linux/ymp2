#define _GNU_SOURCE
#include <errno.h>
#include <libintl.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <sys/mount.h>
#include <utils/file.h>
#include <utils/sandbox.h>
#include <utils/string.h>

// Writes "0 id 1" into an id map file.
static void write_id_map(const char *path, unsigned long id) {
    FILE *fp = fopen(path, "w");
    if (fp) {
        fprintf(fp, "0 %lu 1", id);
        fclose(fp);
    }
}

visible sandbox_handle_t *sandbox_new() {
    sandbox_handle_t *sandbox = calloc(1, sizeof(sandbox_handle_t));
    if (!sandbox) {
        return NULL;
    }
    sandbox->flags = CLONE_NEWNS | CLONE_NEWUTS | CLONE_NEWUSER | CLONE_NEWNET;
    sandbox->hostname = strdup("sandbox");
    sandbox->rootfs = strdup("/tmp/ymp-root");
    sandbox->uid = getuid();
    sandbox->gid = getgid();
    sandbox->binds = array_new();
    sandbox->ro_binds = array_new();
    // Release partial state if any initial allocation failed.
    if (!sandbox->hostname || !sandbox->rootfs || !sandbox->binds || !sandbox->ro_binds) {
        sandbox_unref(sandbox);
        return NULL;
    }
    return sandbox;
}

// Mount targets must be absolute paths that stay inside the sandbox root
// (no ".." components).
static bool sandbox_target_is_safe(const char *target) {
    if (!target || target[0] != '/') {
        return false;
    }
    const char *p = target;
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

// Apply one list of registered mounts under rootfs. Read-only entries are
// bind mounted first and then remounted with MS_RDONLY.
static void sandbox_apply_binds(const char *rootfs, array *binds, bool readonly) {
    if (!binds) {
        return;
    }
    size_t len = 0;
    char **list = array_get(binds, &len);
    for (size_t i = 0; i < len; i++) {
        char **parts = split(list[i], " ");
        if (!parts || !parts[0] || !parts[1] ||
            !sandbox_target_is_safe(parts[1])) {
            if (parts) {
                warning(_("Skipping invalid sandbox mount: %s\n"), list[i]);
                for (size_t j = 0; parts[j]; j++) {
                    free(parts[j]);
                }
                free(parts);
            }
            free(list[i]);
            continue;
        }
        char *target = build_string("%s%s", rootfs, parts[1]);
        if (!target) {
            for (size_t j = 0; parts[j]; j++) {
                free(parts[j]);
            }
            free(parts);
            free(list[i]);
            continue;
        }
        int ret;
        create_dir(target);
        if (strcmp(parts[0], "tmpfs") == 0) {
            ret = mount("tmpfs", target, "tmpfs", 0, NULL);
        } else {
            debug("%s => %s\n", parts[0], target);
            ret = mount(parts[0], target, NULL, MS_BIND | MS_REC, NULL);
            // A bind mount inherits the source permissions; remount to enforce
            // read-only access inside the sandbox.
            if (ret == 0 && readonly) {
                ret = mount(NULL, target, NULL, MS_BIND | MS_REMOUNT | MS_RDONLY, NULL);
            }
        }
        if (ret < 0) {
            perror("mount");
            warning(_("Failed to mount: %s\n"), target);
        }
        free(target);
        for (size_t j = 0; parts[j]; j++) {
            free(parts[j]);
        }
        free(parts);
        free(list[i]);
    }
    free(list);
}

visible void sandbox_configure_hostname(sandbox_handle_t *sandbox, const char *hostname) {
    free(sandbox->hostname);
    sandbox->hostname = strdup(hostname);
}

// Configure the temporary rootfs path; each sandbox mount is prefixed with it.
visible void sandbox_configure_rootfs(sandbox_handle_t *sandbox, const char *rootfs) {
    if (!sandbox) {
        return;
    }
    free(sandbox->rootfs);
    sandbox->rootfs = strdup(rootfs ? rootfs : "/tmp/ymp-root");
}

visible void sandbox_configure_flags(sandbox_handle_t *sandbox, int flags) {
    sandbox->flags = flags;
}

visible void sandbox_configure_user(sandbox_handle_t *sandbox, uid_t uid, gid_t gid) {
    sandbox->uid = uid;
    sandbox->gid = gid;
}

visible void sandbox_apply(sandbox_handle_t *sandbox) {
    if (!sandbox) {
        return;
    }
    // Create the namespaces. Network access shares the host network.
    int flags = sandbox->network ? sandbox->flags & ~CLONE_NEWNET : sandbox->flags;
    int rc = 0;
    // sandbox_apply() runs in a forked child, so exit with _exit() on failures
    // to avoid flushing the parent's stdio buffers.
    if (unshare(flags) < 0) {
        perror("unshare");
        _exit(1);
    }
    // Map the current user to root inside the sandbox before performing
    // privileged operations in the new namespaces.
    FILE *setgroups = fopen("/proc/self/setgroups", "w");
    if (setgroups) {
        fprintf(setgroups, "deny");
        fclose(setgroups);
    }
    write_id_map("/proc/self/uid_map", sandbox->uid);
    write_id_map("/proc/self/gid_map", sandbox->gid);
    // Isolate the mount namespace so mounts do not leak to the host.
    if (mount(NULL, "/", NULL, MS_PRIVATE | MS_REC, NULL) < 0) {
        perror("mount");
        _exit(1);
    }
    // Isolate the hostname. Some container runtimes block sethostname with
    // seccomp even inside a new UTS namespace, so failure is non-fatal.
    if (sethostname(sandbox->hostname, strlen(sandbox->hostname)) < 0) {
        debug("hostname: %s\n", strerror(errno));
    }

    // New rootfs.
    const char *rootfs = sandbox->rootfs ? sandbox->rootfs : "/tmp/ymp-root";
    create_dir(rootfs);
    // Resolve the rootfs path so mounts and chroot use the same canonical
    // directory even when the configured path contains symlinks.
    char *root_real = realpath(rootfs, NULL);
    const char *root_use = root_real ? root_real : rootfs;
    if (mount("tmpfs", root_use, "tmpfs", 0, NULL) < 0) {
        perror("mount");
        _exit(1);
    }
    if (chdir(root_use) != 0) {
        _exit(1);
    }

    // Apply read-only mounts first, then writable binds so a writable bind can
    // intentionally override a read-only system mount.
    sandbox_apply_binds(root_use, sandbox->ro_binds, true);
    sandbox_apply_binds(root_use, sandbox->binds, false);

    // Chroot into the rootfs.
    rc = chroot(root_use);
    if (rc) {
        _exit(rc);
    }
    free(root_real);
    rc = chdir("/");
    if (rc) {
        _exit(rc);
    }
}

visible void sandbox_configure_bind(sandbox_handle_t *sandbox, const char *src, const char *target) {
    debug("sandbox bind: %s -> %s\n", src, target);
    char *tmp = build_string("%s %s", src, target);
    array_add(sandbox->binds, tmp);
    free(tmp);
}

visible void sandbox_configure_bind_ro(sandbox_handle_t *sandbox, const char *src, const char *target) {
    debug("sandbox read-only bind: %s -> %s\n", src, target);
    // Store the mount in the read-only list; it is applied by sandbox_apply().
    char *tmp = build_string("%s %s", src, target);
    array_add(sandbox->ro_binds, tmp);
    free(tmp);
}

visible void sandbox_configure_network(sandbox_handle_t *sandbox, bool enabled) {
    debug("sandbox net: %d\n", enabled);
    sandbox->network = enabled;
}

visible void sandbox_unref(sandbox_handle_t *sandbox) {
    debug("sandbox unref\n");
    // Allow partial handles from sandbox_new() failure paths to be released.
    if (!sandbox) {
        return;
    }
    free(sandbox->hostname);
    free(sandbox->rootfs);
    array_unref(sandbox->binds);
    array_unref(sandbox->ro_binds);
    free(sandbox);
}

visible void sandbox() {
    if (get_bool("no-sandbox")) {
        return;
    }
    sandbox_handle_t *handle = sandbox_new();
    if (handle) {
        sandbox_apply(handle);
        sandbox_unref(handle);
    }
}
