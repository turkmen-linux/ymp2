#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/operations.h>
#include <core/ymp.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <utils/environment.h>
#include <utils/sandbox.h>
#include <utils/string.h>

static VariableManager *vars;

// Build a sandbox from CLI variables, fork, enter the sandbox in the child,
// and execute the requested command. Returns the child's wait status.
static int sandbox_fn(char **args) {
    if (!args[0]) {
        print(_("No command to run in the sandbox.\n"));
        return 1;
    }
    sandbox_handle_t *handle = sandbox_new();
    if (!handle) {
        return 1;
    }

    char *hostname = variable_get_value(vars, "hostname");
    if (hostname && strlen(hostname)) {
        sandbox_configure_hostname(handle, hostname);
    }
    // --bind takes space-separated "src:target" mount specifications.
    char *bind = variable_get_value(vars, "bind");
    if (bind && strlen(bind)) {
        char **mounts = split(bind, " ");
        if (mounts) {
            for (size_t i = 0; mounts[i]; i++) {
                char **parts = split(mounts[i], ":");
                if (parts && parts[0] && parts[1]) {
                    sandbox_configure_bind(handle, parts[0], parts[1]);
                }
                if (parts) {
                    for (size_t j = 0; parts[j]; j++) {
                        free(parts[j]);
                    }
                    free(parts);
                }
                free(mounts[i]);
            }
            free(mounts);
        }
    }
    // Optional ymp1-compatible sandbox configuration: custom rootfs, shared
    // binds, tmpfs mounts, uid/gid mapping and environment sharing.
    char *rootfs = variable_get_value(vars, "rootfs");
    if (rootfs && rootfs[0] != '\0') {
        sandbox_configure_rootfs(handle, rootfs);
    }
    char *shared = variable_get_value(vars, "shared");
    if (shared && shared[0] != '\0') {
        char **parts = split(shared, " ");
        for (size_t i = 0; parts && parts[i]; i++) {
            if (parts[i][0] != '\0') {
                sandbox_configure_bind(handle, parts[i], parts[i]);
            }
            free(parts[i]);
        }
        free(parts);
    }
    char *tmpfs = variable_get_value(vars, "tmpfs");
    if (tmpfs && tmpfs[0] != '\0') {
        char *target = tmpfs[0] == '/' ? strdup(tmpfs) : build_string("/%s", tmpfs);
        sandbox_configure_bind(handle, "tmpfs", target);
        free(target);
    }
    char *uid = variable_get_value(vars, "uid");
    char *gid = variable_get_value(vars, "gid");
    if ((uid && uid[0] != '\0') || (gid && gid[0] != '\0')) {
        uid_t u = (uid && uid[0] != '\0') ? (uid_t) atoi(uid) : getuid();
        gid_t g = (gid && gid[0] != '\0') ? (gid_t) atoi(gid) : getgid();
        sandbox_configure_user(handle, u, g);
    }
    char *network = variable_get_value(vars, "network");
    if (network && strcmp(network, "true") == 0) {
        sandbox_configure_network(handle, true);
    }
    const char *no_net = variable_get_value(vars, "no-net");
    if (no_net && strcmp(no_net, "true") == 0) {
        sandbox_configure_network(handle, false);
    }
    const char *envs_var = variable_get_value(vars, "envs");
    bool share_env = envs_var && strcmp(envs_var, "true") == 0;

    pid_t pid = fork();
    int status = 0;
    if (pid == 0) {
        // Child: enter namespaces/chroot, then replace the process with the
        // requested command. Keep the host environment only with --envs.
        if (!share_env) {
            clear_env();
            setenv("PATH", "/sbin:/bin:/usr/sbin:/usr/bin", 1);
        }
        sandbox_apply(handle);

        execvp(args[0], args);
        perror("execvp");
        // Use _exit so the failed child does not flush inherited stdio buffers.
        _exit(1);
    } else {
        // Parent: wait for the sandboxed command to finish.
        waitpid(pid, &status, 0);
    }
    sandbox_unref(handle);
    return status;
}

// Register the "sandbox" operation and its CLI options.
visible void plugin_init(Ymp *ymp) {
    vars = ymp->variables;
    Operation op;
    op.name = "sandbox";
    op.description = _("Run a command inside an isolated sandbox");
    op.alias = NULL;
    op.help = help_new();
    help_add_parameter(op.help, "--hostname", _("Set the sandbox hostname."));
    help_add_parameter(op.help, "--bind", _("Bind mounts (space separated src:target) into the sandbox."));
    help_add_parameter(op.help, "--network", _("Share the host network."));
    help_add_parameter(op.help, "--no-net", _("Block network access."));
    help_add_parameter(op.help, "--shared", _("Shared directory to bind into the sandbox."));
    help_add_parameter(op.help, "--tmpfs", _("Directory to mount as tmpfs inside the sandbox."));
    help_add_parameter(op.help, "--rootfs", _("Temporary root filesystem path."));
    help_add_parameter(op.help, "--envs", _("Share environment variables."));
    op.min_args = 1;
    op.call = (callback) sandbox_fn;
    operation_register(ymp->manager, op);
}
