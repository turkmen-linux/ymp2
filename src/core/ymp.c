#include <ctype.h>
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
#include <utils/yaml.h>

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
static char *loaded_config_data = NULL;

static YmpPrivate *queue_init() {
    YmpPrivate *queue = (YmpPrivate *) calloc(1, sizeof(YmpPrivate));
    if (!queue) {
        return NULL;
    }
    queue->length = 0;
    queue->capacity = 32;
    queue->item = calloc(32, sizeof(OperationJob));
    // Clean up the partially initialized queue on allocation failure.
    if (!queue->item) {
        free(queue);
        return NULL;
    }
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
    // Terminate immediately from the signal handler; returning or unwinding
    // with longjmp here could leave undefined state.
    _exit(128 + signal);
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

static void config_set_build(VariableManager *manager, const char *key, const char *value) {
    if (strcmp(key, "directory") == 0) {
        size_t len = strlen(value);
        if (len > 0 && value[len - 1] != '/') {
            char *dir = build_string("%s/", value);
            variable_set_value(manager, "BUILD_DIR", dir);
            free(dir);
        } else {
            variable_set_value(manager, "BUILD_DIR", value);
        }
    } else if (strcmp(key, "jobs") == 0) {
        variable_set_value(manager, "build:jobs", value);
    } else if (strcmp(key, "cc") == 0) {
        variable_set_value(manager, "build:cc", value);
    } else if (strcmp(key, "cflags") == 0) {
        variable_set_value(manager, "build:cflags", value);
    } else if (strcmp(key, "cxxflags") == 0) {
        variable_set_value(manager, "build:cxxflags", value);
    } else if (strcmp(key, "ldflags") == 0) {
        variable_set_value(manager, "build:ldflags", value);
    } else if (strcmp(key, "target") == 0) {
        variable_set_value(manager, "build:target", value);
    } else if (strcmp(key, "debug") == 0) {
        variable_set_value(manager, "build:debug", value);
    }
}

static void config_set_ymp(VariableManager *manager, const char *key, const char *value) {
    if (strcmp(key, "use") == 0) {
        if (strcmp(value, "all") != 0 && value[0] != '\0') {
            variable_set_value(manager, "build:use", value);
        }
    } else if (strcmp(key, "allow-oem") == 0 || strcmp(key, "unblock") == 0 ||
               strcmp(key, "useragent") == 0 || strcmp(key, "compress") == 0 ||
               strcmp(key, "no-emerge") == 0 || strcmp(key, "debug") == 0 ||
               strcmp(key, "verbose") == 0 || strcmp(key, "check-oem") == 0 ||
               strcmp(key, "block-wsl") == 0 || strcmp(key, "warn-usrmerge") == 0) {
        variable_set_value(manager, key, value);
    }
}

// Select --config first, then a DESTDIR-scoped config file, then /etc/ymp.yaml.
static char *config_default_path(VariableManager *manager) {
    const char *explicit = variable_get_value(manager, "config");
    if (explicit && explicit[0] != '\0') {
        return strdup(explicit);
    }
    const char *destdir = variable_get_value(manager, "DESTDIR");
    if (destdir && destdir[0] != '\0' && strcmp(destdir, "/") != 0) {
        char *scoped = build_string("%s/etc/ymp.yaml", destdir);
        if (isfile(scoped)) {
            return scoped;
        }
        free(scoped);
    }
    return strdup("/etc/ymp.yaml");
}

static void load_config_file(VariableManager *manager) {
    char *config_path = config_default_path(manager);
    char *data = (config_path && isfile(config_path)) ? readfile(config_path) : NULL;
    free(config_path);
    // Keep the parsed source around so dotted lookups such as package.use can
    // be queried later without re-reading the file.
    free(loaded_config_data);
    loaded_config_data = data;
    if (!data) {
        return;
    }
    static const char *ymp_keys[] = {
        "use", "allow-oem", "unblock", "useragent", "compress",
        "no-emerge", "debug", "verbose", "check-oem", "block-wsl",
        "warn-usrmerge", NULL
    };
    static const char *build_keys[] = {
        "directory", "jobs", "cc", "cflags", "cxxflags", "ldflags",
        "target", "debug", NULL
    };
    char *area = yaml_has_area(data, "ymp") ? yaml_get_area(data, "ymp") : NULL;
    if (area) {
        for (size_t i = 0; ymp_keys[i]; i++) {
            char *value = yaml_get_value(area, ymp_keys[i]);
            if (value) {
                config_set_ymp(manager, ymp_keys[i], value);
                free(value);
            }
        }
        free(area);
    }
    area = yaml_has_area(data, "build") ? yaml_get_area(data, "build") : NULL;
    if (area) {
        for (size_t i = 0; build_keys[i]; i++) {
            char *value = yaml_get_value(area, build_keys[i]);
            if (value) {
                config_set_build(manager, build_keys[i], value);
                free(value);
            }
        }
        free(area);
    }
}

// Reload the active config file after --config changes the selected path.
visible void ymp_reload_config(void) {
    if (global) {
        load_config_file(global->variables);
    }
}

// Look up a dotted configuration section (for example "package.use") and key.
visible char *ymp_get_config_value(const char *section, const char *key) {
    if (!loaded_config_data || !section || !key) {
        return NULL;
    }
    char *current = strdup(loaded_config_data);
    char *copy = strdup(section);
    if (!current || !copy) {
        free(current);
        free(copy);
        return NULL;
    }
    char *save = NULL;
    for (char *token = strtok_r(copy, ".", &save); token;
         token = strtok_r(NULL, ".", &save)) {
        if (!yaml_has_area(current, token)) {
            free(current);
            free(copy);
            return NULL;
        }
        char *next = yaml_get_area(current, token);
        free(current);
        current = next;
    }
    char *value = yaml_get_value(current, key);
    free(current);
    free(copy);
    return value;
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
    // Abort initialization cleanly if either manager could not be created.
    if (!ymp->manager || !ymp->variables) {
        ymp_unref(ymp);
        return NULL;
    }
    load_default_variables(ymp->variables);
    load_config_file(ymp->variables);
    ymp->errors = array_new();
    // Fill private space
    ymp->priv_data = (void *) queue_init();
    // Free the whole Ymp instance if the error array or queue is missing.
    if (!ymp->errors || !ymp->priv_data) {
        ymp_unref(ymp);
        return NULL;
    }
    ctx_init(ymp->manager);  // Load from ctx
    if (global == NULL) {
        global = ymp;
    }
    if (getenv("DEBUG")) {
        variable_set_value(ymp->variables, "debug", "true");
        logger_set_status(DEBUG, true);
    }
    struct sigaction sigact;
    // Zero the whole struct so no uninitialized flags are passed to the kernel.
    memset(&sigact, 0, sizeof(sigact));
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
    if (!ymp) {
        return;
    }
    YmpPrivate *queue = (YmpPrivate *) ymp->priv_data;
    // priv_data may be NULL when initialization failed early.
    if (queue) {
        free(queue->item);
        free(ymp->priv_data);
    }
    array_unref(ymp->errors);
    variable_manager_unref(ymp->variables);
    operation_manager_unref(ymp->manager);
    // Do not leave the global pointer dangling after freeing the instance.
    if (global == ymp) {
        global = NULL;
    }
    free(ymp);
}

visible void ymp_add(Ymp *ymp, const char *name, void *args) {
    // Ignore calls on an uninitialized instance.
    if (!ymp || !ymp->priv_data) {
        return;
    }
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

static bool contains_ci(const char *text, const char *needle) {
    if (!text || !needle) {
        return false;
    }
    size_t nlen = strlen(needle);
    if (nlen == 0) {
        return true;
    }
    for (const char *p = text; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char) p[i]) == tolower((unsigned char) needle[i])) {
            i++;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

// Optional platform checks are opt-in so normal Linux/container usage is not
// rejected; unlike the old ymp1 WSL blocker, failures report errors safely.
static bool platform_checks(void) {
    if (get_bool("block-wsl")) {
        char *version = isfile("/proc/version") ? readfile("/proc/version") : NULL;
        bool wsl = version && (contains_ci(version, "microsoft") || contains_ci(version, "wsl"));
        free(version);
        if (wsl) {
            error_add(_("Using ymp in WSL environment is not allowed.\n"));
            return false;
        }
    }
    if (get_bool("check-oem")) {
        if (isfile("/sys/firmware/acpi/tables/MSDM") &&
            !get_bool("allow-oem") && !isfile("/.allow-oem")) {
            error_add(_("OEM is not allowed! Please use --allow-oem to allow oem.\n"));
            return false;
        }
    }
    if (get_bool("warn-usrmerge")) {
        bool merged = false;
        const char *links[] = { "/bin", "/sbin", "/lib", "/lib64", NULL };
        for (size_t i = 0; links[i] && !merged; i++) {
            if (issymlink(links[i])) {
                char *target = sreadlink(links[i]);
                if (target && strstr(target, "usr")) {
                    merged = true;
                }
                free(target);
            }
        }
        if (merged) {
            warning(_("UsrMerge detected! Ymp may not working good.\n"));
        }
    }
    return true;
}

visible int ymp_run(Ymp *ymp) {
    // Treat a NULL instance as a failed run.
    if (!ymp) {
        return 1;
    }
#ifndef NDEBUG
    size_t begin_time = get_epoch();
#endif
    ymp_set_logger_status();
    if (!platform_checks()) {
        return 31;
    }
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
