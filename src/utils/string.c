#ifndef _string
#define _string
#include <ctype.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <utils/array.h>
#include <utils/error.h>
#include <utils/string.h>

extern char *resource(const char *path);

visible char *readfile(const char *path) {
    // Avoid dereferencing a missing path in the resource handling below.
    if (!path) {
        return NULL;
    }
    if (strlen(path) > 2) {
        if (path[0] == ':' && path[1] == '/') {
            char *res = resource(path);
            return res ? strdup(res) : NULL;
        }
    }
    FILE *file = fopen(path, "r");
    if (!file) {
        perror("Failed to open file");
        char *msg = build_string("Failed to open file: %s\n", path ? path : "");
        error_add(msg);
        free(msg);
        return NULL;
    }

    fseek(file, 0, SEEK_END);
    long length = ftell(file);
    if (length < 0) {
        error_add("Failed to determine file size\n");
        goto readfile_err;
    }
    fseek(file, 0, SEEK_SET);

    char *data = calloc((size_t) length + 1, sizeof(char));
    if (!data) {
        goto readfile_err;
    }
    long read_items = fread(data, 1, length, file);
    if (read_items != length) {
        perror("Failed to read the complete file");
        char *msg = build_string("Failed to read file: %s\n", path ? path : "");
        error_add(msg);
        free(msg);
        free(data);
        goto readfile_err;
    }
    data[length] = '\0';
    fclose(file);
    return data;
readfile_err:
    fclose(file);
    return NULL;
}

visible long count_tab(const char *data) {
    int cnt = 0;
    while (*data == ' ') {
        cnt++;
        data++;
    }
    return cnt;
}

visible char *join(const char *f, char **array) {
    int i = 0;
    int len = 0;
    /* find output size */
    while (array[i]) {
        len += strlen(array[i]) + strlen(f);
        i++;
    }
    /* allocate memory */
    char *ret = calloc(len + 1, sizeof(char));
    if (!ret) {
        return NULL;
    }
    ret[0] = '\0';
    /* copy item len and reset value */
    int cnt = i;
    i = 0;
    /* copy items */
    size_t remaining = len;
    while (array[i]) {
        size_t item_len = strlen(array[i]);
        if (remaining < item_len) {
            len += item_len;
            void *tmp = realloc(ret, len);
            if (tmp) {
                ret = tmp;
            } else {
                free(ret);
                return NULL;
            }
        }
        strncat(ret, array[i], remaining);
        remaining -= item_len;
        if (i < cnt - 1) {
            size_t sep_len = strlen(f);
            if (remaining < sep_len) {
                len += sep_len;
                void *tmp = realloc(ret, len);
                if (tmp) {
                    ret = tmp;
                } else {
                    free(ret);
                    return NULL;
                }
            }
            strncat(ret, f, remaining);
            remaining -= sep_len;
        }
        i++;
    }
    return ret;
}

visible char *str_add(const char *str1, const char *str2) {
    char *ret = calloc((strlen(str1) + strlen(str2) + 1), sizeof(char));
    if (!ret) {
        return NULL;
    }
    snprintf(ret, strlen(str1) + strlen(str2) + 1, "%s%s", str1, str2);
    return ret;
}

