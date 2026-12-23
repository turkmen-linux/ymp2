#include <config.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <sys/stat.h>
#include <utils/error.h>
#include <utils/fetcher.h>
#include <utils/file.h>
#include <utils/gpg.h>
#include <utils/process.h>
#include <utils/string.h>

// Resolve a path relative to a mirror URI, supporting the "$uri" placeholder
// form and avoiding a duplicate slash when joining base and suffix.
static char *bootstrap_uri_for(const char *base, const char *rel) {
    if (!base) {
        return strdup(rel ? rel : "");
    }
    if (strstr(base, "$uri")) {
        return str_replace(base, "$uri", rel ? rel : "");
    }
    const char *suffix = rel ? rel : "";
    while (*suffix == '/') {
        suffix++;
    }
    size_t base_len = strlen(base);
    size_t suffix_len = strlen(suffix);
    char *ret = calloc(base_len + suffix_len + 2, 1);
    if (!ret) {
        return NULL;
    }
    memcpy(ret, base, base_len);
    if (base_len > 0 && base[base_len - 1] != '/') {
        ret[base_len++] = '/';
    }
    memcpy(ret + base_len, suffix, suffix_len);
    return ret;
}

// Locate chroot even when PATH does not include the sbin directories.
static char *find_chroot_binary(void) {
    char *chroot = which("chroot");
    if (!chroot) {
        chroot = strdup("chroot");
    }
    if (chroot && !strchr(chroot, '/')) {
        const char *candidates[] = { "/usr/sbin/chroot", "/sbin/chroot", "/usr/bin/chroot", NULL };
        for (size_t c = 0; candidates[c]; c++) {
            if (access(candidates[c], X_OK) == 0) {
                free(chroot);
                chroot = strdup(candidates[c]);
                break;
            }
        }
    }
    return chroot;
}

