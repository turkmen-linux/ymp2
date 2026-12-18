#include <stdio.h>
#include <stdlib.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/process.h>
#include <utils/string.h>

static int exec_fn(char **args) {
    char *orig = args[0];
    char *cmd = which(args[0]);
    args[0] = cmd;
    int ret = get_bool("silent") ? run_args_silent(args) : run_args(args);
    args[0] = orig;
    char *exit_str = int_to_string(ret);
    set_value("EXIT_CODE", exit_str);
    free(exit_str);
    free(cmd);
    return ret;
}

void exec_init(OperationManager *manager) {
    Operation op;
    op.name = "exec";
    op.alias = "exec:run";
    op.help = help_new();
    help_add_parameter(op.help, "--silent", _("run without output"));
    help_add_string(op.help, _("COMMAND [ARGS]... : command to execute"));
    op.description = _("Execute command");
    op.min_args = 1;
    op.call = (callback) exec_fn;
    operation_register(manager, op);
}
