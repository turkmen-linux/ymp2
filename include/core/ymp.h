#ifndef _ymp_h
#define _ymp_h
/**
 * @file ymp.h
 * @brief Main header file for the libymp library.
 *
 * This library is responsible for managing and executing events through an
 * operation manager. It provides an interface for initializing and
 * interacting with the Ymp structure, which encapsulates the operation
 * management functionality.
 */

#include <core/operations.h>
#include <core/variable.h>
#include <utils/array.h>

#include <setjmp.h>

/**
 * @struct ErrorContext
 * @brief Represents the context for error handling.
 *
 * This structure holds the information necessary for managing error states,
 * including a jump buffer for non-local jumps, an error code, and a flag
 * indicating whether error handling is enabled.
 */
typedef struct {
    jmp_buf buf;    /**< Buffer for non-local jumps. */
    int code;       /**< Error code representing the type of error. */
    bool enable;    /**< Flag indicating if error handling is enabled. */
} ErrorContext;

/** @cond */
extern ErrorContext exception;
#ifndef try
#define try \
    exception.enable = true; \
    exception.code=setjmp(exception.buf);\
    if (exception.code == 0)
#define catch \
    else if (exception.enable) { \
        exception.enable = false; \
    } if(true)
#define throw(code) \
    if (exception.enable) {\
        longjmp(exception.buf, code); \
    }
#endif
/** @endcond */
/**
 * @struct Ymp
 * @brief Represents the main structure for the Ymp library.
 *
 * The Ymp structure contains a pointer to an OperationManager, which is
 * responsible for handling various operations and events within the
 * library. This structure serves as the primary interface for users
 * to interact with the library's functionality.
 */
typedef struct {
    OperationManager *manager; /**< Pointer to the main `OperationManager` instance */
    VariableManager *variables; /**< Pointer to the main `VariableManager` instance */
    array *errors; /**< Pointer to an array that holds error messages. */
/** @cond */
    void* priv_data; /* Private data. Do not touch! */
/** @endcond */
} Ymp;

/** @cond */
#ifdef YMP_GETTEXT
    #include <libintl.h>
    #include <locale.h>
    #include <stdio.h>
    #define _(String) gettext(String)
    #ifndef LOCALEDIR
        #define LOCALEDIR "/usr/share/locale"
    #endif
#else
    #define _(String) String
#endif
/** @endcond */

/**
 * @brief Initializes a Ymp structure.
 *
 * This function allocates memory for a new Ymp structure and initializes
 * its internal components, including the associated OperationManager.
 * The user is responsible for managing the memory of the returned
 * Ymp structure, including freeing it when it is no longer needed.
 *
 * @return A pointer to the newly created Ymp structure, or NULL if
 *         the initialization fails (e.g., due to memory allocation
 *         failure).
 *
 * @code
 * Ymp *ymp = ymp_init();
 * if (!ymp) {
 *     fprintf(stderr, "Failed to initialize ymp\n");
 *     return 1;
 * }
 * char *args[] = { "Hello World", NULL };
 * ymp_add(ymp, "print", args);
 * ymp_run(ymp);
 * ymp_unref(ymp);
 * @endcode
 */
Ymp* ymp_init();

/**
 * @brief Adds a new entry to the Ymp structure.
 *
 * This function adds a new entry identified by the given name to the
 * specified Ymp structure. The additional arguments can be passed
 * through the `args` parameter, which can be used to provide any
 * necessary data for the new entry.
 *
 * @param ymp Pointer to the Ymp structure where the entry will be added.
 * @param name The name of the entry to be added. This should be a
 *             null-terminated string.
 * @param args Pointer to additional arguments that may be needed for
 *             the entry. The interpretation of this pointer depends on
 *             the specific implementation and usage context.
 *
 * @note Ensure that the Ymp structure is properly initialized before
 *       calling this function. The behavior is undefined if the
 *       structure is not valid.
 *
 * @code
 * Ymp *ymp = ymp_init();
 * char *args[] = { "Hello World", NULL };
 * ymp_add(ymp, "print", args);
 * ymp_run(ymp);
 * ymp_unref(ymp);
 * @endcode
 */
void ymp_add(Ymp* ymp, const char* name, void* args);

/**
 * @brief Executes operations on items in the Ymp queue.
 *
 * This function iterates through the items in the Ymp queue and performs
 * the main operation for each item. If an operation returns a positive
 * value, the iteration is halted, and the return code of the operation
 * is returned.
 *
 * @param ymp A pointer to a Ymp structure that contains the queue and
 *            associated data.
 * @return int Returns the return code of the operation. A positive
 *             value indicates that the operation was successful and
 *             the iteration was stopped. A value of 0 or negative
 *             indicates that all operations were executed without
 *             early termination.
 * @code
 * Ymp *ymp = ymp_init();
 * char *args[] = { "curl", NULL };
 * ymp_add(ymp, "install", args);
 * int rc = ymp_run(ymp);
 * ymp_unref(ymp);
 * return rc;
 * @endcode
 */

int ymp_run(Ymp* ymp);

/**
 * @brief Decrements the reference count of a Ymp object.
 *
 * This function is used to release a reference to a Ymp object. When the reference count
 * reaches zero, the object is freed and any associated resources are released.
 * It is important to call this function for every call to @ref ymp_init to avoid memory leaks.
 *
 * @param ymp A pointer to the Ymp object whose reference count is to be decremented.
 *            This pointer must not be NULL. If it is NULL, the behavior is undefined.
 *
 * @note This function is not thread-safe. Ensure that no other threads are accessing
 *       the Ymp object while this function is called.
 *
 * @warning Calling this function on an already freed object will lead to undefined behavior.
 *
 * @code
 * Ymp *ymp = ymp_init();
 * // ... use ymp ...
 * ymp_unref(ymp);
 * @endcode
 */
void ymp_unref(Ymp* ymp);

/** @cond */
invisible Ymp *global;
/** @endcond */
/**
 * @brief Reloads the configuration file selected by the current variables.
 */
void ymp_reload_config(void);

/**
 * @brief Reads a value from a dotted configuration section such as
 *        "package.use" for the given key/package name.
 * @return Newly allocated value or NULL when not found.
 *
 * @code
 * char *use = ymp_get_config_value("package.use", "busybox");
 * if (use) {
 *     printf("busybox use flags: %s\n", use);
 *     free(use);
 * }
 * @endcode
 */
char *ymp_get_config_value(const char *section, const char *key);

#ifdef PLUGIN_SUPPORT
/**
 * @brief Loads a plugin from the specified path into the Ymp instance.
 *
 * This function initializes and loads a plugin, making it available for use
 * within the provided Ymp instance. The plugin's functionality can then be
 * accessed through the Ymp interface.
 *
 * @param ymp Pointer to the Ymp instance where the plugin will be loaded.
 * @param path The path to the plugin file to be loaded.
 *
 * @code
 * Ymp *ymp = ymp_init();
 * load_plugin(ymp, "/usr/lib/ymp/plugins/libymp_hello.so");
 * ymp_unref(ymp);
 * @endcode
 */
void load_plugin(Ymp *ymp, const char* path);
#endif
#endif
