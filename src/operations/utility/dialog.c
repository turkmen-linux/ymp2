#include <libintl.h>
#include <stdio.h>
#include <string.h>

#include <core/ymp.h>
#include <utils/gui.h>

// Show a TUI dialog. --yes-no maps the user's answer to the exit status;
// --message displays an info box and always succeeds.
static int dialog_main(char **args) {
    if (get_bool("yes-no")) {
        if (gui_yes_no(args[0], args[1], false)) {
            return 0;
        }
        return 1;
    } else if (get_bool("message")) {
        gui_msg(args[0], args[1], MSG_INFO);
    }
    return 0;
}

// Register the "dialog" (ask) operation.
void dialog_init(OperationManager *manager) {
    Operation op;
    op.name = "dialog";
    op.alias = "ask";
    op.description = _("Dialog");
    op.min_args = 2;
    op.help = help_new();
    help_add_parameter(op.help, "--yes-no", _("show a yes/no dialog"));
    help_add_parameter(op.help, "--message", _("show an info message dialog"));
    help_add_string(op.help, _("TITLE TEXT : dialog title and message"));
    op.call = (callback) dialog_main;
    operation_register(manager, op);
}
