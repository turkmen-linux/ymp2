#include <stdio.h>
#include <stdlib.h>

#include <core/logger.h>
#include <core/operations.h>
#include <core/ymp.h>

// Minimal example operation callback.
static int hello_fn(void **args) {
    (void) args;
    print(_("Hello World\n"));
    return 0;
}

// Register the demo operation only when the "hello" environment variable is
// set, keeping it out of normal command listings.
visible void plugin_init(Ymp *ymp) {
    // too simple plugin
    if (getenv("hello")) {
        Operation op;
        op.name = "hello";
        op.description = _("Simple hello world plugin");
        op.alias = NULL;
        op.help = help_new();
        help_add_string(op.help, _("Takes no arguments."));
        op.min_args = 0;
        op.call = (callback) hello_fn;
        operation_register(ymp->manager, op);
    }
}
