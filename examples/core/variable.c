#include <stdio.h>
#include <stdlib.h>

#include <core/variable.h>
#include <core/ymp.h>

// Demonstrate direct VariableManager use and the set/get operations via Ymp.
int main(int argc, char **argv) {
    (void) argc, (void) argv;
    // Direct API: create, set, read, and free a variable manager.
    VariableManager *vars = variable_manager_new();
    variable_set_value(vars, "user", "pingu");
    char *user = variable_get_value(vars, "user");
    printf("%s\n", user);
    variable_manager_unref(vars);
    // Operation API: queue set then get and run both through the Ymp context.
    Ymp *ymp = ymp_init();
    char *args_set[] = { "name", "pingu", NULL };
    ymp_add(ymp, "set", (void *) args_set);
    char *args_get[] = { "name", NULL };
    ymp_add(ymp, "get", (void *) args_get);
    ymp_run(ymp);
    return 0;
}