#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/operations.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <sys/stat.h>
#include <utils/error.h>
#include <utils/string.h>

typedef struct {
    bool running;
} OperationManagerPriv;

visible OperationManager *operation_manager_new() {
    // Allocate memory for the OperationManager instance
    OperationManager *manager = (OperationManager *) calloc(1, sizeof(OperationManager));
    if (manager == NULL) {
        return NULL;  // Memory allocation failed
    }
    manager->priv_data = (void *) calloc(1, sizeof(OperationManagerPriv));
    if (manager->priv_data == NULL) {
        free(manager);
        return NULL;  // Memory allocation failed
    }

    // Initialize the members of the OperationManager
    manager->operations = NULL;
    manager->length = 0;
    manager->capacity = 0;
    memset(&manager->on_error, 0, sizeof(Operation));

    // Private area
    OperationManagerPriv *priv = (OperationManagerPriv *) manager->priv_data;
    priv->running = false;

    return manager;  // Return the pointer to the newly created instance
}

visible void operation_manager_unref(OperationManager *manager) {
    if (!manager) {
        return;
    }
    free(manager->priv_data);
    for (size_t i = 0; i < manager->length; i++) {
        if (manager->operations[i].help) {
            help_unref(manager->operations[i].help);
        }
    }
    if (manager->on_error.help) {
        help_unref(manager->on_error.help);
    }
    free(manager->operations);
    free(manager);
}

Operation visible get_operation_by_name(OperationManager *manager, const char *name) {
    // Return an empty operation when lookup arguments are invalid.
    if (!manager || !name) {
        return (Operation) { 0 };
    }
    for (size_t i = 0; i < manager->length; i++) {
        if (strcmp(manager->operations[i].name, name) == 0) {
            return manager->operations[i];
        }
        if (manager->operations[i].alias) {
            char **alias = split(manager->operations[i].alias, ":");
            for (size_t a = 0; alias[a]; a++) {
                if (strcmp(alias[a], name) == 0) {
                    for (size_t b = 0; alias[b]; b++)
                        free(alias[b]);
                    free(alias);
                    return manager->operations[i];
                }
            }
            for (size_t b = 0; alias[b]; b++)
                free(alias[b]);
            free(alias);
        }
    }
    return (Operation) { 0 };
}

void visible operation_register(OperationManager *manager, Operation new_op) {
    // Check if we need to resize the array
    if (manager->length >= manager->capacity) {
        size_t new_capacity = manager->capacity + 32;  // Increase capacity by 32
        Operation *new_ops = realloc(manager->operations, sizeof(Operation) * new_capacity);

        // Check if realloc was successful
        if (new_ops == NULL) {
            print(_("Memory allocation failed.\n"));
            return;
        }

        // Update the manager's ops and capacity
        manager->operations = new_ops;
        manager->capacity = new_capacity;
    }

    // Add the new operation to the array
    manager->operations[manager->length] = new_op;  // Assuming Operation has a proper assignment operator
    manager->length++;                              // Increment the count of operations
}

int visible operation_main(OperationManager *manager, const char *name, void *args) {
    if (!name) {
        return 0;
    }
    if (!manager) {
        return 1;
    }
    size_t len = 0;
    if (args) {
        for (len = 0; ((char **) args)[len]; len++) {
        }
    }
    int status = 1;
    OperationManagerPriv *priv = (OperationManagerPriv *) manager->priv_data;
    Operation op = get_operation_by_name(manager, name);
    if (!op.call) {
        char *msg = build_string("Invalid operation name: %s\n", name);
        error_add(msg);
        free(msg);
        return status;
    }
    if ((strcmp(name, "help") != 0) && get_bool("help")) {
        char *fargs[] = { op.name, NULL };
        return operation_main(manager, (char *) "help", (void *) fargs);
    }
    if (len < op.min_args) {
        debug("Minimum arguments error: expected %d, got %d", op.min_args, len);
        goto operation_main_on_error;
    }
    priv->running = true;
    mode_t u = umask(0022);
    set_value("OPERATION", op.name);
    status = op.call(args);
    set_value("OPERATION", "");
    (void) umask(u);
    priv->running = false;
    // Recorded errors must produce a non-zero exit status even if the
    // operation itself did not return a positive error code.
    if (status <= 0 && has_error()) {
        status = 1;
    }
    if (status > 0 && has_error()) {
        error(status);
    }
    if (status > 0) {
    operation_main_on_error:
        warning(_("Operation failed: %s (exited with code %d)\n"), op.name, status);
        if (manager->on_error.call) {
            mode_t ue = umask(0022);
            manager->on_error.call(NULL);
            (void) umask(ue);
        }
    }
    return status;
}
