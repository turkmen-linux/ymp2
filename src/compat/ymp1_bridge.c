#include <config.h>
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <core/interpreter.h>
#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <data/build.h>
#include <data/dependency.h>
#include <data/package.h>
#include <data/quarantine.h>
#include <data/repository.h>
#include <utils/archive.h>
#include <utils/array.h>
#include <utils/color.h>
#include <utils/debian.h>
#include <utils/error.h>
#include <utils/fetcher.h>
#include <utils/file.h>
#include <utils/gpg.h>
#include <utils/hash.h>
#include <utils/process.h>
#include <utils/string.h>
#include <utils/yaml.h>

#include "ymp1_bridge.h"

extern Ymp *global;

static void ensure_global(void) {
    if (!global) {
        global = ymp_init();
    }
}

void ymp1b_init(void) {
    ensure_global();
    if (!global) {
        return;
    }
}

void ymp1b_parse_args(char **args, int len) {
    ensure_global();
    if (!args || !global) {
        return;
    }
    int count = len;
    if (count <= 0) {
        return;
    }
    char **copy = calloc((size_t) count + 1, sizeof(char *));
    if (!copy) {
        return;
    }
    for (int i = 0; i < count; i++) {
        copy[i] = args[i];
    }
    parse_args(copy, false);
    for (int i = 0; i <= count; i++) {
        args[i] = copy[i];
    }
    free(copy);
}

char *ymp1b_get_value(const char *name) {
    ensure_global();
    return global ? get_value(name) : "";
}

void ymp1b_set_value(const char *name, const char *value, bool readonly) {
    ensure_global();
    if (!global || !name) {
        return;
    }
    if (readonly) {
        variable_set_value_read_only(global->variables, name, value ? value : "");
    } else {
        variable_set_value(global->variables, name, value ? value : "");
    }
}

char **ymp1b_get_variable_names(int *len) {
    ensure_global();
    if (len) {
        *len = 0;
    }
    if (!global) {
        return NULL;
    }
    char **names = variable_get_names(global->variables);
    if (names && len) {
        int count = 0;
        while (names[count]) {
            count++;
        }
        *len = count;
    }
    return names;
}

static void setup_logger(void) {
    if (!global) {
        return;
    }
    bool quiet = get_bool("quiet");
    color_set_enabled(!get_bool("no-color"));
    logger_set_status(PRINT, !quiet);
    logger_set_status(DEBUG, get_bool("debug") && !quiet);
    logger_set_status(INFO, get_bool("verbose") && !quiet);
    logger_set_status(WARNING, !quiet && !get_bool("ignore-warning"));
    logger_set_status(ERROR, true);
}

int ymp1b_run_operation(const char *name, char **args) {
    ensure_global();
    if (!global || !name) {
        return 1;
    }
    setup_logger();
    return operation_main(global->manager, name, args);
}

bool ymp1b_has_error(void) {
    ensure_global();
    return global ? has_error() : false;
}

void ymp1b_error_add(const char *message) {
    ensure_global();
    if (global) {
        error_add(message);
    }
}

void ymp1b_error(int status) {
    ensure_global();
    if (global) {
        error(status);
    }
}

int ymp1b_run_script(const char *data) {
    ensure_global();
    setup_logger();
    return run_script(data);
}

void ymp1b_quarantine_reset(void) {
    ensure_global();
    quarantine_reset();
}

bool ymp1b_quarantine_validate(void) {
    ensure_global();
    return quarantine_validate();
}

char *ymp1b_which(const char *cmd) {
    if (!cmd) {
        return NULL;
    }
    return which((char *) cmd);
}

int ymp1b_run_args(char **args, bool silent) {
    if (!args) {
        return 1;
    }
    if (silent) {
        return run_args_silent(args);
    }
    return run_args(args);
}

char *ymp1b_getoutput(const char *command) {
    if (!command) {
        return NULL;
    }
    FILE *fp = popen(command, "r");
    if (!fp) {
        return NULL;
    }
    size_t cap = 256;
    size_t len = 0;
    char *out = calloc(cap, sizeof(char));
    if (!out) {
        pclose(fp);
        return NULL;
    }
    char buf[256];
    while (fgets(buf, sizeof(buf), fp)) {
        size_t chunk = strlen(buf);
        if (len + chunk + 1 > cap) {
            while (len + chunk + 1 > cap) {
                cap *= 2;
            }
            char *tmp = realloc(out, cap);
            if (!tmp) {
                free(out);
                pclose(fp);
                return NULL;
            }
            out = tmp;
        }
        memcpy(out + len, buf, chunk + 1);
        len += chunk;
    }
    pclose(fp);
    while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r')) {
        out[--len] = '\0';
    }
    return out;
}

int ymp1b_single_instance(void) {
    single_instance();
    return 0;
}

void ymp1b_load_plugin(const char *path) {
    ensure_global();
#ifdef PLUGIN_SUPPORT
    if (global && path) {
        load_plugin(global, path);
    }
#else
    (void) path;
#endif
}

char *ymp1b_replace(const char *data, const char *from, const char *to) {
    return str_replace((char *) data, from, to);
}

char *ymp1b_read_resource(const char *path) {
    if (!path) {
        return strdup("");
    }
    char *data = readfile(path);
    return data ? data : strdup("");
}

char *ymp1b_readfile_raw(const char *path) {
    if (!path || !isfile(path)) {
        return strdup("");
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return strdup("");
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return strdup("");
    }
    long length = ftell(fp);
    if (length < 0) {
        fclose(fp);
        return strdup("");
    }
    rewind(fp);
    char *data = calloc((size_t) length + 1, sizeof(char));
    if (!data) {
        fclose(fp);
        return strdup("");
    }
    size_t got = fread(data, 1, (size_t) length, fp);
    fclose(fp);
    data[got] = '\0';
    return data;
}

typedef struct LegacyFileCache {
    char *name;
    char *value;
    struct LegacyFileCache *next;
} LegacyFileCache;

static LegacyFileCache *legacy_file_cache = NULL;

char *ymp1b_readfile_cached(const char *path) {
    if (!path) {
        return strdup("");
    }
    for (LegacyFileCache *it = legacy_file_cache; it; it = it->next) {
        if (strcmp(it->name, path) == 0) {
            return strdup(it->value ? it->value : "");
        }
    }
    char *value = ymp1b_readfile_raw(path);
    if (!value) {
        value = strdup("");
    }
    LegacyFileCache *entry = calloc(1, sizeof(LegacyFileCache));
    if (entry) {
        entry->name = strdup(path);
        entry->value = strdup(value ? value : "");
        entry->next = legacy_file_cache;
        legacy_file_cache = entry;
    }
    return value ? value : strdup("");
}

