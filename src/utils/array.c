#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/array.h>

#define csort(A, B) qsort(A, B, sizeof(const char *), (int (*)(const void *, const void *)) strcmp)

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
    size_t start;
    for (start = 0; start < arr->capacity; start++) {
        arr->data[start] = NULL;
    }
    return arr;
}

visible void array_add(array *arr, const char *value) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    if (!value) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    // Check if we need to increase capacity
    if (arr->size >= arr->capacity) {
        size_t new_capacity = arr->capacity + 1024;
        char **new_data = (char **) realloc(arr->data, new_capacity * sizeof(char *));
        if (!new_data) {
            pthread_mutex_unlock(&arr->lock);
            return;
        }
        arr->data = new_data;
        for (size_t start = arr->capacity; start < new_capacity; start++) {
            arr->data[start] = NULL;
        }
        arr->capacity = new_capacity;
    }

    // Add the new value
    char *copy = strdup(value);
    if (!copy) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    if (arr->data[arr->size] != NULL) {
        free(arr->data[arr->size]);
    }
    arr->data[arr->size] = copy;
    arr->size++;

    pthread_mutex_unlock(&arr->lock);
}

visible void array_set(array *arr, char **new_data) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    char **replacement = calloc(arr->capacity, sizeof(char *));
    if (!replacement) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    for (size_t i = 0; i < arr->capacity; i++) {
        if (arr->data[i]) {
            free(arr->data[i]);
        }
    }
    free(arr->data);
    arr->data = replacement;
    arr->size = 0;
    arr->removed = 0;
    pthread_mutex_unlock(&arr->lock);
    array_adds(arr, new_data);
}

visible char *array_get_string(array *arr) {
    if (!arr) {
        warning(_("Invalid array detected.\n"));
        return NULL;
    }
    pthread_mutex_lock(&arr->lock);
    size_t tot_len = 0;
    size_t start = 0;
    while (start < arr->capacity) {
        if (arr->data[start] != NULL) {
            tot_len += strlen(arr->data[start]);
        }
        start++;
    }
    char *ret = calloc(tot_len + 1, sizeof(char));
    if (!ret) {
        pthread_mutex_unlock(&arr->lock);
        return NULL;
    }
    start = 0;
    while (start < arr->capacity) {
        if (arr->data[start] != NULL) {
            strcat(ret, arr->data[start]);
        }
        start++;
    }
    pthread_mutex_unlock(&arr->lock);
    return ret;
}

visible void array_adds(array *arr, char **value) {
    for (size_t i = 0; value[i]; i++) {
        array_add(arr, value[i]);
    }
}

visible void array_remove(array *arr, const char *item) {
    pthread_mutex_lock(&arr->lock);
    size_t start = 0;
    while (start < arr->capacity) {
        if (arr->data[start] != NULL && strcmp(arr->data[start], item) == 0) {
            free(arr->data[start]);
            arr->data[start] = NULL;
            arr->size -= 1;
            arr->removed += 1;
        }
        start++;
    }
    pthread_mutex_unlock(&arr->lock);
}

visible bool array_has(array *arr, const char *name) {
    pthread_mutex_lock(&arr->lock);
    size_t start = 0;
    size_t total = arr->size + arr->removed;
    if (total > arr->capacity) {
        total = arr->capacity;
    }
    while (start < total) {
        if (arr->data[start]) {
            if (strcmp(arr->data[start], name) == 0) {
                pthread_mutex_unlock(&arr->lock);
                return true;
            }
        }
        start++;
    }
    pthread_mutex_unlock(&arr->lock);
    return false;
}

visible void array_uniq(array *arr) {
    pthread_mutex_lock(&arr->lock);
    size_t start = 1;
    size_t i = 0;
    while (start < arr->size) {
        if (arr->data[start] == NULL) {
            start++;
            continue;
        }
        for (i = 0; i < start; i++) {
            if (arr->data[i] != NULL && strcmp(arr->data[i], arr->data[start]) == 0) {
                free(arr->data[start]);
                arr->data[start] = NULL;
                break;
            }
        }
        start++;
    }
    // Compact the array so remaining entries are contiguous
    size_t write = 0;
    for (size_t read = 0; read < arr->size; read++) {
        if (arr->data[read] != NULL) {
            if (write != read) {
                arr->data[write] = arr->data[read];
            }
            write++;
        }
    }
    for (size_t k = write; k < arr->size; k++) {
        arr->data[k] = NULL;
    }
    arr->size = write;
    arr->removed = 0;
    pthread_mutex_unlock(&arr->lock);
}

visible void array_pop(array *arr, size_t index) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    if (index >= arr->capacity) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    if (arr->data[index] != NULL) {
        free(arr->data[index]);
        arr->data[index] = NULL;
        if (arr->size > 0) {
            arr->size -= 1;
        }
        arr->removed += 1;
    }
    pthread_mutex_unlock(&arr->lock);
}

