#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/array.h>
#include <utils/string.h>

#define MAX_LINE_LENGTH 1024

static bool yaml_line_is_comment(const char *line) {
    if (!line) {
        return false;
    }
    while (*line == ' ' || *line == '\t') {
        line++;
    }
    return *line == '#';
}

// Remove the common leading-space indentation of a YAML block. This is an
// internal helper; the public trim() function trims surrounding whitespace.
static char *yaml_dedent(const char *content) {
    if (!content) {
        return NULL;
    }
    size_t n = 0;
    while (content[n] == ' ') {
        n++;
    }
    char *result = calloc(strlen(content) + 1, sizeof(char));
    if (!result) {
        return NULL;
    }
    size_t res_idx = 0;
    const char *line = content;
    while (*line) {
        const char *next_line = strchr(line, '\n');
        size_t line_len = next_line ? (size_t) (next_line - line) : strlen(line);
        size_t cut = 0;
        while (cut < n && cut < line_len && line[cut] == ' ') {
            cut++;
        }
        if (line_len > cut) {
            memcpy(result + res_idx, line + cut, line_len - cut);
            res_idx += line_len - cut;
        }
        if (next_line) {
            result[res_idx++] = '\n';
            line = next_line + 1;
        } else {
            break;
        }
    }
    result[res_idx] = '\0';
    return result;
}

visible bool yaml_has_area(const char *data, const char *path) {
    debug("%s\n", path);
    if (!data || !path) {
        return false;
    }
    char line[MAX_LINE_LENGTH];
    FILE *stream = fmemopen((void *) data, strlen(data), "r");
    if (!stream) {
        return false;
    }
    while (fgets(line, sizeof(line), stream)) {
        if (strncmp(line, path, strlen(path)) == 0 && line[strlen(path)] == ':') {
            fclose(stream);
            return true;
        }
    }
    fclose(stream);
    return false;
}

visible char *yaml_get_area(const char *data, const char *path) {
    debug("%s\n", path);
    if (!data || !path) {
        return NULL;
    }
    char line[MAX_LINE_LENGTH];
    bool in_area = false;
    bool found = false;
    size_t area_data_size = strlen(data) + 1;
    char *area_data = calloc(area_data_size, sizeof(char));
    if (!area_data) {
        return NULL;
    }

    FILE *stream = fmemopen((void *) data, strlen(data), "r");
    if (!stream) {
        free(area_data);
        return NULL;  // Check for stream creation failure
    }

    size_t current_length = 0;  // Track the current length of area_data

    while (fgets(line, sizeof(line), stream)) {
        if (yaml_line_is_comment(line)) {
            continue;
        }
        if (line[0] != ' ' && strstr(line, ":")) {
            if (in_area) {
                break;  // Exit if we reach a new area
            }
            if (strncmp(line, path, strlen(path)) == 0 && line[strlen(path)] == ':') {
                in_area = true;
                found = true;
                continue;
            }
        }
        if (in_area) {
            if (current_length == 0) {
                const char *content = line;
                while (*content == ' ' || *content == '\t' ||
                       *content == '\r' || *content == '\n') {
                    content++;
                }
                if (*content == '\0') {
                    continue;
                }
            }
            size_t line_length = strlen(line);
            // Ensure there's enough space in area_data
            if (current_length + line_length < area_data_size) {
                memcpy(area_data + current_length, line, line_length);
                current_length += line_length;
                area_data[current_length] = '\0';  // Null-terminate the string
            }
        }
    }
    fclose(stream);

    // Missing areas return NULL; existing areas are dedented.
    if (!found) {
        free(area_data);
        return NULL;
    }
    char *area = yaml_dedent(area_data);
    free(area_data);
    return area;
}

visible char *yaml_get_value(const char *data, const char *name) {
    debug("%s\n", name);
    if (!data || !name) {
        return NULL;
    }
    char line[MAX_LINE_LENGTH];
    bool in_value = false;
    char value[MAX_LINE_LENGTH];

    value[0] = '\0';

    FILE *stream = fmemopen((void *) data, strlen(data), "r");
    if (!stream) {
        return NULL;
    }
    while (fgets(line, sizeof(line), stream)) {
        if (strncmp(line, name, strlen(name)) == 0 && line[strlen(name)] == ':') {
            snprintf(value, sizeof(value), "%s", line + strlen(name) + 1);
            value[strcspn(value, "\n")] = 0;  // Remove newline
            in_value = true;
            break;
        }
    }
    fclose(stream);
    char *ret = in_value ? strip(value) : NULL;
    // Missing keys return NULL so callers can distinguish them from empty values.
    if (!ret) {
        return NULL;
    }
    // Strip YAML comments outside quoted text while preserving literal '#' characters.
    char quote = 0;
    for (size_t i = 0; ret[i]; i++) {
        if (quote) {
            if (ret[i] == '\\' && ret[i + 1]) {
                i++;
            } else if (ret[i] == quote) {
                quote = 0;
            }
            continue;
        }
        if (ret[i] == '"' || ret[i] == '\'') {
            quote = ret[i];
        } else if (ret[i] == '#' &&
                   (i == 0 || ret[i - 1] == ' ' || ret[i - 1] == '\t')) {
            ret[i] = '\0';
            break;
        }
    }
    // Remove trailing whitespace left behind after comment removal.
    size_t len = strlen(ret);
    while (len > 0 && (ret[len - 1] == ' ' || ret[len - 1] == '\t')) {
        ret[--len] = '\0';
    }
    // Unquote a scalar surrounded by matching single or double quotes.
    if (len >= 2 &&
        ((ret[0] == '"' && ret[len - 1] == '"') ||
         (ret[0] == '\'' && ret[len - 1] == '\''))) {
        memmove(ret, ret + 1, len - 2);
        ret[len - 2] = '\0';
    }
    return ret;
}