visible char *trim(const char *content) {
    if (!content)
        return NULL;

    size_t n = count_tab(content);
    char *result = calloc(strlen(content) + 1, sizeof(char));
    if (!result)
        return NULL;

    size_t res_idx = 0;
    const char *line = content;

    while (*line) {
        const char *next_line = strchr(line, '\n');
        size_t line_len = next_line ? (size_t) (next_line - line) : strlen(line);

        // Only remove up to n leading spaces that actually exist on this line,
        // so short or blank lines are not overwritten from beyond line_len.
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

visible char *int_to_string(int num) {
    char *ret = calloc(20, sizeof(char));
    if (!ret)
        return NULL;
    snprintf(ret, 20, "%d", num);
    char *ret2 = strdup(ret);
    free(ret);
    return ret2;
}

/* Function to perform URL decoding */
visible char *url_decode(const char *input) {
    if (!input) {
        return NULL;
    }
    int cnt = 0;
    int i;
    for (i = 0; input[i] != '\0'; i++) {
        if (input[i] == '%' && input[i + 1] && input[i + 2] &&
            isHexDigit(input[i + 1]) && isHexDigit(input[i + 2])) {
            i += 2;
        }
        cnt++;
    }

    char *output = (char *) calloc((size_t) cnt + 1, sizeof(char));
    if (output == NULL) {
        return NULL;
    }

    int j = 0;
    for (i = 0; input[i] != '\0'; i++) {
        if (input[i] == '%' && input[i + 1] && input[i + 2] &&
            isHexDigit(input[i + 1]) && isHexDigit(input[i + 2])) {
            const char hex[3] = { input[i + 1], input[i + 2], '\0' };
            output[j++] = (char) strtol(hex, NULL, 16);
            i += 2;
        } else {
            output[j++] = input[i];
        }
    }
    output[j] = '\0';
    return output;
}

/* Function to perform URL encoding */
visible char *url_encode(const char *input) {
    if (!input) {
        return NULL;
    }
    int cnt = 0;
    int i;
    for (i = 0; input[i] != '\0'; i++) {
        if (!isalnum_c(input[i])) {
            cnt += 3;
        } else {
            cnt++;
        }
    }

    char *output = (char *) calloc((size_t) cnt + 1, sizeof(char));
    if (output == NULL) {
        return NULL;
    }

    int j = 0;
    for (i = 0; input[i] != '\0'; i++) {
        if (isalnum_c(input[i])) {
            output[j++] = input[i];
        } else {
            snprintf(output + j, 4, "%%%02X", (unsigned char) input[i]);
            j += 3;
        }
    }
    output[j] = '\0';
    return output;
}

visible char *build_string(char *format, ...) {
    va_list args;
    va_start(args, format);

    /* Determine the size needed for the string */
    int size = vsnprintf(NULL, 0, format, args) + 1;
    va_end(args);

    /* Allocate memory for the string */
    char *result = (char *) calloc(1, size);
    if (result == NULL) {
        return NULL;
    }

    /* Format the string */
    va_start(args, format);
    vsnprintf(result, size, format, args);
    va_end(args);

    return result;
}

visible char *str_replace(const char *str, const char *oldSub, const char *newSub) {
    if (!str || !oldSub || !newSub) {
        return NULL;
    }
    if (strlen(oldSub) == 0) {
        return strdup(str);
    }
    // Calculate lengths
    size_t strLen = strlen(str);
    size_t oldSubLen = strlen(oldSub);
    size_t newSubLen = strlen(newSub);

    // Count occurrences of oldSub in str
    int count = 0;
    const char *temp = str;
    while ((temp = strstr(temp, oldSub)) != NULL) {
        count++;
        temp += oldSubLen;  // Move past the last found occurrence
    }

    // Allocate memory for the new string
    size_t removed_len = (size_t) count * oldSubLen;
    size_t newStrLen = (removed_len <= strLen ? strLen - removed_len : 0) + (size_t) count * newSubLen;
    char *newStr = (char *) calloc(1, newStrLen + 1);  // +1 for the null terminator
    if (!newStr) {
        return NULL;  // Memory allocation failed
    }

    // Replace occurrences
    char *pos = newStr;
    while (*str) {
        if (strstr(str, oldSub) == str) {
            // Found oldSub, replace it
            strcpy(pos, newSub);
            pos += newSubLen;
            str += oldSubLen;
        } else {
            // Copy the current character
            *pos++ = *str++;
        }
    }
    *pos = '\0';  // Null-terminate the new string

    return newStr;
}

visible char **split(const char *data, const char *f) {
    // Reject missing input or delimiter to avoid NULL dereferences.
    if (!data || !f) {
        return NULL;
    }
    if (strlen(data) == 0) {
        char **ret = calloc(1, sizeof(char *));
        return ret;
    }
    array *a = array_new();
    size_t cur = 0;
    size_t i = 0;
    size_t s = strlen(f);
    for (i = 0; data[i]; i++) {
        if (s > 0 && strncmp(data + i, f, s) == 0) {
            size_t wlen = i - cur;
            char *word = calloc(wlen + 1, sizeof(char));
            if (word) {
                memcpy(word, &data[cur], wlen);
                array_add(a, word);
                free(word);
            }
            cur = i + s;
            i += s - 1;
        }
    }
    size_t wlen = i - cur;
    char *word = calloc(wlen + 1, sizeof(char));
    if (word) {
        memcpy(word, &data[cur], wlen);
        array_add(a, word);
        free(word);
    }
    char **ret = array_get(a, NULL);
    array_unref(a);
    return ret;
}

visible char *strip(const char *str) {
    if (str == NULL) {
        return NULL;  // Handle NULL input
    }

    // Trim leading whitespace
    const char *src = str;
    while (isspace((unsigned char) *src)) {
        src++;
    }

    size_t src_len = strlen(src);
    if (src_len == 0) {
        return strdup("");
    }

    // Trim trailing whitespace
    const char *end = src + src_len - 1;
    while (end > src && isspace((unsigned char) *end)) {
        end--;
    }

    // Calculate the length of the trimmed string
    size_t length = (size_t) (end - src) + 1;

    // Allocate memory for the new string
    char *trimmed = (char *) calloc(1, length + 1);
    if (trimmed == NULL) {
        return NULL;  // Handle memory allocation failure
    }

    // Copy the trimmed string and null-terminate it
    strncpy(trimmed, src, length);
    trimmed[length] = '\0';
    debug("%s len:%d removed:%d\n", trimmed, length, strlen(str) - length);

    return trimmed;
}

static char alphabet[] = "0123456789abcdef";
visible char *generate_uuid() {
    char *ret = calloc(37, sizeof(char));
    if (!ret) {
        return NULL;
    }
    // Prefer the OS CSPRNG for UUIDs, falling back to rand() only if it is
    // unavailable.
    unsigned char bytes[16];
    int fd = open("/dev/urandom", O_RDONLY);
    bool ok = false;
    if (fd >= 0) {
        size_t got = 0;
        while (got < sizeof(bytes)) {
            ssize_t n = read(fd, bytes + got, sizeof(bytes) - got);
            if (n <= 0) {
                break;
            }
            got += (size_t) n;
        }
        close(fd);
        ok = got == sizeof(bytes);
    }
    if (!ok) {
        for (size_t i = 0; i < sizeof(bytes); i++) {
            bytes[i] = (unsigned char) (rand() & 0xff);
        }
    }
    // Set the UUID version (4) and variant bits per RFC 4122.
    bytes[6] = (unsigned char) ((bytes[6] & 0x0f) | 0x40);
    bytes[8] = (unsigned char) ((bytes[8] & 0x3f) | 0x80);
    size_t j = 0;
    // Render as lowercase hex with hyphens after bytes 4, 6, 8, and 10.
    for (size_t i = 0; i < sizeof(bytes); i++) {
        if (i == 4 || i == 6 || i == 8 || i == 10) {
            ret[j++] = '-';
        }
        ret[j++] = alphabet[bytes[i] >> 4];
        ret[j++] = alphabet[bytes[i] & 0x0f];
    }
    return ret;
}

#endif
