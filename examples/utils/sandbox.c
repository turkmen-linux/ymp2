#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <utils/file.h>
#include <utils/sandbox.h>

// Create a sandbox with a fresh /tmp and no network, then exec a command
// supplied on the command line inside it.
int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <command> [args...]\n", argv[0]);
        return EXIT_FAILURE;
    }

    // Create and configure the sandbox.
    sandbox_handle_t *handle = sandbox_new();
    if (!handle) {
        return EXIT_FAILURE;
    }
    sandbox_configure_hostname(handle, "sandbox");
    sandbox_configure_bind(handle, "tmpfs", "/tmp");
    // Expose the host system directories so ordinary commands can run inside.
    const char *dirs[] = { "/bin", "/usr", "/lib", "/lib64", "/lib32",
                           "/libx32", "/etc", "/dev", NULL };
    for (size_t i = 0; dirs[i]; i++) {
        if (isdir(dirs[i])) {
            sandbox_configure_bind(handle, dirs[i], dirs[i]);
        }
    }
    sandbox_configure_network(handle, false);

    // Apply the sandbox and run the command inside it.
    sandbox_apply(handle);
    sandbox_unref(handle);

    // sandbox_apply() only returns on failure; replace this process with the
    // requested command if the sandbox setup succeeded.
    execvp(argv[1], &argv[1]);
    perror("execvp");
    return EXIT_FAILURE;
}
