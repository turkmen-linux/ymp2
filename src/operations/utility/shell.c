#include <stdio.h>
#include <stdlib.h>

#include <core/interpreter.h>
#include <core/logger.h>
#include <core/ymp.h>
#include <utils/error.h>
#include <utils/process.h>
#include <utils/string.h>

// Execute script files in order, stopping at the first failure. With no file
// argument, start the interactive interpreter instead.
static int shell_fn(char **args) {
    if (!args || !args[0]) {
        return run_interactive_shell();
    }
    int status = 0;
    for (size_t i = 0; args[i]; i++) {
        char *data = readfile(args[i]);
        if (!data) {
            char *msg = build_string("Failed to read script: %s\n", args[i]);
            error_add(msg);
            free(msg);
            return 1;
        }
        status = run_script(data);
        free(data);
        if (status) {
            return status;
        }
    }
    return status;
}

// Register the "shell" (sh) operation.
void shell_init(OperationManager *manager) {
    Operation op;
    op.name = "shell";
    op.alias = "sh";
    op.help = help_new();
    help_add_string(op.help, _("FILE... : ympsh script files to execute"));
    op.description = _("Execute ympsh file");
    op.min_args = 0;
    op.call = (callback) shell_fn;
    operation_register(manager, op);
}