void ymp1b_file_cache_reset(void) {
    LegacyFileCache *it = legacy_file_cache;
    while (it) {
        LegacyFileCache *next = it->next;
        free(it->name);
        free(it->value);
        free(it);
        it = next;
    }
    legacy_file_cache = NULL;
}

char *ymp1b_readfile(const char *path) {
    if (!path || !isfile(path)) {
        return strdup("");
    }
    char *raw = ymp1b_readfile_raw(path);
    if (!raw || raw[0] == '\0') {
        free(raw);
        return strdup("");
    }
    array *out = array_new();
    if (!out) {
        free(raw);
        return strdup("");
    }
    const char *p = raw;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t) (nl - p) : strlen(p);
        if (len > 0) {
            char *line = calloc(len + 1, sizeof(char));
            if (line) {
                memcpy(line, p, len);
                char *hash = strchr(line, '#');
                if (hash) {
                    const char *start = line;
                    while (*start == ' ' || *start == '\t' || *start == '\r') {
                        start++;
                    }
                    if (*start != '#') {
                        *hash = '\0';
                        char *stripped = strip(line);
                        if (stripped && stripped[0] != '\0') {
                            size_t llen = strlen(line);
                            char *entry = calloc(llen + 2, sizeof(char));
                            if (entry) {
                                memcpy(entry, line, llen);
                                entry[llen] = '\n';
                                array_add(out, entry);
                                free(entry);
                            }
                        }
                        free(stripped);
                    }
                } else {
                    size_t llen = strlen(line);
                    char *entry = calloc(llen + 2, sizeof(char));
                    if (entry) {
                        memcpy(entry, line, llen);
                        entry[llen] = '\n';
                        array_add(out, entry);
                        free(entry);
                    }
                }
                free(line);
            }
        }
        if (!nl) {
            break;
        }
        p = nl + 1;
    }
    free(raw);
    char *ret = array_get_string(out);
    array_unref(out);
    return ret ? ret : strdup("");
}

void ymp1b_writefile(const char *path, const char *data) {
    writefile(path, data);
}

void ymp1b_log(int type, const char *message) {
    print_fn(NULL, NULL, 0, type, "%s", message ? message : "");
}

/* ymp1 YAML parser compatibility semantics. */
static void legacy_yaml_free_list(char **list, size_t count) {
    if (!list) {
        return;
    }
    for (size_t i = 0; i < count; i++) {
        free(list[i]);
    }
    free(list);
}

static char **legacy_yaml_split_lines(const char *data, size_t *count) {
    if (count) {
        *count = 0;
    }
    array *a = array_new();
    if (!a) {
        return calloc(1, sizeof(char *));
    }
    if (data) {
        const char *p = data;
        while (*p) {
            const char *nl = strchr(p, '\n');
            size_t len = nl ? (size_t) (nl - p) : strlen(p);
            if (len > 0) {
                char *line = calloc(len + 1, sizeof(char));
                if (line) {
                    memcpy(line, p, len);
                    array_add(a, line);
                    free(line);
                }
            }
            if (!nl) {
                break;
            }
            p = nl + 1;
        }
    }
    size_t n = 0;
    char **ret = array_get(a, &n);
    array_unref(a);
    if (!ret) {
        ret = calloc(1, sizeof(char *));
        n = 0;
    }
    if (count) {
        *count = n;
    }
    return ret;
}

static void legacy_yaml_append(char **buf, size_t *len, size_t *cap,
                               const char *text, size_t text_len) {
    if (!buf || !text) {
        return;
    }
    if (*len + text_len + 1 > *cap) {
        size_t next = *cap ? *cap : 64;
        while (next < *len + text_len + 1) {
            next *= 2;
        }
        char *tmp = realloc(*buf, next);
        if (!tmp) {
            return;
        }
        *buf = tmp;
        *cap = next;
    }
    memcpy(*buf + *len, text, text_len);
    *len += text_len;
    (*buf)[*len] = '\0';
}

static void legacy_yaml_append_line(char **buf, size_t *len, size_t *cap,
                                    const char *line) {
    legacy_yaml_append(buf, len, cap, line, strlen(line));
    legacy_yaml_append(buf, len, cap, "\n", 1);
}

static char *legacy_trim_upstream(const char *data) {
    if (!data) {
        return strdup("");
    }
    size_t len = strlen(data);
    char *str = calloc(len + 1, sizeof(char));
    if (!str) {
        return NULL;
    }
    memcpy(str, data, len + 1);
    size_t cnt = 0;
    while (data[cnt] == ' ') {
        cnt++;
    }
    long j = (long) cnt - 1;
    size_t limit = len;
    for (size_t i = 0; i < limit; i++) {
        j++;
        if (j >= (long) len || str[i] == '\0') {
            str[i] = '\0';
            break;
        }
        str[i] = data[j];
        if (str[i] == '\n') {
            j += (long) cnt;
        }
    }
    return str;
}

static char *legacy_yaml_dedent(const char *data) {
    if (!data) {
        return strdup("");
    }
    char *ret = legacy_trim_upstream(data);
    return ret ? ret : strdup("");
}

static char *legacy_yaml_strip_dup(const char *data, size_t len) {
    if (!data) {
        return strdup("");
    }
    size_t start = 0;
    size_t end = len;
    while (start < end && isspace((unsigned char) data[start])) {
        start++;
    }
    while (end > start && isspace((unsigned char) data[end - 1])) {
        end--;
    }
    char *ret = calloc(end - start + 1, sizeof(char));
    if (!ret) {
        return NULL;
    }
    if (end > start) {
        memcpy(ret, data + start, end - start);
    }
    return ret;
}

static bool legacy_yaml_startswith(const char *data, const char *prefix) {
    if (!data || !prefix) {
        return false;
    }
    size_t plen = strlen(prefix);
    return strncmp(data, prefix, plen) == 0;
}

static bool legacy_yaml_endswith(const char *data, const char *suffix) {
    if (!data || !suffix) {
        return false;
    }
    size_t dlen = strlen(data);
    size_t slen = strlen(suffix);
    if (dlen < slen) {
        return false;
    }
    return strcmp(data + dlen - slen, suffix) == 0;
}

static bool legacy_yaml_blank(const char *line) {
    if (!line) {
        return true;
    }
    while (*line) {
        if (!isspace((unsigned char) *line)) {
            return false;
        }
        line++;
    }
    return true;
}

