#include <dlfcn.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#if __GNU_LIBRARY__
#include <execinfo.h>
#endif

#include <config.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/color.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/process.h>
#include <utils/string.h>
#include <utils/tty.h>

void ctx_init(OperationManager *manager);

visible ErrorContext exception;

typedef struct {
    const char *name;
    void *args;
} OperationJob;

typedef struct {
    OperationJob *item;
    size_t length;
    size_t capacity;
} YmpPrivate;

Ymp *global;

static YmpPrivate *queue_init() {
    YmpPrivate *queue = (YmpPrivate *) calloc(1, sizeof(YmpPrivate));
    if (!queue) {
        return NULL;
    }
    queue->length = 0;
    queue->capacity = 32;
    queue->item = calloc(32, sizeof(OperationJob));
    return queue;
}
static void sigsegv_event(int signal) {
#if __GNU_LIBRARY__
    void *array[10];
    size_t size;
    char **strings;
    size_t i;
    /* Get backtrace */
    size = backtrace(array, 10);
    strings = backtrace_symbols(array, size);

    print(_("Segmentation fault:\n"));
    for (i = 0; i < size; i++) {
        print("%s\n", strings[i]);
    }

    /* Free the memory allocated by backtrace_symbols */
    free(strings);
#endif
    longjmp(exception.buf, signal);
}
#ifdef YMP_GETTEXT
static void gettext_init() {
    setlocale(LC_ALL, "");
    bindtextdomain("ymp", LOCALEDIR);
    textdomain("ymp");
}
#endif

static void load_default_variables(VariableManager *manager) {
    variable_set_value_read_only(manager, "VERSION", VERSION);
#ifdef PLUGIN_SUPPORT
    variable_set_value(manager, "plugindir", PLUGINDIR);
#endif
    // build
    variable_set_value(manager, "BUILD_DIR", BUILD_DIR);
    variable_set_value(manager, "build:cc", "gcc");
    variable_set_value(manager, "build:cxx", "g++");
    variable_set_value(manager, "build:cflags", "-O2 -s");
    variable_set_value(manager, "build:cxxflags", "-O2 -s");
    variable_set_value(manager, "build:ldflags", "");
    // install
    variable_set_value(manager, "DESTDIR", "/");
    variable_set_value(manager, "no-emerge", "false");
}

visible Ymp *ymp_init() {
#ifdef YMP_GETTEXT
    gettext_init();
#endif
    setup_terminos();
    // Allocate memory for Ymp instance
#ifndef NDEBUG
    size_t begin_time = get_epoch();
#endif
    Ymp *ymp = (Ymp *) calloc(1, sizeof(Ymp));
    if (ymp == NULL) {
        return NULL;  // Memory allocation failed!
    }
    if (!isatty(fileno(stdout))) {
        ;  // is not interactive
    }
    ymp->manager = operation_manager_new();  // Operation manager.
    ymp->variables = variable_manager_new();
    load_default_variables(ymp->variables);
    ymp->errors = array_new();
    // Fill private space
    ymp->priv_data = (void *) queue_init();
    ctx_init(ymp->manager);  // Load from ctx
    if (global == NULL) {
        global = ymp;
    }
    if (getenv("DEBUG")) {
        variable_set_value(ymp->variables, "debug", "true");
        logger_set_status(DEBUG, true);
    }
    struct sigaction sigact;
    sigact.sa_handler = sigsegv_event;
    sigemptyset(&sigact.sa_mask);
    sigact.sa_flags = 0;
    sigaction(SIGSEGV, &sigact, NULL);
#ifdef PLUGIN_SUPPORT
    char **plugins = find(PLUGINDIR);
    size_t i = 0;
    while (plugins[i]) {
        if (endswith(plugins[i], ".so")) {
            load_plugin(ymp, plugins[i]);
        }
        free(plugins[i]);
        i++;
    }
    free(plugins);
#endif
#ifndef NDEBUG
    size_t done_time = get_epoch() - begin_time;
    debug("ymp init done in %ld µs\n", done_time);
#endif

    return ymp;  // Return the pointer to the newly created instance
}

visible void ymp_unref(Ymp *ymp) {
    YmpPrivate *queue = (YmpPrivate *) ymp->priv_data;
    free(queue->item);
    free(ymp->priv_data);
    array_unref(ymp->errors);
    variable_manager_unref(ymp->variables);
    operation_manager_unref(ymp->manager);
    free(ymp);
}

visible void ymp_add(Ymp *ymp, const char *name, void *args) {
    YmpPrivate *queue = (YmpPrivate *) ymp->priv_data;
    if (queue->length >= queue->capacity) {
        size_t new_capacity = queue->capacity + 32;
        OperationJob *new_item = realloc(queue->item, sizeof(OperationJob) * new_capacity);
        if (new_item == NULL) {
            // Handle memory allocation failure
            print(_("Memory allocation failed\n"));
            return;
        }
        queue->item = new_item;
        queue->capacity = new_capacity;
    }
    queue->item[queue->length].name = name;
    queue->item[queue->length].args = args;
    queue->length++;
}

static void ymp_set_logger_status() {
    bool quiet = get_bool("quiet");
    color_set_enabled(!get_bool("no-color"));
    logger_set_status(PRINT, !quiet);
    logger_set_status(DEBUG, get_bool("debug") && !quiet);
    logger_set_status(INFO, get_bool("verbose") && !quiet);
    logger_set_status(WARNING, !quiet && !get_bool("ignore-warning"));
    logger_set_status(ERROR, true);
}

visible int ymp_run(Ymp *ymp) {
#ifndef NDEBUG
    size_t begin_time = get_epoch();
#endif
    ymp_set_logger_status();
    YmpPrivate *queue = (YmpPrivate *) ymp->priv_data;
    int rc = 0;
    for (size_t i = 0; i < queue->length; i++) {
        rc = operation_main(ymp->manager, queue->item[i].name, queue->item[i].args);
        if (rc > 0) {
            break;
        }
    }
    free(queue->item);
    free(queue);
    ymp->priv_data = (void *) queue_init();
#ifndef NDEBUG
    debug("ymp run done in %ld µs\n", get_epoch() - begin_time);
#endif
    return rc;
}
visible void load_plugin(Ymp *ymp, const char *path) {
    (void) ymp;
    (void) path;
#ifdef PLUGIN_SUPPORT
    void *handle;
    handle = dlopen(path, RTLD_LAZY);
    if (!handle) {
        char *error_msg = build_string("Failed to load plugin: %s from %s\n", dlerror(), path);
        error_add(error_msg);
        free(error_msg);
        return;
    }
    dlerror();
    void (*plugin_func)(Ymp *ymp);
    *(void **) (&plugin_func) = dlsym(handle, "plugin_init");
    if (!plugin_func) {
        dlclose(handle);
        return;
    }
    plugin_func(ymp);
#endif
}
