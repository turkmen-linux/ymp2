#include <stdio.h>
#include <stdlib.h>

#include <core/logger.h>
#include <core/operations.h>
#include <core/ymp.h>
#include <utils/color.h>
#include <utils/string.h>

extern Ymp *global;

// Print aliases, usage, description, and option lines for one operation.
static void help_print(Operation op) {
    if (op.alias != NULL) {
        color_print(BOLD, COLOR_CYAN, "%s:", "Aliases");
        color_print(NORMAL, COLOR_DEFAULT, "%s\n", op.alias);
    }
    color_print(BOLD, COLOR_CYAN, "%s: ", "Usage");
    color_print(NORMAL, COLOR_GREEN, "ymp %s [OPTION]... [ARGS]...\n", op.name);
    color_print(NORMAL, COLOR_DEFAULT, "%s\n", op.description);
    if (op.help == NULL) {
        return;
    }
    color_print(BOLD, COLOR_CYAN, "%s:\n", "Options");
    for (size_t i = 0; i < op.help->cur; i++) {
        color_print(NORMAL, COLOR_DEFAULT, "  %s\n", op.help->parameters[i]);
    }
}

// Look up a single operation; unknown names produce no output.
static int help_op(char *name) {
    OperationManager *manager = global->manager;
    Operation op = get_operation_by_name(manager, name);
    if (op.call != NULL) {
        help_print(op);
    }
    return 0;
}

// Show help for requested operations, or a compact list of all operations
// when none are requested.
static int help_main(char **args) {
    if (get_bool("quiet")) {
        return 0;
    }
    int cnt = 0;
    for (size_t i = 0; args && args[i]; i++) {
        help_op(args[i]);
        cnt++;
    }
    if (cnt) {
        return 0;
    }
    OperationManager *manager = global->manager;
    for (size_t i = 0; i < manager->length; i++) {
        Operation op = manager->operations[i];
        color_print(BOLD, COLOR_CYAN, "%s", op.name);
        color_print(NORMAL, COLOR_DEFAULT, "  :  %s\n", op.description);
    }
    return 0;
}

// Register the "help" operation.
void help_init(OperationManager *manager) {
    Operation op;
    op.name = "help";
    op.description = _("Print help message");
    op.alias = "h";
    op.min_args = 0;
    op.help = help_new();
    help_add_string(op.help, _("OPERATION... : show help for given operations"));
    op.call = (callback) help_main;
    operation_register(manager, op);
}