static char *legacy_yaml_get_area_single(const char *fdata, const char *path) {
    if (!fdata || !*fdata || !path) {
        return strdup("");
    }
    size_t count = 0;
    char **lines = legacy_yaml_split_lines(fdata, &count);
    char *buf = NULL;
    size_t len = 0;
    size_t cap = 0;
    char *target = build_string("%s:", path);
    bool e = false;
    char *ret = NULL;
    for (size_t i = 0; i < count; i++) {
        const char *line = lines[i];
        if (line[0] != ' ') {
            if (e) {
                ret = legacy_yaml_dedent(buf ? buf : "");
                break;
            }
            if (target && strcmp(line, target) == 0) {
                e = true;
                continue;
            }
        }
        if (e) {
            legacy_yaml_append_line(&buf, &len, &cap, line);
        }
    }
    if (!ret) {
        ret = legacy_yaml_dedent(buf ? buf : "");
    }
    free(target);
    free(buf);
    legacy_yaml_free_list(lines, count);
    return ret;
}

bool ymp1b_yaml_has_area(const char *data, const char *path) {
    if (!data || !path) {
        return false;
    }
    size_t count = 0;
    char **lines = legacy_yaml_split_lines(data, &count);
    char *prefix = build_string("%s:", path);
    bool found = false;
    for (size_t i = 0; i < count; i++) {
        if (prefix && legacy_yaml_startswith(lines[i], prefix)) {
            found = true;
            break;
        }
    }
    free(prefix);
    legacy_yaml_free_list(lines, count);
    return found;
}

char *ymp1b_yaml_get_area(const char *data, const char *path) {
    if (!data || !*data) {
        return strdup("");
    }
    if (!path || !*path) {
        return strdup(data);
    }
    char *tmp = strdup(data);
    if (!tmp) {
        return strdup("");
    }
    const char *start = path;
    while (true) {
        const char *dot = strchr(start, '.');
        size_t token_len = dot ? (size_t) (dot - start) : strlen(start);
        if (token_len > 0) {
            char *token = calloc(token_len + 1, sizeof(char));
            if (token) {
                memcpy(token, start, token_len);
                char *next = legacy_yaml_get_area_single(tmp, token);
                free(token);
                free(tmp);
                tmp = next ? next : strdup("");
            }
        }
        if (!dot) {
            break;
        }
        start = dot + 1;
    }
    return tmp;
}

char *ymp1b_yaml_get_value(const char *data, const char *name) {
    if (!data || !*data || !name) {
        return strdup("");
    }
    size_t count = 0;
    char **lines = legacy_yaml_split_lines(data, &count);
    size_t name_len = strlen(name);
    char *prefix = build_string("%s:", name);
    char *buf = NULL;
    size_t len = 0;
    size_t cap = 0;
    bool e = false;
    char *ret = NULL;
    for (size_t i = 0; i < count; i++) {
        const char *line = lines[i];
        size_t line_len = strlen(line);
        if (line_len < name_len + 1) {
            continue;
        }
        if (e) {
            if (line[0] == ' ') {
                legacy_yaml_append_line(&buf, &len, &cap, line);
                continue;
            }
            ret = legacy_yaml_dedent(buf ? buf : "");
            break;
        }
        if (prefix && legacy_yaml_startswith(line, prefix)) {
            if (legacy_yaml_endswith(line, "|")) {
                e = true;
                continue;
            }
            ret = legacy_yaml_strip_dup(line + name_len + 1,
                                        line_len - name_len - 1);
            break;
        }
    }
    if (!ret) {
        ret = legacy_yaml_dedent(buf ? buf : "");
    }
    free(prefix);
    free(buf);
    legacy_yaml_free_list(lines, count);
    return ret ? ret : strdup("");
}

static char **legacy_yaml_list_finish(array *a, int *count) {
    size_t n = 0;
    char **ret = array_get(a, &n);
    array_unref(a);
    if (!ret) {
        ret = calloc(1, sizeof(char *));
        n = 0;
    }
    if (count) {
        *count = (int) n;
    }
    return ret;
}

char **ymp1b_yaml_get_array(const char *data, const char *name, int *count) {
    if (count) {
        *count = 0;
    }
    array *a = array_new();
    if (!a) {
        return calloc(1, sizeof(char *));
    }
    if (!data || !*data || !name) {
        return legacy_yaml_list_finish(a, count);
    }
    char *area = ymp1b_yaml_get_area(data, name);
    if (area && *area) {
        size_t line_count = 0;
        char **lines = legacy_yaml_split_lines(area, &line_count);
        for (size_t i = 0; i < line_count; i++) {
            const char *line = lines[i];
            if (legacy_yaml_startswith(line, "- ")) {
                char *item = legacy_yaml_strip_dup(line + 1, strlen(line) - 1);
                if (item) {
                    array_add(a, item);
                    free(item);
                }
            }
        }
        legacy_yaml_free_list(lines, line_count);
    }
    free(area);
    return legacy_yaml_list_finish(a, count);
}

char **ymp1b_yaml_get_area_list(const char *data, const char *path, int *count) {
    if (count) {
        *count = 0;
    }
    array *a = array_new();
    if (!a) {
        return calloc(1, sizeof(char *));
    }
    if (!data || !*data) {
        return legacy_yaml_list_finish(a, count);
    }
    size_t line_count = 0;
    char **lines = legacy_yaml_split_lines(data, &line_count);
    char *buf = NULL;
    size_t len = 0;
    size_t cap = 0;
    bool e = false;
    for (size_t i = 0; i < line_count; i++) {
        const char *line = lines[i];
        if (line[0] != ' ' && strchr(line, ':') != NULL) {
            const char *colon = strchr(line, ':');
            size_t name_len = (size_t) (colon - line);
            char *name = calloc(name_len + 1, sizeof(char));
            if (name) {
                memcpy(name, line, name_len);
            }
            if (buf && len > 0) {
                char *item = legacy_yaml_dedent(buf);
                if (item) {
                    array_add(a, item);
                    free(item);
                }
            }
            free(buf);
            buf = NULL;
            len = 0;
            cap = 0;
            e = path && name && strcmp(name, path) == 0;
            free(name);
        } else if (e && !legacy_yaml_blank(line)) {
            legacy_yaml_append_line(&buf, &len, &cap, line);
        }
    }
    if (e && buf && len > 0) {
        char *item = legacy_yaml_dedent(buf);
        if (item) {
            array_add(a, item);
            free(item);
        }
    }
    free(buf);
    legacy_yaml_free_list(lines, line_count);
    return legacy_yaml_list_finish(a, count);
}

