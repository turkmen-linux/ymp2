#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/array.h>

// qsort comparator for arrays of owned C strings.
static int array_compare_strings(const void *a, const void *b) {
    const char *sa = *(const char *const *) a;
    const char *sb = *(const char *const *) b;
    return strcmp(sa, sb);
}

// Ensure capacity for at least `needed` entries, growing in 1024-slot steps
// and zeroing newly allocated slots. Caller must hold arr->lock.
static inline bool array_reserve(array *arr, size_t needed) {
    if (needed <= arr->capacity) {
        return true;
    }
    size_t new_capacity = arr->capacity;
    while (new_capacity < needed) {
        new_capacity += 1024;
    }
    char **new_data = (char **) realloc(arr->data, new_capacity * sizeof(char *));
    if (!new_data) {
        return false;
    }
    arr->data = new_data;
    for (size_t i = arr->capacity; i < new_capacity; i++) {
        arr->data[i] = NULL;
    }
    arr->capacity = new_capacity;
    return true;
}

// Allocate an empty thread-safe string array with initial capacity 1024.
visible array *array_new() {
    array *arr = (array *) calloc(1, sizeof(array));
    if (!arr) {
        print(_("Memory allocation failed.\n"));
        return NULL;
    }
    arr->data = (char **) calloc(1024, sizeof(char *));
    if (!arr->data) {
        print(_("Memory allocation failed.\n"));
        free(arr);
        return NULL;
    }
    arr->size = 0;
    arr->capacity = 1024;
    arr->removed = 0;
    arr->lock = (pthread_mutex_t) PTHREAD_MUTEX_INITIALIZER;
    return arr;
}

// Append a copy of value to the array; ownership stays with the array.
visible void array_add(array *arr, const char *value) {
    if (!arr || !value) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    if (!array_reserve(arr, arr->size + 1)) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    char *copy = strdup(value);
    if (!copy) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    arr->data[arr->size] = copy;
    arr->size++;
    pthread_mutex_unlock(&arr->lock);
}

// Replace the entire contents with copies of new_data (NULL clears the array).
visible void array_set(array *arr, char **new_data) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    for (size_t i = 0; i < arr->capacity; i++) {
        if (arr->data[i]) {
            free(arr->data[i]);
            arr->data[i] = NULL;
        }
    }
    arr->size = 0;
    arr->removed = 0;
    if (new_data) {
        for (size_t i = 0; new_data[i]; i++) {
            if (array_reserve(arr, arr->size + 1)) {
                char *copy = strdup(new_data[i]);
                if (copy) {
                    arr->data[arr->size++] = copy;
                }
            }
        }
    }
    pthread_mutex_unlock(&arr->lock);
}

// Concatenate all elements into a single newly allocated string.
visible char *array_get_string(array *arr) {
    if (!arr) {
        warning(_("Invalid array detected.\n"));
        return NULL;
    }
    pthread_mutex_lock(&arr->lock);
    size_t tot_len = 0;
    for (size_t i = 0; i < arr->size; i++) {
        if (arr->data[i] != NULL) {
            tot_len += strlen(arr->data[i]);
        }
    }
    char *ret = calloc(tot_len + 1, sizeof(char));
    if (!ret) {
        pthread_mutex_unlock(&arr->lock);
        return NULL;
    }
    for (size_t i = 0; i < arr->size; i++) {
        if (arr->data[i] != NULL) {
            strcat(ret, arr->data[i]);
        }
    }
    pthread_mutex_unlock(&arr->lock);
    return ret;
}

visible void array_adds(array *arr, char **value) {
    if (!arr || !value) {
        return;
    }
    for (size_t i = 0; value[i]; i++) {
        array_add(arr, value[i]);
    }
}

// Remove every occurrence of item, compacting the remaining entries in place.
visible void array_remove(array *arr, const char *item) {
    if (!arr || !item) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    size_t write = 0;
    for (size_t read = 0; read < arr->size; read++) {
        if (arr->data[read] != NULL && strcmp(arr->data[read], item) == 0) {
            free(arr->data[read]);
            continue;
        }
        if (write != read) {
            arr->data[write] = arr->data[read];
        }
        write++;
    }
    for (size_t i = write; i < arr->size; i++) {
        arr->data[i] = NULL;
    }
    arr->size = write;
    arr->removed = 0;
    pthread_mutex_unlock(&arr->lock);
}

// Test membership by string equality.
visible bool array_has(array *arr, const char *name) {
    if (!arr || !name) {
        return false;
    }
    pthread_mutex_lock(&arr->lock);
    for (size_t i = 0; i < arr->size; i++) {
        if (arr->data[i] && strcmp(arr->data[i], name) == 0) {
            pthread_mutex_unlock(&arr->lock);
            return true;
        }
    }
    pthread_mutex_unlock(&arr->lock);
    return false;
}

