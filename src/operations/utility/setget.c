#include <stdio.h>
#include <stdlib.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/color.h>
#include <utils/string.h>

static int set_fn(char **args) {
    set_value(args[0], args[1]);
    return 0;
}
static int get_fn(char **args) {
    if (get_bool("quiet")) {
        return 0;
    }
    if (!args || !args[0]) {
        char **names = variable_get_names(global->variables);
        if (names) {
            for (size_t i = 0; names[i]; i++) {
                const char *value = get_value(names[i]);
                color_print(NORMAL, COLOR_BLUE, "%s", names[i]);
                print(" = %s\n", value);
                free(names[i]);
            }
            free(names);
        }
    } else {
        for (size_t i = 0; args[i]; i++) {
            const char *value = get_value(args[i]);
            color_print(NORMAL, COLOR_BLUE, "%s", args[i]);
            print(" = %s\n", value);
        }
    }
    return 0;
}

static int eq_fn(char **args) {
    if (iseq(args[0], args[1])) {
        return 0;
    } else {
        return 1;
    }
}

static int dummy_fn(char **args) {
    (void) args;
    return 0;
}
void setget_init(OperationManager *manager) {
    Operation set;
    set.name = "set";
    set.alias = NULL;
    set.help = help_new();
    help_add_string(set.help, _("KEY VALUE : set variable KEY to VALUE"));
    set.description = _("Set ymp variable");
    set.min_args = 2;
    set.call = (callback) set_fn;
    operation_register(manager, set);

    Operation get;
    get.name = "get";
    get.alias = NULL;
    get.description = _("Get ymp variable");
    get.min_args = 0;
    get.help = help_new();
    help_add_string(get.help, _("[KEY]... : print variables (all variables if no KEY given)"));
    get.call = (callback) get_fn;
    operation_register(manager, get);

    Operation eq;
    eq.name = "eq";
    eq.description = _("Compare strings");
    eq.alias = NULL;
    eq.min_args = 2;
    eq.help = help_new();
    help_add_string(eq.help, _("STR1 STR2 : compare two strings"));
    eq.call = (callback) eq_fn;
    operation_register(manager, eq);

    Operation dummy;
    dummy.name = ":";
    dummy.description = _("Do nothing");
    dummy.alias = NULL;
    dummy.min_args = 0;
    dummy.help = help_new();
    help_add_string(dummy.help, _("Takes no arguments. Do nothing, always succeeds"));
    dummy.call = (callback) dummy_fn;
    operation_register(manager, dummy);
}