char **ymp1b_yaml_get_area_names(const char *data, int *count) {
    if (count) {
        *count = 0;
    }
    array *a = array_new();
    if (!a) {
        return calloc(1, sizeof(char *));
    }
    if (!data || !*data) {
        return legacy_yaml_list_finish(a, count);
    }
    size_t line_count = 0;
    char **lines = legacy_yaml_split_lines(data, &line_count);
    for (size_t i = 0; i < line_count; i++) {
        const char *line = lines[i];
        if (line[0] == ' ' || !strchr(line, ':')) {
            continue;
        }
        const char *colon = strchr(line, ':');
        size_t name_len = (size_t) (colon - line);
        char *name = calloc(name_len + 1, sizeof(char));
        if (!name) {
            continue;
        }
        memcpy(name, line, name_len);
        if (!array_has(a, name)) {
            array_add(a, name);
        }
        free(name);
    }
    legacy_yaml_free_list(lines, line_count);
    return legacy_yaml_list_finish(a, count);
}

int ymp1b_archive_is_archive(const char *path) {
    if (!path) {
        return 0;
    }
    Archive *a = archive_new();
    if (!a) {
        return 0;
    }
    bool ok = archive_is_archive(a, path);
    archive_unref(a);
    return ok ? 1 : 0;
}

char **ymp1b_archive_list_files(const char *path, int *len) {
    if (len) {
        *len = 0;
    }
    Archive *a = archive_new();
    if (!a) {
        return NULL;
    }
    if (!archive_load(a, path)) {
        archive_unref(a);
        return NULL;
    }
    size_t count = 0;
    char **list = archive_list_files(a, &count);
    archive_unref(a);
    if (!list) {
        return NULL;
    }
    if (len) {
        *len = (int) count;
    }
    return list;
}

char *ymp1b_archive_readfile(const char *path, const char *file_path) {
    Archive *a = archive_new();
    if (!a) {
        return NULL;
    }
    if (!archive_load(a, path)) {
        archive_unref(a);
        return NULL;
    }
    char *ret = archive_readfile(a, file_path);
    archive_unref(a);
    return ret;
}

int ymp1b_archive_extract_all(const char *path, const char *target) {
    Archive *a = archive_new();
    if (!a) {
        return 1;
    }
    bool ok = archive_load(a, path);
    if (ok) {
        archive_set_target(a, target);
        archive_extract_all(a);
    }
    archive_unref(a);
    return ok ? 0 : 1;
}

int ymp1b_archive_extract(const char *path, const char *target, const char *file) {
    Archive *a = archive_new();
    if (!a) {
        return 1;
    }
    bool ok = archive_load(a, path);
    if (ok) {
        archive_set_target(a, target);
        archive_extract(a, file);
    }
    archive_unref(a);
    return ok ? 0 : 1;
}

int ymp1b_archive_write(const char *out, const char *form, const char *filt,
                        char **files) {
    Archive *a = archive_new();
    if (!a) {
        return 1;
    }
    archive_set_type(a, form ? form : "zip", filt ? filt : "none");
    archive_set_path(a, out);
    if (files) {
        for (size_t i = 0; files[i]; i++) {
            archive_add(a, files[i]);
        }
    }
    archive_create(a);
    archive_unref(a);
    return 0;
}

char **ymp1b_listdir(const char *path, int *len) {
    if (len) {
        *len = 0;
    }
    char **list = listdir(path);
    if (list && len) {
        int count = 0;
        while (list[count]) {
            count++;
        }
        *len = count;
    }
    return list;
}

static void legacy_find_walk(const char *path, array *out) {
    if (!path || path[0] == '\0' || strcmp(path, ".") == 0 ||
        strcmp(path, "..") == 0) {
        return;
    }
    array_add(out, path);
    if (!isdir(path)) {
        return;
    }
    char **entries = listdir(path);
    if (!entries) {
        return;
    }
    for (size_t i = 0; entries[i]; i++) {
        if (strcmp(entries[i], ".") == 0 || strcmp(entries[i], "..") == 0) {
            continue;
        }
        char *child = build_string("%s/%s", path, entries[i]);
        if (child) {
            legacy_find_walk(child, out);
            free(child);
        }
    }
    for (size_t i = 0; entries[i]; i++) {
        free(entries[i]);
    }
    free(entries);
}

char **ymp1b_find(const char *path, int *len) {
    if (len) {
        *len = 0;
    }
    array *out = array_new();
    if (!out) {
        return NULL;
    }
    if (path) {
        legacy_find_walk(path, out);
    }
    size_t n = 0;
    char **list = array_get(out, &n);
    array_unref(out);
    if (len) {
        *len = (int) n;
    }
    return list;
}

static char *legacy_srealpath(const char *path) {
    if (!path || path[0] == '\0' || strcmp(path, "/") == 0) {
        return strdup("/");
    }
    char *resolved = NULL;
    if (path[0] != '/' || strstr(path, "/../") != NULL) {
        resolved = realpath(path, NULL);
    }
    if (!resolved || resolved[0] == '\0') {
        free(resolved);
        return strdup(path);
    }
    return resolved;
}

