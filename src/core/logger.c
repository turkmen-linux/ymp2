#include <libgen.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/color.h>
#include <utils/process.h>
#include <utils/string.h>

typedef int (*logger_fn)(const char *, va_list);

static logger_fn print_functions[] = { vprintf, NULL, vprintf, NULL, vprintf };

visible void logger_set_status(int type, bool status) {
    // Ignore unknown log types rather than writing out of bounds.
    if (type < 0 || type >= (int) (sizeof(print_functions) / sizeof(logger_fn))) {
        return;
    }
    if (status) {
        print_functions[type] = vprintf;
    } else {
        print_functions[type] = NULL;
    }
}

static size_t cur_time = 0;
// Serialize log emission so messages and debug timing stay consistent across
// worker threads.
static pthread_mutex_t logger_lock = PTHREAD_MUTEX_INITIALIZER;

visible int print_fn(const char *caller, const char *filename, int line, int type, const char *format, ...) {
    (void) caller;
    if (type < 0 || type >= (int) (sizeof(print_functions) / sizeof(logger_fn)) ||
        print_functions[type] == NULL) {
        return 0;
    }

    pthread_mutex_lock(&logger_lock);
    va_list args;
    va_start(args, format);
    if (type == DEBUG) {
        if (cur_time == 0) {
            cur_time = get_epoch();
        }
        // Extract the basename without modifying the input string.
        const char *base = filename ? strrchr(filename, '/') : NULL;
        base = base ? base + 1 : (filename ? filename : "");
        color_print(NORMAL, COLOR_MAGENTA, "[%s:%d (%s) %ld]: ", base, line, caller, get_epoch() - cur_time);
        cur_time = get_epoch();
    } else if (type == WARNING) {
        color_print(BOLD, COLOR_YELLOW, "%s: ", _("Warning"));
    } else if (type == INFO) {
        color_print(BOLD, COLOR_CYAN, "%s: ", _("INFO"));
    } else if (type == ERROR) {
        color_print(BOLD, COLOR_RED, "%s: ", _("ERROR"));
    }

    int status = print_functions[type](format, args);

    va_end(args);
    pthread_mutex_unlock(&logger_lock);
    return status;
}
