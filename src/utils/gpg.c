#include <config.h>
#include <libgen.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/variable.h>
#include <sys/stat.h>
#include <utils/file.h>
#include <utils/gpg.h>
#include <utils/process.h>
#include <utils/string.h>

static char *gpg_repicent;

visible void set_gpg_repicent(char *repicent) {
    gpg_repicent = repicent;
}

visible bool gpg_sign_file(const char *path) {
    // Require an existing file and a configured recipient before signing.
    if (!path || !gpg_repicent || gpg_repicent[0] == '\0' || !isfile(path)) {
        return false;
    }
    char *sig = build_string("%s.gpg", path);
    if (!sig) {
        return false;
    }
    char *gpg = which("gpg");
    char *args[] = { gpg, "--batch", "--yes", "--detach-sign", "--output", sig,
                     "-r", gpg_repicent, (char *) path, NULL };
    bool status = (0 == run_args(args));
    free(gpg);
    free(sig);
    return status;
}

visible bool gpg_export_file(const char *path) {
    // Require a destination path and a configured key identity.
    if (!path || !gpg_repicent || gpg_repicent[0] == '\0') {
        return false;
    }
    char *gpg = which("gpg");
    if (!gpg) {
        return false;
    }
    // The output path follows -o; the recipient/key identity is the export
    // argument (the previous argument order caused gpg to treat them wrongly).
    char *args[] = { gpg, "--batch", "--yes", "--armor", "--export", "-o",
                     (char *) path, gpg_repicent, NULL };
    bool status = (0 == run_args(args));
    free(gpg);
    return status;
}

visible bool gpg_add_key(const char *path, const char *name) {
    // The key name becomes a file name under the trusted keyring directory.
    if (!path || !name || name[0] == '\0' || strchr(name, '/') != NULL ||
        strcmp(name, ".") == 0 || strcmp(name, "..") == 0 ||
        !isfile(path) || !endswith(path, ".asc")) {
        return false;
    }
    char *destdir = get_value("DESTDIR");
    char *gpgdir = build_string("%s/%s/gpg", destdir, STORAGE);
    create_dir(gpgdir);
    chmod(gpgdir, 0700);
    char *path_copy = strdup(path);
    if (!path_copy) {
        free(gpgdir);
        return false;
    }
    char *base = basename(path_copy);
    char *target = build_string("%s/%s", gpgdir, base);
    if (!target) {
        free(path_copy);
        free(gpgdir);
        return false;
    }
    bool status = copy_file(path, target);
    if (status) {
        char *args[] = { "gpg", "--dearmor", target, NULL };
        status = (0 == run_args(args));
    }
    char *dearmored = build_string("%s.gpg", target);
    char *final_key = build_string("%s/%s.gpg", gpgdir, name);
    if (status && isfile(dearmored)) {
        status = move_file(dearmored, final_key);
    } else {
        status = false;
    }
    unlink(target);
    free(final_key);
    free(dearmored);
    free(target);
    free(path_copy);
    free(gpgdir);
    return status;
}

visible bool verify_file(const char *path, const char *keyring) {
    if (get_bool("ignore-gpg")) {
        return true;
    }
    // Both the signed file and keyring path are required for verification.
    if (!path || !keyring || !isfile(path)) {
        return false;
    }
    char gpgdir[PATH_MAX];
    snprintf(gpgdir, sizeof(gpgdir), "%s/%s/gpg", get_value("DESTDIR"), STORAGE);

    char sig[PATH_MAX];
    snprintf(sig, sizeof(sig), "%s.gpg", path);

    char *gpg = which("gpg");
    char *args[] = { gpg, "--homedir", gpgdir, "--trust-model", "always", "--no-default-keyring", "--keyring", (char *) keyring, "--quiet", "--verify", sig, (char *) path, NULL };
    bool status = (0 == run_args(args));
    free(gpg);
    return status;
}