static char **yaml_parse_inline_array(const char *value, int *count) {
    array *a = array_new();
    if (!a) {
        return NULL;
    }
    char *copy = strdup(value);
    if (!copy) {
        array_unref(a);
        return NULL;
    }
    char *start = copy;
    while (*start == ' ' || *start == '\t') {
        start++;
    }
    if (*start == '[') {
        start++;
    }
    size_t len = strlen(start);
    while (len > 0) {
        char last = start[len - 1];
        if (last == ']' || last == ' ' || last == '\t' ||
            last == '\r' || last == '\n') {
            start[--len] = '\0';
        } else {
            break;
        }
    }
    char *save = NULL;
    for (char *item = strtok_r(start, ",", &save); item;
         item = strtok_r(NULL, ",", &save)) {
        char *tmp = strip(item);
        if (tmp && tmp[0] != '\0') {
            array_add(a, tmp);
        }
        free(tmp);
    }
    free(copy);
    size_t array_len = 0;
    char **ret = array_get(a, &array_len);
    if (count) {
        *count = (int) array_len;
    }
    array_unref(a);
    return ret;
}

visible char **yaml_get_array(const char *data, const char *name, int *count) {
    debug("%s\n", name);
    if (count) {
        *count = 0;
    }
    if (!data || !name) {
        return NULL;
    }
    char *inline_value = yaml_get_value(data, name);
    if (inline_value) {
        const char *content = inline_value;
        while (*content == ' ' || *content == '\t') {
            content++;
        }
        if (*content == '[') {
            char **ret = yaml_parse_inline_array(inline_value, count);
            free(inline_value);
            return ret;
        }
        free(inline_value);
    }
    char line[MAX_LINE_LENGTH];
    array *a = array_new();
    if (!a) {
        return NULL;
    }

    char *area_data = yaml_get_area(data, name);
    if (!area_data) {
        array_unref(a);
        return NULL;
    }
    FILE *stream = fmemopen(area_data, strlen(area_data), "r");
    if (!stream) {
        free(area_data);
        array_unref(a);
        return NULL;
    }
    while (fgets(line, sizeof(line), stream)) {
        if (line[0] == '-') {
            const char *item = line + 1;
            if (*item == ' ') {
                item++;
            }
            char *tmp = strip(item);
            if (tmp) {
                array_add(a, tmp);
                free(tmp);
            }
        }
    }
    fclose(stream);
    free(area_data);
    size_t len;
    char **ret = array_get(a, &len);
    if (count) {
        *count = len;
    }
    array_unref(a);
    return ret;
}

// Function to get the area list
visible char **yaml_get_area_list(const char *fdata, const char *path, int *area_count) {
    debug("%s\n", path);
    if (area_count) {
        *area_count = 0;
    }
    if (!fdata || !path || !area_count) {
        return NULL;
    }
    int max = 32;
    char **ret = calloc((size_t) max, sizeof(char *));
    if (!ret) {
        return NULL;
    }

    array *area = array_new();
    if (!area) {
        free(ret);
        return NULL;
    }
    char line[MAX_LINE_LENGTH];
    bool e = false;

    FILE *stream = fmemopen((void *) fdata, strlen(fdata), "r");
    if (!stream) {
        array_unref(area);
        free(ret);
        return NULL;
    }
    while (fgets(line, sizeof(line), stream)) {
        size_t line_len = strlen(line);
        while (line_len > 0 && line[line_len - 1] == '\n') {
            line[--line_len] = '\0';
        }
        if (e) {
            if (strlen(line) == 0) {
                continue;
            }
            if (line[0] != ' ') {
                // Flush memory to array
                // Check if we need to resize the array
                if (*area_count >= max) {
                    max += 32;  // Increase size by 32
                    char **tmp = realloc(ret, (size_t) max * sizeof(char *));
                    if (!tmp) {
                        print(_("Memory allocation failed.\n"));
                        // Release already collected areas before returning.
                        for (int k = 0; k < *area_count; k++) {
                            free(ret[k]);
                        }
                        free(ret);
                        array_unref(area);
                        fclose(stream);
                        return NULL;
                    }
                    ret = tmp;
                }
                // trim() allocates a new string, so release the raw array value.
                char *raw_area = array_get_string(area);
                ret[*area_count] = yaml_dedent(raw_area);
                free(raw_area);
                (*area_count)++;
                array_clear(area);
                const char *name = strtok(line, ":");
                e = (strcmp(name, path) == 0);
                continue;
            } else if (strlen(line) > 0) {
                array_add(area, line);
                array_add(area, "\n");
            }
        } else {
            if (line[0] == ' ' || !strstr(line, ":")) {
                continue;
            }
            const char *name = strtok(line, ":");
            e = (strcmp(name, path) == 0);
            continue;
        }
    }

    fclose(stream);
    // Flush memory for last item
    if (e) {
        // Check if we need to resize the array
        if (*area_count >= max) {
            max += 32;  // Increase size by 32
            char **tmp = realloc(ret, (size_t) max * sizeof(char *));
            if (!tmp) {
                print(_("Memory allocation failed.\n"));
                // Release already collected areas before returning.
                for (int k = 0; k < *area_count; k++) {
                    free(ret[k]);
                }
                free(ret);
                array_unref(area);
                return NULL;
            }
            ret = tmp;
        }
        // trim() allocates a new string, so release the raw array value.
        char *raw_area = array_get_string(area);
        ret[*area_count] = yaml_dedent(raw_area);
        free(raw_area);
        (*area_count)++;
    }
    array_unref(area);

    return ret;
}
