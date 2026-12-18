#ifndef _ymp1_array_h
#define _ymp1_array_h

#include <stdbool.h>
#include <stddef.h>
#include <pthread.h>

#ifndef GETTEXT_PACKAGE
#define GETTEXT_PACKAGE "ymp"
#endif

typedef struct {
    char **data;
    size_t size;
    size_t capacity;
    size_t removed;
    pthread_mutex_t lock;
} array;

array *ymp1_array_new(void);
void ymp1_array_add(array *arr, char *data);
void ymp1_array_adds(array *arr, char **data, size_t len);
void ymp1_array_set(array *arr, char **new_data, size_t len);
char **ymp1_array_get(array *arr, int *len);
char *ymp1_array_get_string(array *arr);
size_t ymp1_array_length(array *arr);
void ymp1_array_reverse(array *arr);
void ymp1_array_uniq(array *arr);
void ymp1_array_insert(array *arr, char *value, size_t index);
void ymp1_array_sort(array *arr);
void ymp1_array_unref(array *arr);
void ymp1_array_pop(array *arr, size_t index);
bool ymp1_array_has(array *arr, char *item);
void ymp1_array_remove(array *arr, char *item);

#define array_new ymp1_array_new
#define array_add ymp1_array_add
#define array_adds ymp1_array_adds
#define array_set ymp1_array_set
#define array_get ymp1_array_get
#define array_get_string ymp1_array_get_string
#define array_length ymp1_array_length
#define array_reverse ymp1_array_reverse
#define array_uniq ymp1_array_uniq
#define array_insert ymp1_array_insert
#define array_sort ymp1_array_sort
#define array_unref ymp1_array_unref
#define array_pop ymp1_array_pop
#define array_has ymp1_array_has
#define array_remove ymp1_array_remove

#endif
