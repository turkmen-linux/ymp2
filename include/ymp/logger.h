#ifndef _ymp1_logger_h
#define _ymp1_logger_h

#include <ymp/compat_types.h>

extern char *build_string(char *message, ...);

void ymp1_print(char *msg);
void ymp1_warning(char *msg);
void ymp1_debug(char *msg);
void ymp1_debug_fn(char *message);
void ymp1_info(char *msg);
void ymp1_print_stderr(char *msg);
void ymp1_warning_fn(char *message);
void ymp1_info_fn(char *message);
void ymp1_logger_init(void);
void ymp1_set_terminal_title(char *message);

#define print ymp1_print
#define warning ymp1_warning
#define debug ymp1_debug
#define debug_fn ymp1_debug_fn
#define info ymp1_info
#define print_stderr ymp1_print_stderr
#define warning_fn ymp1_warning_fn
#define info_fn ymp1_info_fn
#define logger_init ymp1_logger_init
#define set_terminal_title ymp1_set_terminal_title

#define fdebug(A, ...) \
    do { \
        char *message = build_string(A, ##__VA_ARGS__); \
        debug(message); \
        free(message); \
    } while (0)
#define finfo(A, ...) \
    do { \
        char *message = build_string(A, ##__VA_ARGS__); \
        info(message); \
        free(message); \
    } while (0)
#define fwarning(A, ...) \
    do { \
        char *message = build_string(A, ##__VA_ARGS__); \
        warning(message); \
        free(message); \
    } while (0)

#endif