visible void array_insert(array *arr, const char *value, size_t index) {
    if (!arr || !value || index >= arr->capacity) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    char *copy = strdup(value);
    if (!copy) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    if (arr->data[index] == NULL) {
        arr->data[index] = copy;
        arr->size++;
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    size_t free_slot = arr->capacity;
    for (size_t start = index + 1; start < arr->capacity; start++) {
        if (arr->data[start] == NULL) {
            free_slot = start;
            break;
        }
    }
    if (free_slot == arr->capacity) {
        size_t new_capacity = arr->capacity + 1024;
        char **new_data = (char **) realloc(arr->data, new_capacity * sizeof(char *));
        if (!new_data) {
            free(copy);
            pthread_mutex_unlock(&arr->lock);
            return;
        }
        arr->data = new_data;
        free_slot = arr->capacity;
        for (size_t start = arr->capacity; start < new_capacity; start++) {
            arr->data[start] = NULL;
        }
        arr->capacity = new_capacity;
    }
    for (size_t pos = free_slot; pos > index; pos--) {
        arr->data[pos] = arr->data[pos - 1];
    }
    arr->data[index] = copy;
    arr->size++;
    pthread_mutex_unlock(&arr->lock);
}

visible void array_sort(array *arr) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    char **new_data = (char **) calloc(arr->capacity, sizeof(char *));
    if (!new_data) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    size_t total = arr->capacity;
    size_t count = 0;
    for (size_t start = 0; start < total; start++) {
        if (arr->data[start] == NULL) {
            continue;
        }
        new_data[count++] = arr->data[start];
    }
    csort(new_data, count);
    free(arr->data);
    arr->data = new_data;
    arr->size = count;
    arr->removed = 0;
    pthread_mutex_unlock(&arr->lock);
}

visible char **array_get(array *arr, size_t *len) {
    if (!arr) {
        return NULL;
    }

    pthread_mutex_lock(&arr->lock);

    // Count the actual number of live (non-NULL) entries
    size_t total = arr->size + arr->removed;
    if (total > arr->capacity) {
        total = arr->capacity;
    }
    size_t count = 0;
    for (size_t i = 0; i < total; i++) {
        if (arr->data[i] != NULL) {
            count++;
        }
    }

    // Allocate memory for the return array
    char **ret = calloc((count + 1), sizeof(char *));
    if (!ret) {
        pthread_mutex_unlock(&arr->lock);
        return NULL;  // Handle memory allocation failure
    }

    size_t ret_index = 0;  // Index for ret array
    for (size_t start = 0; start < total; start++) {
        if (arr->data[start] != NULL) {
            ret[ret_index] = strdup(arr->data[start]);
            debug("item: %s index: %ld len: %ld\n", ret[ret_index], ret_index, arr->size);
            if (!ret[ret_index]) {
                // Handle strdup failure
                // Free previously allocated strings in ret
                for (size_t i = 0; i < ret_index; i++) {
                    free(ret[i]);
                }
                free(ret);
                pthread_mutex_unlock(&arr->lock);
                return NULL;  // Return NULL on failure
            }
            ret_index++;
        }
    }
    // Set length if len is not NULL
    if (len) {
        *len = ret_index;
    }
    ret[ret_index] = NULL;
    pthread_mutex_unlock(&arr->lock);
    return ret;  // Caller is responsible for freeing this memory
}

visible size_t array_length(const array *arr) {
    if (!arr || arr->removed > arr->size) {
        return 0;
    }
    return arr->size - arr->removed;
}

visible void array_reverse(array *arr) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    if (arr->size <= 1) {
        pthread_mutex_unlock(&arr->lock);
        return;
    }
    size_t start = 0;
    size_t tot = arr->size + arr->removed;
    if (tot > arr->capacity) {
        tot = arr->capacity;
    }
    size_t end = tot;
    while (start + 1 < end) {
        end--;
        char *temp = arr->data[start];
        arr->data[start] = arr->data[end];
        arr->data[end] = temp;
        start++;
    }
    pthread_mutex_unlock(&arr->lock);
}

visible void array_unref(array *arr) {
    if (arr == NULL) {
        return;  // Nothing to free
    }

    // Free each string in the array
    for (size_t i = 0; i < arr->capacity; i++) {
        if (arr->data[i]) {
            free(arr->data[i]);  // Free each string
        }
    }

    // Free the array of strings itself
    free(arr->data);

    // Destroy the mutex if it was initialized
    pthread_mutex_destroy(&arr->lock);

    // Free the array structure
    free(arr);
}

visible void array_clear(array *arr) {
    if (arr == NULL) {
        return;  // Nothing to free
    }
    char **new_data = (char **) calloc(1024, sizeof(char *));
    if (!new_data) {
        return;
    }
    // Free each string in the array
    for (size_t i = 0; i < arr->capacity; i++) {
        if (arr->data[i]) {
            free(arr->data[i]);  // Free each string
        }
    }
    free(arr->data);
    arr->data = new_data;
    arr->size = 0;
    arr->capacity = 1024;
    arr->removed = 0;
}