static void legacy_remove_path(const char *path) {
    struct stat st;
    if (!path || lstat(path, &st) != 0) {
        return;
    }
    if (S_ISDIR(st.st_mode)) {
        DIR *dir = opendir(path);
        if (dir) {
            struct dirent *ent;
            while ((ent = readdir(dir)) != NULL) {
                if (strcmp(ent->d_name, ".") == 0 ||
                    strcmp(ent->d_name, "..") == 0) {
                    continue;
                }
                char *child = build_string("%s/%s", path, ent->d_name);
                if (child) {
                    legacy_remove_path(child);
                    free(child);
                }
            }
            closedir(dir);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

bool ymp1b_remove_all(const char *path) {
    if (!path || path[0] == '\0') {
        return false;
    }
    legacy_remove_path(path);
    return true;
}

bool ymp1b_copy_file(const char *src, const char *dst) {
    return copy_file(src, dst);
}

bool ymp1b_move_file(const char *src, const char *dst) {
    return move_file(src, dst);
}

char *ymp1b_sreadlink(const char *path) {
    if (!path || !issymlink(path)) {
        return strdup("");
    }
    char *ret = sreadlink(path);
    return ret ? ret : strdup("");
}

char *ymp1b_calculate_hash(int type, const char *path) {
    return calculate_hash(type, path);
}

int ymp1b_fetch(const char *url, const char *path) {
    return fetch_with_progress(url, path, NULL, NULL) ? 0 : 1;
}

char *ymp1b_trim(const char *data) {
    return legacy_trim_upstream(data);
}

bool ymp1b_verify_file(const char *path) {
    char *name = ymp1b_get_value("repo");
    char *keyring = NULL;
    if (name && strlen(name) > 0) {
        keyring = build_string("%s/%s/gpg/%s.gpg", get_value("DESTDIR"), STORAGE, name);
    }
    bool ok = verify_file(path, keyring);
    free(keyring);
    return ok;
}

bool ymp1b_gpg_export_file(const char *path) {
    return gpg_export_file(path);
}

bool ymp1b_gpg_sign_file(const char *path) {
    return gpg_sign_file(path);
}

bool ymp1b_gpg_add_key(const char *path, const char *name) {
    return gpg_add_key(path, name);
}

bool ymp1b_verify_elf(const char *path) {
    (void) path;
    return false;
}

void ymp1b_sign_elf(const char *path) {
    (void) path;
}

bool ymp1b_deb_extract(const char *file, const char *out) {
    return deb_extract(file, out);
}

bool ymp1b_deb_create(const char *path, const char *out) {
    return deb_create(path, out);
}

bool ymp1b_debian_convert(const char *file) {
    return debian_convert(file);
}

bool ymp1b_debian_update_catalog(void) {
    return debian_update_catalog();
}

char *ymp1b_find_debian_pkgname(const char *fname) {
    return find_debian_pkgname_from_catalog(fname);
}

bool ymp1b_create_debian_metadata(const char *path) {
    return create_debian_metadata(path);
}

char *ymp1b_get_config(const char *section, const char *path) {
    ensure_global();
    char *data = NULL;
    const char *configured = global ? get_value("CONFIG") : "";
    if (!configured || configured[0] == '\0') {
        configured = global ? get_value("config") : "";
    }
    if (configured && configured[0] != '\0') {
        data = ymp1b_readfile_raw(configured);
    } else {
        const char *destdir = global ? get_value("DESTDIR") : "/";
        if (!destdir || destdir[0] == '\0') {
            destdir = "/";
        }
        char *file = strcmp(destdir, "/") == 0
                         ? strdup("/etc/ymp.yaml")
                         : build_string("%s/etc/ymp.yaml", destdir);
        data = ymp1b_readfile_raw(file);
        free(file);
    }
    if (!data) {
        return strdup("");
    }
    char *area = NULL;
    const char *src = data;
    if (section && section[0] != '\0') {
        area = ymp1b_yaml_get_area(data, section);
        if (!area) {
            free(data);
            return strdup("");
        }
        src = area;
    }
    char *val = path ? ymp1b_yaml_get_value(src, path) : strdup("");
    free(area);
    free(data);
    return val ? val : strdup("");
}

char *ymp1b_build_dir(void) {
    ensure_global();
    const char *destdir = global ? get_value("DESTDIR") : "/";
    if (!destdir || destdir[0] == '\0') {
        destdir = "/";
    }
    const char *builddir = global ? get_value("BUILD_DIR") : BUILD_DIR;
    if (!builddir || builddir[0] == '\0') {
        builddir = BUILD_DIR;
    }
    if (strcmp(destdir, "/") == 0) {
        if (builddir[0] == '/') {
            return strdup(builddir);
        }
        return build_string("/%s", builddir);
    }
    size_t dest_len = strlen(destdir);
    while (dest_len > 1 && destdir[dest_len - 1] == '/') {
        dest_len--;
    }
    while (*builddir == '/') {
        builddir++;
    }
    if (*builddir == '\0') {
        return build_string("%.*s/", (int) dest_len, destdir);
    }
    return build_string("%.*s/%s", (int) dest_len, destdir, builddir);
}

bool ymp1b_build_check(const char *ctx) {
    return ctx && strlen(ctx) > 0;
}

char *ymp1b_storage_file(const char *subdir, const char *name) {
    return build_string("%s/%s/%s/%s", get_value("DESTDIR"), STORAGE,
                        subdir ? subdir : "", name ? name : "");
}

static char **strip_yaml_list(char **entries, int count, int *out_len) {
    char **ret = calloc((size_t) count + 1, sizeof(char *));
    if (!ret) {
        return NULL;
    }
    int n = 0;
    for (int i = 0; i < count; i++) {
        if (!entries[i]) {
            continue;
        }
        if (!endswith(entries[i], ".yaml")) {
            continue;
        }
        size_t len = strlen(entries[i]) - 5;
        char *name = calloc(len + 1, sizeof(char));
        if (!name) {
            continue;
        }
        memcpy(name, entries[i], len);
        ret[n++] = name;
    }
    if (out_len) {
        *out_len = n;
    }
    return ret;
}

char **ymp1b_list_storage(const char *subdir, int *len) {
    if (len) {
        *len = 0;
    }
    char *dir = build_string("%s/%s/%s", get_value("DESTDIR"), STORAGE, subdir);
    int count = 0;
    char **entries = ymp1b_listdir(dir, &count);
    free(dir);
    if (!entries) {
        return NULL;
    }
    int out_count = 0;
    char **ret = strip_yaml_list(entries, count, &out_count);
    for (int i = 0; i < count; i++) {
        free(entries[i]);
    }
    free(entries);
    if (len) {
        *len = out_count;
    }
    return ret;
}

void *ymp1b_repo_new(void) {
    return repository_new();
}

void ymp1b_repo_free(void *repo) {
    if (repo) {
        repository_unref((Repository *) repo);
    }
}

int ymp1b_repo_load(void **repo_out, const char *name, char **address) {
    if (repo_out) {
        *repo_out = NULL;
    }
    if (address) {
        *address = NULL;
    }
    if (!name) {
        return 1;
    }
    char *path = build_string("%s/%s/index/%s.yaml", get_value("DESTDIR"), STORAGE, name);
    if (!isfile(path)) {
        free(path);
        return 1;
    }
    Repository *repo = repository_new();
    if (!repo) {
        free(path);
        return 1;
    }
    repository_load_from_index(repo, path);
    free(path);
    if (address) {
        *address = strdup(repo->uri ? repo->uri : "");
    }
    if (repo_out) {
        *repo_out = repo;
    } else {
        repository_unref(repo);
    }
    return 0;
}

char *ymp1b_repo_get_package(void *repo, const char *name, bool source) {
    if (!repo || !name) {
        return NULL;
    }
    Package *p = repository_get((Repository *) repo, name, source);
    return p && p->metadata ? strdup(p->metadata) : NULL;
}

char **ymp1b_repo_list_packages(void *repo, bool source, int *len) {
    if (len) {
        *len = 0;
    }
    if (!repo) {
        return NULL;
    }
    Repository *r = (Repository *) repo;
    array *a = array_new();
    for (size_t i = 0; i < r->package_count; i++) {
        Package *p = r->packages[i];
        if (!p || p->is_source != source || !p->name) {
            continue;
        }
        array_add(a, p->name);
    }
    array_uniq(a);
    array_sort(a);
    size_t count = 0;
    char **ret = array_get(a, &count);
    array_unref(a);
    if (len) {
        *len = (int) count;
    }
    return ret;
}

bool ymp1b_repo_has_package(void *repo, const char *name, bool source) {
    if (!repo || !name) {
        return false;
    }
    return repository_get((Repository *) repo, name, source) != NULL;
}

typedef struct {
    void **items;
    size_t len;
    size_t cap;
} RepoPair;

void *ymp1b_repo_pair_new(void) {
    return calloc(1, sizeof(RepoPair));
}

void ymp1b_repo_pair_add(void *pair, void *repo) {
    RepoPair *p = (RepoPair *) pair;
    if (!p) {
        return;
    }
    if (p->len >= p->cap) {
        size_t new_cap = p->cap ? p->cap * 2 : 4;
        void **tmp = realloc(p->items, new_cap * sizeof(void *));
        if (!tmp) {
            return;
        }
        p->items = tmp;
        p->cap = new_cap;
    }
    p->items[p->len++] = repo;
}

void *ymp1b_repo_pair_get(void *pair, size_t index) {
    RepoPair *p = (RepoPair *) pair;
    if (!p || index >= p->len) {
        return NULL;
    }
    return p->items[index];
}

size_t ymp1b_repo_pair_len(void *pair) {
    RepoPair *p = (RepoPair *) pair;
    return p ? p->len : 0;
}

void ymp1b_repo_pair_free(void *pair) {
    RepoPair *p = (RepoPair *) pair;
    if (!p) {
        return;
    }
    for (size_t i = 0; i < p->len; i++) {
        if (p->items[i]) {
            repository_unref((Repository *) p->items[i]);
        }
    }
    free(p->items);
    free(p);
}

char *ymp1b_repo_uri(void *repo) {
    Repository *r = (Repository *) repo;
    return r && r->uri ? strdup(r->uri) : strdup("");
}

char *ymp1b_repo_name(void *repo) {
    Repository *r = (Repository *) repo;
    return r && r->name ? strdup(r->name) : strdup("");
}

static void *load_repo_pair(void) {
    RepoPair *pair = ymp1b_repo_pair_new();
    char *dir = build_string("%s/%s/index", get_value("DESTDIR"), STORAGE);
    int count = 0;
    char **entries = ymp1b_listdir(dir, &count);
    free(dir);
    if (!entries) {
        return pair;
    }
    for (int i = 0; i < count; i++) {
        if (!endswith(entries[i], ".yaml")) {
            continue;
        }
        char *index = build_string("%s/%s/index/%s", get_value("DESTDIR"), STORAGE, entries[i]);
        Repository *repo = repository_new();
        if (repo) {
            repository_load_from_index(repo, index);
            ymp1b_repo_pair_add(pair, repo);
        }
        free(index);
    }
    for (int i = 0; i < count; i++) {
        free(entries[i]);
    }
    free(entries);
    return pair;
}

char *ymp1b_find_repo_metadata(const char *name, bool source, bool *found) {
    if (found) {
        *found = false;
    }
    if (!name) {
        return NULL;
    }
    void *pair = load_repo_pair();
    size_t n = ymp1b_repo_pair_len(pair);
    char *ret = NULL;
    for (size_t i = 0; i < n; i++) {
        void *repo = ymp1b_repo_pair_get(pair, i);
        Repository *r = (Repository *) repo;
        Package *p = repository_get(r, name, source);
        if (p && p->metadata) {
            ret = strdup(p->metadata);
            if (found) {
                *found = true;
            }
            break;
        }
    }
    ymp1b_repo_pair_free(pair);
    return ret;
}

char *ymp1b_find_installed_metadata(const char *name, bool *found) {
    if (found) {
        *found = false;
    }
    if (!name) {
        return NULL;
    }
    char *path = build_string("%s/%s/metadata/%s.yaml", get_value("DESTDIR"), STORAGE, name);
    char *data = isfile(path) ? ymp1b_readfile_raw(path) : NULL;
    free(path);
    if (data && found) {
        *found = true;
    }
    return data;
}

char **ymp1b_list_installed(int *len) {
    return ymp1b_list_storage("metadata", len);
}

bool ymp1b_package_download(const char *metadata, const char *repo_uri) {
    if (!metadata || !repo_uri) {
        return false;
    }
    Package *p = package_new();
    if (!p) {
        return false;
    }
    p->is_virtual = true;
    char *meta_copy = strdup(metadata);
    if (!meta_copy) {
        package_unref(p);
        return false;
    }
    if (!package_load_from_metadata(p, meta_copy, false)) {
        p->metadata = NULL;
        free(meta_copy);
        package_unref(p);
        return false;
    }
    bool ok = package_download(p, repo_uri);
    package_unref(p);
    return ok;
}

bool ymp1b_package_extract(const char *path) {
    if (!path) {
        return false;
    }
    Package *p = package_new();
    if (!p) {
        return false;
    }
    bool ok = package_load_from_file(p, path) && package_extract(p);
    package_unref(p);
    return ok;
}

bool ymp1b_package_is_unsafe(const char *metadata) {
    if (!metadata) {
        return false;
    }
    char *unsafe = yaml_get_value(metadata, "unsafe");
    bool ret = unsafe && strcmp(unsafe, "true") == 0;
    free(unsafe);
    return ret;
}

char *ymp1b_package_uri(const char *metadata) {
    if (!metadata) {
        return NULL;
    }
    return yaml_get_value(metadata, "uri");
}

char *ymp1b_repo_metadata_by_repo_uri(const char *metadata, const char *repo_uri) {
    (void) repo_uri;
    return metadata ? strdup(metadata) : NULL;
}



void *ymp1b_load_repo_pair(void) {
    return load_repo_pair();
}

void *ymp1b_repo_pair_take(void *pair, size_t index) {
    RepoPair *p = (RepoPair *) pair;
    if (!p || index >= p->len) {
        return NULL;
    }
    void *repo = p->items[index];
    p->items[index] = NULL;
    return repo;
}

char *ymp1b_find_repo_metadata_ex(const char *name, bool source,
                                  char **repo_uri, bool *found) {
    if (repo_uri) {
        *repo_uri = NULL;
    }
    if (found) {
        *found = false;
    }
    if (!name) {
        return NULL;
    }
    void *pair = load_repo_pair();
    size_t n = ymp1b_repo_pair_len(pair);
    char *ret = NULL;
    for (size_t i = 0; i < n; i++) {
        Repository *r = (Repository *) ymp1b_repo_pair_get(pair, i);
        Package *p = repository_get(r, name, source);
        if (p && p->metadata) {
            ret = strdup(p->metadata);
            if (repo_uri) {
                *repo_uri = strdup(r->uri ? r->uri : "");
            }
            if (found) {
                *found = true;
            }
            break;
        }
    }
    ymp1b_repo_pair_free(pair);
    return ret;
}

char **ymp1b_list_available(bool source, int *len) {
    if (len) {
        *len = 0;
    }
    void *pair = load_repo_pair();
    size_t n = ymp1b_repo_pair_len(pair);
    array *a = array_new();
    for (size_t i = 0; i < n; i++) {
        Repository *r = (Repository *) ymp1b_repo_pair_get(pair, i);
        for (size_t j = 0; j < r->package_count; j++) {
            Package *p = r->packages[j];
            if (!p || !p->name || p->is_source != source) {
                continue;
            }
            array_add(a, p->name);
        }
    }
    ymp1b_repo_pair_free(pair);
    array_uniq(a);
    array_sort(a);
    size_t count = 0;
    char **ret = array_get(a, &count);
    array_unref(a);
    if (len) {
        *len = (int) count;
    }
    return ret;
}

char **ymp1b_get_upgradable(int *len) {
    if (len) {
        *len = 0;
    }
    ensure_global();
    Repository **repos = resolve_begin();
    if (!repos) {
        return NULL;
    }
    char **ret = resolve_upgrade(repos);
    resolve_end(repos);
    if (ret && len) {
        int count = 0;
        while (ret[count]) {
            count++;
        }
        *len = count;
    }
    return ret;
}

char **ymp1b_resolve_packages(char **names, int names_len, bool reverse,
                             int *len) {
    if (len) {
        *len = 0;
    }
    ensure_global();
    if (!names) {
        return NULL;
    }
    int count = names_len;
    if (count < 0) {
        count = 0;
        while (names[count]) {
            count++;
        }
    }
    Repository **repos = resolve_begin();
    if (!repos) {
        return NULL;
    }
    array *out = array_new();
    for (int i = 0; i < count; i++) {
        if (!names[i]) {
            continue;
        }
        Package **res = reverse ? resolve_reverse_dependency(names[i])
                                : resolve_dependency(names[i]);
        for (size_t j = 0; res && res[j]; j++) {
            if (res[j]->name) {
                array_add(out, res[j]->name);
            }
        }
    }
    resolve_end(repos);
    array_uniq(out);
    size_t total = 0;
    char **ret = array_get(out, &total);
    array_unref(out);
    if (len) {
        *len = (int) total;
    }
    return ret;
}

char **ymp1b_get_repo_addresses(int *len) {
    if (len) {
        *len = 0;
    }
    void *pair = load_repo_pair();
    size_t n = ymp1b_repo_pair_len(pair);
    array *a = array_new();
    for (size_t i = 0; i < n; i++) {
        Repository *r = (Repository *) ymp1b_repo_pair_get(pair, i);
        if (r && r->uri && strlen(r->uri) > 0) {
            array_add(a, r->uri);
        }
    }
    ymp1b_repo_pair_free(pair);
    array_uniq(a);
    size_t count = 0;
    char **ret = array_get(a, &count);
    array_unref(a);
    if (len) {
        *len = (int) count;
    }
    return ret;
}

static char *legacy_basename_dup(const char *path) {
    if (!path) {
        return strdup("");
    }
    const char *slash = strrchr(path, '/');
    return strdup(slash ? slash + 1 : path);
}

char *ymp1b_create_index_data(const char *fpath) {
    ensure_global();
    if (!fpath) {
        return NULL;
    }
    char *path = legacy_srealpath(fpath);
    if (!path) {
        return NULL;
    }
    const char *name_value = global ? get_value("name") : "";
    if (!name_value || name_value[0] == '\0') {
        error_add("Index name is not defined. Please use --name=xxx");
        error(1);
        free(path);
        return strdup("");
    }

    if (get_bool("move")) {
        int file_count = 0;
        char **paths = ymp1b_find(path, &file_count);
        for (int i = 0; i < file_count; i++) {
            const char *file = paths[i];
            if (!endswith(file, ".ymp")) {
                continue;
            }
            char *fname = legacy_basename_dup(file);
            if (!fname) {
                continue;
            }
            char dir[8] = { 0 };
            if (startswith(fname, "lib")) {
                size_t n = strlen(fname);
                if (n > 4) {
                    n = 4;
                }
                memcpy(dir, fname, n);
            } else if (fname[0] != '\0') {
                dir[0] = fname[0];
            }
            const char *underscore = strchr(fname, '_');
            size_t pkg_len = underscore ? (size_t) (underscore - fname)
                                        : strlen(fname);
            char *pkg = calloc(pkg_len + 1, sizeof(char));
            if (!pkg) {
                free(fname);
                continue;
            }
            memcpy(pkg, fname, pkg_len);
            char *reldir = build_string("%s/%s/", dir, pkg);
            free(pkg);
            if (!reldir) {
                free(fname);
                continue;
            }
            char *target_dir = build_string("%s/%s", path, reldir);
            char *target = target_dir ? build_string("%s%s", target_dir, fname)
                                      : NULL;
            char *resolved_target = target ? legacy_srealpath(target) : NULL;
            char *resolved_file = legacy_srealpath(file);
            if (target_dir && resolved_target && resolved_file &&
                strcmp(resolved_file, resolved_target) != 0) {
                create_dir(target_dir);
                move_file(file, resolved_target);
            }
            free(resolved_file);
            free(resolved_target);
            free(target);
            free(target_dir);
            free(reldir);
            free(fname);
        }
        for (int i = 0; i < file_count; i++) {
            free(paths[i]);
        }
        free(paths);
    }

    array *out = array_new();
    if (!out) {
        free(path);
        return NULL;
    }
    char *header = build_string("index:\n  name: %s\n", name_value);
    if (header) {
        array_add(out, header);
        free(header);
    }

    int file_count = 0;
    char **paths = ymp1b_find(path, &file_count);
    bool ignore_check = get_bool("ignore-check");
    for (int i = 0; i < file_count; i++) {
        const char *file = paths[i];
        if (!endswith(file, ".ymp")) {
            continue;
        }
        array *source_versions = array_new();
        array *package_versions = array_new();
        char *metadata = ymp1b_archive_readfile(file, "metadata.yaml");
        char *ymparea = ymp1b_yaml_get_area(metadata ? metadata : "", "ymp");
        if (!ignore_check && ymparea) {
            if (ymp1b_yaml_has_area(ymparea, "source")) {
                char *dat = ymp1b_yaml_get_area(ymparea, "source");
                char *nam = ymp1b_yaml_get_value(dat, "name");
                char *rel = ymp1b_yaml_get_value(dat, "release");
                char *key = build_string("%s-%s", nam ? nam : "",
                                         rel ? rel : "");
                if (key && source_versions && array_has(source_versions, key)) {
                    char *msg = build_string(
                        "A source has multiple versions: %s", nam ? nam : "");
                    if (msg) {
                        print_fn(NULL, NULL, 0, WARNING, "%s", msg);
                        free(msg);
                    }
                } else if (key && source_versions) {
                    array_add(source_versions, key);
                }
                free(key);
                free(nam);
                free(rel);
                free(dat);
            }
            if (ymp1b_yaml_has_area(ymparea, "package")) {
                char *dat = ymp1b_yaml_get_area(ymparea, "package");
                char *nam = ymp1b_yaml_get_value(dat, "name");
                char *rel = ymp1b_yaml_get_value(dat, "release");
                char *key = build_string("%s-%s", nam ? nam : "",
                                         rel ? rel : "");
                if (key && package_versions && array_has(package_versions, key)) {
                    char *msg = build_string(
                        "A package has multiple versions: %s", nam ? nam : "");
                    if (msg) {
                        print_fn(NULL, NULL, 0, WARNING, "%s", msg);
                        free(msg);
                    }
                } else if (key && package_versions) {
                    array_add(package_versions, key);
                }
                free(key);
                free(nam);
                free(rel);
                free(dat);
            }
        }
        if (source_versions) {
            array_unref(source_versions);
        }
        if (package_versions) {
            array_unref(package_versions);
        }
        array *a = array_new();
        if (!a) {
            free(ymparea);
            free(metadata);
            continue;
        }
        if (ymparea && ymparea[0] != '\0') {
            size_t line_count = 0;
            char **lines = legacy_yaml_split_lines(ymparea, &line_count);
            for (size_t j = 0; j < line_count; j++) {
                char *line = build_string("  %s\n", lines[j]);
                if (line) {
                    array_add(a, line);
                    free(line);
                }
            }
            legacy_yaml_free_list(lines, line_count);
        }
        char *md5 = calculate_hash(MD5, file);
        char *sha256 = calculate_hash(SHA256, file);
        uint64_t size = filesize(file);
        char *line = build_string("    md5sum: %s\n", md5 ? md5 : "");
        if (line) {
            array_add(a, line);
            free(line);
        }
        line = build_string("    sha256sum: %s\n", sha256 ? sha256 : "");
        if (line) {
            array_add(a, line);
            free(line);
        }
        line = build_string("    size: %llu\n", (unsigned long long) size);
        if (line) {
            array_add(a, line);
            free(line);
        }
        size_t path_len = strlen(path);
        size_t file_len = strlen(file);
        const char *relative = file_len >= path_len ? file + path_len : file;
        line = build_string("    uri: %s\n\n", relative);
        if (line) {
            array_add(a, line);
            free(line);
        }
        free(md5);
        free(sha256);
        char *entry = array_get_string(a);
        array_unref(a);
        if (entry) {
            array_add(out, entry);
            free(entry);
        }
        free(ymparea);
        free(metadata);
    }
    for (int i = 0; i < file_count; i++) {
        free(paths[i]);
    }
    free(paths);
    char *ret = array_get_string(out);
    array_unref(out);
    free(path);
    return ret ? ret : strdup("");
}

char *ymp1b_package_archive_metadata(const char *path, char **files,
                                     char **links, bool *is_source) {
    if (files) {
        *files = NULL;
    }
    if (links) {
        *links = NULL;
    }
    if (is_source) {
        *is_source = false;
    }
    if (!path) {
        return NULL;
    }
    Package *p = package_new();
    if (!p) {
        return NULL;
    }
    if (!package_load_from_file(p, path)) {
        package_unref(p);
        return NULL;
    }
    char *metadata = p->metadata ? strdup(p->metadata) : NULL;
    if (files) {
        *files = p->files ? strdup(p->files) : NULL;
    }
    if (links) {
        *links = p->links ? strdup(p->links) : NULL;
    }
    if (is_source) {
        *is_source = p->is_source;
    }
    package_unref(p);
    return metadata;
}

char *ymp1b_package_installed_metadata(const char *name, char **files,
                                       char **links, bool *is_source) {
    if (files) {
        *files = NULL;
    }
    if (links) {
        *links = NULL;
    }
    if (is_source) {
        *is_source = false;
    }
    if (!name) {
        return NULL;
    }
    Package *p = package_new();
    if (!p) {
        return NULL;
    }
    p->is_virtual = true;
    if (!package_load_from_installed(p, name)) {
        package_unref(p);
        return NULL;
    }
    char *metadata = p->metadata ? strdup(p->metadata) : NULL;
    if (is_source) {
        *is_source = p->is_source;
    }
    package_unref(p);
    if (files) {
        char *path = build_string("%s/%s/files/%s", get_value("DESTDIR"), STORAGE, name);
        if (isfile(path)) {
            *files = ymp1b_readfile_raw(path);
        }
        free(path);
    }
    if (links) {
        char *path = build_string("%s/%s/links/%s", get_value("DESTDIR"), STORAGE, name);
        if (isfile(path)) {
            *links = ymp1b_readfile_raw(path);
        }
        free(path);
    }
    return metadata;
}

bool ymp1b_package_is_installed_name(const char *name) {
    if (!name) {
        return false;
    }
    char *path = build_string("%s/%s/metadata/%s.yaml",
                              get_value("DESTDIR"), STORAGE, name);
    bool ret = isfile(path);
    free(path);
    return ret;
}

char *ymp1b_package_download_ex(const char *metadata, const char *repo_uri) {
    if (!metadata || !repo_uri) {
        return NULL;
    }
    Package *p = package_new();
    if (!p) {
        return NULL;
    }
    p->is_virtual = true;
    char *meta_copy = strdup(metadata);
    if (!meta_copy) {
        package_unref(p);
        return NULL;
    }
    if (!package_load_from_metadata(p, meta_copy, false)) {
        p->metadata = NULL;
        free(meta_copy);
        package_unref(p);
        return NULL;
    }
    bool ok = package_download(p, repo_uri);
    char *path = ok ? strdup(p->path ? p->path : "") : NULL;
    package_unref(p);
    return path;
}

char *ymp1b_build_package_filename(const char *path) {
    return ympbuild_package_filename(path);
}

char *ymp1b_build_source_filename(const char *path) {
    return ympbuild_source_filename(path);
}

bool ymp1b_ympbuild_check_file(const char *path) {
    if (!path) {
        return false;
    }
    return ympbuild_check((char *) path) == 0;
}

char *ymp1b_build_source_from_path(const char *path) {
    if (!path) {
        return NULL;
    }
    ensure_global();
    return build_source_from_path(path);
}

char *ymp1b_build_binary_from_path(const char *path) {
    if (!path) {
        return NULL;
    }
    ensure_global();
    return build_binary_from_path(path);
}

char *ymp1b_create_package(const char *path) {
    if (!path) {
        return NULL;
    }
    ensure_global();
    return create_package(path);
}
