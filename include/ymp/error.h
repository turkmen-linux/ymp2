#ifndef _ymp1_error_h
#define _ymp1_error_h

#include <ymp/compat_types.h>
#include <stdlib.h>

extern char *build_string(char *message, ...);

void ymp1_error(int status);
void ymp1_error_add(char *message);
gboolean ymp1_has_error(void);

#define error ymp1_error
#define error_add ymp1_error_add
#define has_error ymp1_has_error

#define ferror_add(A, ...) \
    do { \
        char *message = build_string(A, ##__VA_ARGS__); \
        error_add(message); \
        free(message); \
    } while (0)

#endif