// Remove duplicates in place while preserving first-seen order.
visible void array_uniq(array *arr) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    size_t write = 0;
    for (size_t read = 0; read < arr->size; read++) {
        if (arr->data[read] == NULL) {
            continue;
        }
        bool duplicate = false;
        for (size_t i = 0; i < write; i++) {
            if (arr->data[i] != NULL && strcmp(arr->data[i], arr->data[read]) == 0) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            free(arr->data[read]);
            continue;
        }
        if (write != read) {
            arr->data[write] = arr->data[read];
        }
        write++;
    }
    for (size_t i = write; i < arr->size; i++) {
        arr->data[i] = NULL;
    }
    arr->size = write;
    arr->removed = 0;
    pthread_mutex_unlock(&arr->lock);
}

// Remove the element at index and shift subsequent entries left.
visible void array_pop(array *arr, size_t index) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    if (index >= arr->size) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    free(arr->data[index]);
    for (size_t i = index; i + 1 < arr->size; i++) {
        arr->data[i] = arr->data[i + 1];
    }
    arr->size--;
    arr->data[arr->size] = NULL;
    arr->removed = 0;
    pthread_mutex_unlock(&arr->lock);
}

// Insert a copy of value at index, clamping indexes past the end to append.
visible void array_insert(array *arr, const char *value, size_t index) {
    if (!arr || !value) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    if (index > arr->size) {
        index = arr->size;
    }
    if (!array_reserve(arr, arr->size + 1)) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    char *copy = strdup(value);
    if (!copy) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    for (size_t pos = arr->size; pos > index; pos--) {
        arr->data[pos] = arr->data[pos - 1];
    }
    arr->data[index] = copy;
    arr->size++;
    pthread_mutex_unlock(&arr->lock);
}

// Sort elements lexicographically.
visible void array_sort(array *arr) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    if (arr->size > 1) {
        qsort(arr->data, arr->size, sizeof(char *), array_compare_strings);
    }
    pthread_mutex_unlock(&arr->lock);
}

// Return a newly allocated NULL-terminated snapshot of the current elements
// (each string is duplicated; caller must free both entries and the array).
// Also reports the element count via len when provided.
visible char **array_get(array *arr, size_t *len) {
    if (!arr) {
        if (len) {
            *len = 0;
        }
        return NULL;
    }
    pthread_mutex_lock(&arr->lock);
    size_t count = 0;
    for (size_t i = 0; i < arr->size; i++) {
        if (arr->data[i] != NULL) {
            count++;
        }
    }
    char **ret = calloc((count + 1), sizeof(char *));
    if (!ret) {
        pthread_mutex_unlock(&arr->lock);
        if (len) {
            *len = 0;
        }
        return NULL;
    }
    size_t ret_index = 0;
    for (size_t i = 0; i < arr->size; i++) {
        if (arr->data[i] != NULL) {
            ret[ret_index] = strdup(arr->data[i]);
            if (!ret[ret_index]) {
                for (size_t j = 0; j < ret_index; j++) {
                    free(ret[j]);
                }
                free(ret);
                pthread_mutex_unlock(&arr->lock);
                if (len) {
                    *len = 0;
                }
                return NULL;
            }
            debug("item: %s index: %ld len: %ld\n", ret[ret_index], ret_index, arr->size);
            ret_index++;
        }
    }
    if (len) {
        *len = ret_index;
    }
    ret[ret_index] = NULL;
    pthread_mutex_unlock(&arr->lock);
    return ret;
}

// Reverse the order of elements in place.
visible void array_reverse(array *arr) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    for (size_t start = 0; start + 1 < arr->size; start++) {
        size_t end = arr->size - 1 - start;
        if (start >= end) {
            break;
        }
        char *temp = arr->data[start];
        arr->data[start] = arr->data[end];
        arr->data[end] = temp;
    }
    pthread_mutex_unlock(&arr->lock);
}

// Free the array and all strings it owns.
visible void array_unref(array *arr) {
    if (arr == NULL) {
        return;
    }
    for (size_t i = 0; i < arr->capacity; i++) {
        if (arr->data[i]) {
            free(arr->data[i]);
        }
    }
    free(arr->data);
    pthread_mutex_destroy(&arr->lock);
    free(arr);
}

// Remove all elements while keeping the allocated storage and capacity.
visible void array_clear(array *arr) {
    if (arr == NULL) {
        return;
    }
    for (size_t i = 0; i < arr->capacity; i++) {
        if (arr->data[i]) {
            free(arr->data[i]);
            arr->data[i] = NULL;
        }
    }
    arr->size = 0;
    arr->removed = 0;
}
