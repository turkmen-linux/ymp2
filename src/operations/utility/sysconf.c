#include <string.h>

#include <core/logger.h>
#include <core/operations.h>
#include <core/ymp.h>
#include <utils/sysconf.h>

static int sysconf_main(char **args) {
    return sysconf_run(args);
}

// Register the "sysconf" operation.
void sysconf_init(OperationManager *manager) {
    Operation op;
    memset(&op, 0, sizeof(op));
    op.name = "sysconf";
    op.alias = "sc";
    op.description = _("Trigger sysconf operations");
    op.min_args = 0;
    op.help = help_new();
    help_add_parameter(op.help, "--ignore-sysconf", _("disable sysconf triggers"));
    help_add_string(op.help, _("Takes no arguments. Runs sysconf scripts from /etc/sysconf.d/"));
    op.call = (callback) sysconf_main;
    operation_register(manager, op);
}
