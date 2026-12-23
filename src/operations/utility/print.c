#include <libintl.h>
#include <stdio.h>

#include <core/ymp.h>
#include <utils/color.h>
// Print arguments separated by single spaces, followed by a newline.
// --quiet suppresses all output while still succeeding.
static int print(void **args) {
    if (get_bool("quiet")) {
        return 0;
    }
    size_t i = 0;
    for (i = 0; args && args[i]; i++) {
        printf("%s", i > 0 ? " " : "");
        printf("%s", (char *) args[i]);
    }
    if (i > 0) {
        printf("\n");
    }
    return 0;
}

// Register the "print" (echo) operation.
void print_init(OperationManager *manager) {
    Operation op;
    op.name = "print";
    op.alias = "echo";
    op.description = _("Print message");
    op.min_args = 0;
    op.help = help_new();
    help_add_string(op.help, _("MESSAGE... : messages to print"));
    op.call = (callback) print;
    operation_register(manager, op);
}