// Create a minimal target rootfs, populate its package store, install base
// packages, and optionally install user-requested packages and run sysconf.
static int bootstrap_main(char **args) {
    if (geteuid() != 0) {
        error_add(_("You must be root!\n"));
    }
    char *mirror = get_value("mirror");
    char *destdir = get_value("DESTDIR");
    if (!mirror || strlen(mirror) == 0) {
        error_add(_("Mirror is not defined. Please use --mirror .\n"));
    }
    if (!destdir || strlen(destdir) == 0) {
        error_add(_("Destdir is not defined. Please use --destdir .\n"));
    } else if (strcmp(destdir, "/") == 0) {
        error_add(_("Destdir cannot be '/'.\n"));
    }
    if (destdir && strlen(destdir) > 0) {
        char *os_release = build_string("%s/etc/os-release", destdir);
        if (isfile(os_release)) {
            char *message = build_string(_("Target rootfs already exists: %s\n"), destdir);
            error_add(message);
            free(message);
        }
        free(os_release);
    }
    // Abort with the collected validation errors before modifying the target.
    error(2);

    char *repo = strdup(mirror);
    char *rootfs = strdup(destdir);
    char *storage = NULL;
    int status = 0;
    bool original_no_sysconf = get_bool("no-sysconf");
    bool changed_no_sysconf = false;
    info(_("Creating bootstrap.\n"));

    // Create standard virtual filesystem mount points and package storage.
    const char *basedir[] = { "dev", "sys", "proc", "run", NULL };
    for (size_t i = 0; basedir[i]; i++) {
        char *dir = build_string("%s/%s", rootfs, basedir[i]);
        create_dir(dir);
        free(dir);
    }

    char *tmpdir = build_string("%s/tmp", rootfs);
    create_dir(tmpdir);
    chmod(tmpdir, 0777);
    free(tmpdir);

    storage = build_string("%s/%s", rootfs, STORAGE);
    create_dir(storage);
    const char *storage_dirs[] = {
        "index", "packages", "metadata", "files", "links", "gpg",
        "sources.list.d", "quarantine", NULL
    };
    for (size_t i = 0; storage_dirs[i]; i++) {
        char *dir = build_string("%s/%s", storage, storage_dirs[i]);
        create_dir(dir);
        free(dir);
    }
    char *gpgdir = build_string("%s/gpg", storage);
    chmod(gpgdir, 0700);
    free(gpgdir);

    // Suppress sysconf during intermediate installs; it is run at the end if
    // it was not explicitly disabled by the user.
    set_bool("no-sysconf", true);
    changed_no_sysconf = true;

    char *resolv = build_string("%s/etc/resolv.conf", rootfs);
    if (!copy_file("/etc/resolv.conf", resolv)) {
        char *msg = build_string(_("Failed to copy /etc/resolv.conf to: %s\n"), resolv);
        error_add(msg);
        free(msg);
    }
    free(resolv);

    // Seed the target's repository configuration and restricted path list.
    char *sources_file = build_string("%s/sources.list.d/main", storage);
    char *repo_line = build_string("%s\n", repo);
    writefile(sources_file, repo_line);
    if (!isfile(sources_file)) {
        char *msg = build_string(_("Failed to write repository source file: %s\n"), sources_file);
        error_add(msg);
        free(msg);
    }
    free(repo_line);
    free(sources_file);

    char *root_sources = build_string("%s/sources.list", storage);
    writefile(root_sources, "");
    if (!isfile(root_sources)) {
        char *msg = build_string(_("Failed to write repository source list: %s\n"), root_sources);
        error_add(msg);
        free(msg);
    }
    free(root_sources);

    char *restricted_file = build_string("%s/restricted.list", storage);
    writefile(restricted_file, "/data/user\n");
    if (!isfile(restricted_file)) {
        char *msg = build_string(_("Failed to write restricted list: %s\n"), restricted_file);
        error_add(msg);
        free(msg);
    }
    free(restricted_file);

    // Fetch and import the repository signing key when mirror provides one.
    char *key_url = bootstrap_uri_for(repo, "ymp-index.yaml.asc");
    char *key_file = build_string("%s/tmp/main.asc", rootfs);
    if (fetch(key_url, key_file)) {
        if (!gpg_add_key(key_file, "main")) {
            error_add(_("Failed to add repository GPG key: main\n"));
        }
    } else {
        char *msg = build_string(_("Failed to fetch repository GPG key: %s\n"), key_url ? key_url : "");
        error_add(msg);
        free(msg);
    }
    unlink(key_file);
    free(key_file);
    free(key_url);

    // Force a repository refresh for bootstrap, then restore the prior flag.
    bool previous_update = get_bool("update");
    set_bool("update", true);
    char *repo_args[] = { NULL };
    status = operation_main(global->manager, "repo", repo_args);
    set_bool("update", previous_update);
    if (status != 0) {
        error_add(_("Repository update failed.\n"));
        goto bootstrap_free;
    }

    // Install a minimal base system and verify each package was materialized.
    char *base_packages[] = { "busybox", "base-files", "glibc", NULL };
    status = operation_main(global->manager, "install", base_packages);
    if (status == 0) {
        for (size_t i = 0; base_packages[i]; i++) {
            char *metadata = build_string("%s/metadata/%s.yaml", storage, base_packages[i]);
            if (!isfile(metadata)) {
                char *msg = build_string(_("Package is not satisfied from repository: %s\n"), base_packages[i]);
                warning("%s", msg);
                error_add(msg);
                free(msg);
                status = 1;
            }
            free(metadata);
            if (status != 0) {
                break;
            }
        }
    }
    if (status != 0) {
        goto bootstrap_free;
    }

    // Refresh the dynamic linker cache inside the new rootfs if available.
    char *ldconfig = build_string("%s/sbin/ldconfig", rootfs);
    if (access(ldconfig, X_OK) == 0) {
        char *chroot = find_chroot_binary();
        char *cmd[] = { chroot, rootfs, "/sbin/ldconfig", NULL };
        if (run_args(cmd) != 0) {
            warning(_("Failed to run ldconfig in target rootfs.\n"));
        }
        free(chroot);
    }
    free(ldconfig);

    if (args && args[0]) {
        status = operation_main(global->manager, "install", args);
        if (status != 0) {
            goto bootstrap_free;
        }
    }

    // Restore the user's sysconf setting and run it once at the end.
    set_bool("no-sysconf", original_no_sysconf);
    changed_no_sysconf = false;
    if (!original_no_sysconf) {
        status = operation_main(global->manager, "sysconf", args);
        if (status != 0) {
            error_add(_("Sysconf operation failed.\n"));
        }
    }

bootstrap_free:
    // Always restore flags and free temporary paths on both success and error.
    if (changed_no_sysconf) {
        set_bool("no-sysconf", original_no_sysconf);
    }
    free(repo);
    free(rootfs);
    free(storage);
    return status;
}

// Register the "bootstrap" operation and its CLI options.
void bootstrap_init(OperationManager *manager) {
    Operation op;
    memset(&op, 0, sizeof(op));
    op.name = "bootstrap";
    op.alias = "bst";
    op.description = _("Create new rootfs filesystem.");
    op.min_args = 0;
    op.help = help_new();
    help_add_parameter(op.help, "--mirror", _("bootstrap mirror uri"));
    help_add_parameter(op.help, "--no-emerge", _("use binary packages"));
    help_add_parameter(op.help, "--no-sysconf", _("disable sysconf triggers"));
    help_add_parameter(op.help, "--ignore-sysconf", _("disable sysconf triggers"));
    op.call = (callback) bootstrap_main;
    operation_register(manager, op);
}
