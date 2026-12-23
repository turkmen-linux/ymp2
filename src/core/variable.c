#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>

typedef struct {
    char *name;
    char *value;
    bool read_only;
} YmpVariable;

visible VariableManager *variable_manager_new() {
    VariableManager *variables = (VariableManager *) calloc(1, sizeof(VariableManager));
    if (!variables) {
        return NULL;  // Handle memory allocation failure
    }
    variables->capacity = 32;  // Initialize with a reasonable capacity
    variables->length = 0;
    variables->priv_data = calloc(variables->capacity, sizeof(YmpVariable));
    if (!variables->priv_data) {
        free(variables);
        return NULL;  // Handle memory allocation failure
    }
    return variables;
}

visible void variable_manager_unref(VariableManager *variables) {
    // Allow safe cleanup of partially initialized managers.
    if (!variables) {
        return;
    }
    YmpVariable *vars = (YmpVariable *) variables->priv_data;
    for (size_t i = 0; i < variables->length; i++) {
        free(vars[i].value);
        free(vars[i].name);
    }
    free(vars);
    free(variables);
}

static void variable_set_value_fn(VariableManager *variables, const char *name, const char *value, bool read_only) {
    // Reject missing arguments before touching variable storage.
    if (!variables || !name || !value) {
        print(_("Invalid VariableManager.\n"));
        return;
    }
    YmpVariable *vars = (YmpVariable *) variables->priv_data;

    // Search for existing variable
    for (size_t i = 0; i < variables->length; i++) {
        if (strcmp(name, vars[i].name) == 0) {
            // A normal assignment must not shadow or duplicate a read-only
            // variable; the original value stays in place.
            if (!read_only && vars[i].read_only) {
                return;
            }
            free(vars[i].value);            // Free old value
            vars[i].value = strdup(value);  // Allocate new memory for the value
            if (read_only) {
                vars[i].read_only = true;
            }
            return;
        }
    }

    if (variables->length >= variables->capacity) {
        // Reallocate variable storage
        variables->capacity += 32;
        YmpVariable *new_vars = realloc(variables->priv_data, sizeof(YmpVariable) * variables->capacity);
        if (!new_vars) {
            print(_("Memory allocation failed.\n"));
            return;
        }
        variables->priv_data = new_vars;
        vars = new_vars;  // Update local pointer
    }

    debug("variable set: %s => %s\n", name, value);
    vars[variables->length].name = strdup(name);    // Allocate memory for the name
    vars[variables->length].value = strdup(value);  // Allocate memory for the value
    vars[variables->length].read_only = read_only;
    variables->length++;
}

void visible variable_set_value(VariableManager *variables, const char *name, const char *value) {
    variable_set_value_fn(variables, name, value, false);
}

void visible variable_set_value_read_only(VariableManager *variables, const char *name, const char *value) {
    variable_set_value_fn(variables, name, value, true);
}

visible char *variable_get_value(VariableManager *variables, const char *name) {
    // Return an empty string for invalid lookups so callers can use the result
    // directly in string operations.
    if (!variables || !name) {
        print(_("Invalid VariableManager\n"));
        return "";
    }
    YmpVariable *vars = (YmpVariable *) variables->priv_data;
    debug("variable get: %s\n", name);
    for (size_t i = 0; i < variables->length; i++) {
        if (strcmp(name, vars[i].name) == 0) {
            return vars[i].value;  // Return the value if found
        }
    }
    return "";  // Return empty string if not found
}

visible char **variable_get_names(VariableManager *variables) {
    if (!variables) {
        print(_("Invalid VariableManager.\n"));
        return NULL;
    }
    YmpVariable *vars = (YmpVariable *) variables->priv_data;
    array *a = array_new();
    for (size_t i = 0; i < variables->length; i++) {
        debug("variable : %s\n", vars[i].name);
        array_add(a, vars[i].name);
    }
    array_sort(a);
    char **ret = array_get(a, NULL);
    array_unref(a);
    return ret;
}

char *get_value(const char *name) {
    if (!global) {
        global = ymp_init();
        warning(_("Please call ymp_init() before using get_value().\n"));
    }
    return variable_get_value(global->variables, name);
}

void set_value(const char *name, const char *value) {
    if (!global) {
        global = ymp_init();
        warning(_("Please call ymp_init() before using set_value().\n"));
    }
    variable_set_value(global->variables, name, value);
}

void set_value_read_only(const char *name, const char *value) {
    if (!global) {
        global = ymp_init();
        warning(_("Please call ymp_init() before using set_value_read_only().\n"));
    }
    variable_set_value_read_only(global->variables, name, value);
}
