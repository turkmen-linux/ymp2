#pragma GCC visibility push(default)

#include <config.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <pwd.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <ymp/ymp.h>

#include "ymp1_bridge.h"

#undef fork

static const char legacy_pkgbuild_header[] =
    "#!/bin/bash\n"
    "set -e\n"
    "source @PKGBUILD@\n"
    "name=\"$pkgname\"\n"
    "version=\"$pkgver\"\n"
    "release=\"$pkgrel\"\n"
    "description=\"$pkgdesc\"\n"
    "group=(archlinux unsafe)\n"
    "source+=(PKGBUILD)\n"
    "sha256sums+=(\"SKIP\")\n"
    "pkgdir=\"$installdir\"\n"
    "srcdir=\"$HOME\"\n"
    "\n"
    "function msg(){\n"
    "    echo \"$@\"\n"
    "}\n"
    "readonly -f msg\n"
    "\n"
    "function msg2(){\n"
    "    echo \"$@\"\n"
    "}\n"
    "readonly -f msg2\n"
    "\n"
    "arch-meson(){\n"
    "	command meson setup \\\n"
    "	  --prefix        /usr \\\n"
    "	  --wrap-mode     nodownload \\\n"
    "	  \"$@\"\n"
    "}\n"
    "readonly -f arch-meson\n"
    "\n";

static char *legacy_config_path = NULL;

static char *xstrdup(const char *s) {
    return strdup(s ? s : "");
}

gboolean ymp1_sandbox_network = FALSE;
gchar *ymp1_sandbox_shared = NULL;
gchar *ymp1_sandbox_tmpfs = NULL;
gchar *ymp1_sandbox_rootfs = NULL;
gint ymp1_sandbox_uid = 0;
gint ymp1_sandbox_gid = 0;

static int g_ymp_initialized = 0;

void ymp1_ymp_init(gchar **args, gint args_length1) {
    ymp1b_init();
    if (g_ymp_initialized) {
        return;
    }
    g_ymp_initialized = 1;
    if (args && args_length1 > 0) {
        ymp1b_parse_args(args, args_length1);
    }
    char *destdir = ymp1b_get_value("DESTDIR");
    if (destdir && strlen(destdir) > 0) {
        ymp1b_set_value("destdir", destdir, false);
    }
    char *builddir = ymp1b_get_value("BUILD_DIR");
    if (builddir && strlen(builddir) > 0) {
        ymp1b_set_value("builddir", builddir, false);
    }
}

gchar *ymp1_get_value(char *name) {
    if (!name) {
        return xstrdup("");
    }
    const char *raw = ymp1b_get_value(name);
    if ((!raw || strlen(raw) == 0) && strcmp(name, "destdir") == 0) {
        raw = ymp1b_get_value("DESTDIR");
    }
    return xstrdup(raw ? raw : "");
}

void ymp1_set_value(char *name, char *value) {
    if (!name) {
        return;
    }
    if (strcmp(name, "destdir") == 0 || strcmp(name, "DESTDIR") == 0) {
        ymp1b_set_value("DESTDIR", value ? value : "", false);
        ymp1b_set_value("destdir", value ? value : "", false);
        return;
    }
    if (strcmp(name, "builddir") == 0 || strcmp(name, "BUILD_DIR") == 0) {
        ymp1b_set_value("BUILD_DIR", value ? value : "", false);
        ymp1b_set_value("builddir", value ? value : "", false);
        return;
    }
    ymp1b_set_value(name, value ? value : "", false);
}

void ymp1_set_value_readonly(char *name, char *value) {
    if (!name) {
        return;
    }
    ymp1b_set_value(name, value ? value : "", true);
}

bool ymp1_get_bool(char *name) {
    char *val = ymp1_get_value(name);
    bool ret = val && strcmp(val, "true") == 0;
    free(val);
    return ret;
}

void ymp1_set_bool(char *name, bool value) {
    ymp1_set_value(name, value ? "true" : "false");
}

char **ymp1_get_variable_names(int *len) {
    return ymp1b_get_variable_names(len);
}

gchar *ymp1_get_config(const gchar *section, const gchar *path) {
    char *val = ymp1b_get_config(section, path);
    return val ? val : xstrdup("");
}

void ymp1_set_config(const gchar *path) {
    free(legacy_config_path);
    legacy_config_path = path ? strdup(path) : NULL;
    if (path) {
        ymp1b_set_value("CONFIG", path, false);
    }
}

void ymp1_set_destdir(const gchar *rootfs) {
    ymp1b_set_value("DESTDIR", rootfs ? rootfs : "/", false);
    ymp1b_set_value("destdir", rootfs ? rootfs : "/", false);
}

gchar *ymp1_get_destdir(void) {
    const char *v = ymp1b_get_value("DESTDIR");
    return xstrdup(v && strlen(v) > 0 ? v : "/");
}

void ymp1_set_builddir(const gchar *path) {
    ymp1b_set_value("BUILD_DIR", path ? path : "", false);
    ymp1b_set_value("builddir", path ? path : "", false);
}

gchar *ymp1_get_build_dir(void) {
    char *dir = ymp1b_build_dir();
    return dir ? dir : xstrdup("");
}

gchar *ymp1_get_storage(void) {
    char *destdir = ymp1_get_destdir();
    char *ret = build_string("%s%s", destdir, "/var/lib/ymp/");
    free(destdir);
    return ret;
}

gchar *ymp1_get_configdir(void) {
    char *destdir = ymp1_get_destdir();
    char *ret = build_string("%s/etc", destdir);
    free(destdir);
    return ret;
}

void ymp1_quarantine_reset(void) {
    ymp1b_quarantine_reset();
}

gboolean ymp1_quarantine_validate(void) {
    return ymp1b_quarantine_validate() ? TRUE : FALSE;
}

void ymp1_quarantine_install(void) {
    ymp1_quarantine_validate();
}

static void ymp1_repository_finalize(repository *o);
static void ymp1_package_finalize(package *o);
static void ymp1_ympbuild_finalize(ympbuild *o);
static void ymp1_code_runner_plugin_finalize(code_runner_plugin *o);
static void ymp1_code_runner_finalize(code_runner *o);
static void ymp1_yamlfile_finalize(yamlfile *o);
static void ymp1_build_target_finalize(build_target *o);
static void ymp1_builder_finalize(builder *o);

#define DEFINE_GOBJ(TYPE, FINALIZE) \
    gpointer ymp1_##TYPE##_ref(gpointer instance) { \
        TYPE *o = (TYPE *) instance; \
        if (o) { \
            o->ref_count++; \
        } \
        return instance; \
    } \
    void ymp1_##TYPE##_unref(gpointer instance) { \
        TYPE *o = (TYPE *) instance; \
        if (!o) { \
            return; \
        } \
        if (o->ref_count > 1) { \
            o->ref_count--; \
            return; \
        } \
        FINALIZE(o); \
        free(o); \
    } \
    GParamSpec *ymp1_param_spec_##TYPE(const gchar *n, const gchar *nick, \
            const gchar *blurb, GType object_type, GParamFlags flags) { \
        (void) n; (void) nick; (void) blurb; (void) object_type; (void) flags; \
        return NULL; \
    } \
    void ymp1_value_set_##TYPE(GValue *value, gpointer v_object) { \
        (void) value; (void) v_object; \
    } \
    void ymp1_value_take_##TYPE(GValue *value, gpointer v_object) { \
        (void) value; (void) v_object; \
    } \
    gpointer ymp1_value_get_##TYPE(const GValue *value) { \
        (void) value; \
        return NULL; \
    } \
    GType ymp1_##TYPE##_get_type(void) { \
        return 0; \
    }

DEFINE_GOBJ(repository, ymp1_repository_finalize)
DEFINE_GOBJ(package, ymp1_package_finalize)
DEFINE_GOBJ(ympbuild, ymp1_ympbuild_finalize)
DEFINE_GOBJ(code_runner_plugin, ymp1_code_runner_plugin_finalize)
DEFINE_GOBJ(code_runner, ymp1_code_runner_finalize)
DEFINE_GOBJ(yamlfile, ymp1_yamlfile_finalize)
DEFINE_GOBJ(build_target, ymp1_build_target_finalize)
DEFINE_GOBJ(builder, ymp1_builder_finalize)

typedef struct {
    void *inner;
} LegacyRepositoryPriv;

typedef struct {
    char *metadata;
    char *files;
    char *links;
    char *path;
} LegacyPackagePriv;

typedef struct {
    char *ctx;
} LegacyYmpbuildPriv;

typedef struct {
    char *file;
} LegacyCodeRunnerPriv;

static void ymp1_repository_finalize(repository *o) {
    free(o->name);
    free(o->address);
    if (o->priv) {
        LegacyRepositoryPriv *priv = (LegacyRepositoryPriv *) o->priv;
        if (priv->inner) {
            ymp1b_repo_free(priv->inner);
        }
        free(priv);
    }
}

static void ymp1_package_finalize(package *o) {
    free(o->name);
    free(o->version);
    free(o->repo_address);
    free(o->target);
    if (o->dependencies) {
        for (gint i = 0; i < o->dependencies_length1; i++) {
            free(o->dependencies[i]);
        }
        free(o->dependencies);
    }
    if (o->priv) {
        LegacyPackagePriv *priv = (LegacyPackagePriv *) o->priv;
        free(priv->metadata);
        free(priv->files);
        free(priv->links);
        free(priv->path);
        free(priv);
    }
}

static void ymp1_ympbuild_finalize(ympbuild *o) {
    free(o->ympbuild_srcpath);
    free(o->ympbuild_buildpath);
    if (o->priv) {
        LegacyYmpbuildPriv *priv = (LegacyYmpbuildPriv *) o->priv;
        free(priv->ctx);
        free(priv);
    }
}

static void ymp1_code_runner_plugin_finalize(code_runner_plugin *o) {
    free(o->name);
    free(o->ctx);
}

static void ymp1_code_runner_finalize(code_runner *o) {
    if (o->priv) {
        LegacyCodeRunnerPriv *priv = (LegacyCodeRunnerPriv *) o->priv;
        free(priv->file);
        free(priv);
    }
}

static void ymp1_yamlfile_finalize(yamlfile *o) {
    free(o->data);
}

static void ymp1_build_target_finalize(build_target *o) {
    free(o->name);
    free(o->suffix);
    free(o->arch);
}

static void ymp1_builder_finalize(builder *o) {
    if (o->ymp_build) {
        ymp1_ympbuild_unref(o->ymp_build);
    }
    if (o->build_target) {
        ymp1_build_target_unref(o->build_target);
    }
    free(o->output);
    free(o->output_package_name);
}

static bool ymp1_array_reserve(array *arr, size_t need) {
    if (!arr) {
        return false;
    }
    if (arr->capacity >= need) {
        return true;
    }
    size_t cap = arr->capacity ? arr->capacity : 8;
    while (cap < need) {
        cap *= 2;
    }
    char **tmp = realloc(arr->data, cap * sizeof(char *));
    if (!tmp) {
        return false;
    }
    arr->data = tmp;
    arr->capacity = cap;
    return true;
}

array *ymp1_array_new(void) {
    array *arr = calloc(1, sizeof(array));
    if (!arr) {
        return NULL;
    }
    pthread_mutex_init(&arr->lock, NULL);
    return arr;
}

void ymp1_array_add(array *arr, char *data) {
    if (!arr || !data) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    if (ymp1_array_reserve(arr, arr->size + 1)) {
        arr->data[arr->size++] = strdup(data);
    }
    pthread_mutex_unlock(&arr->lock);
}

void ymp1_array_adds(array *arr, char **data, size_t len) {
    if (!arr || !data) {
        return;
    }
    if (len == 0) {
        while (data[len]) {
            len++;
        }
    }
    for (size_t i = 0; i < len && data[i]; i++) {
        ymp1_array_add(arr, data[i]);
    }
}

void ymp1_array_set(array *arr, char **new_data, size_t len) {
    if (!arr) {
        return;
    }
    pthread_mutex_lock(&arr->lock);
    for (size_t i = 0; i < arr->size; i++) {
        free(arr->data[i]);
    }
    arr->size = 0;
    pthread_mutex_unlock(&arr->lock);
    ymp1_array_adds(arr, new_data, len);
}

char **ymp1_array_get(array *arr, int *len) {
    if (len) {
        *len = 0;
    }
    if (!arr) {
        return NULL;
    }
    pthread_mutex_lock(&arr->lock);
    char **ret = calloc(arr->size + 1, sizeof(char *));
    if (!ret) {
        pthread_mutex_unlock(&arr->lock);
        return NULL;
    }
    for (size_t i = 0; i < arr->size; i++) {
        ret[i] = strdup(arr->data[i]);
    }
    if (len) {
        *len = (int) arr->size;
    }
    pthread_mutex_unlock(&arr->lock);
    return ret;
}

char *ymp1_array_get_string(array *arr) {
    if (!arr) {
        return NULL;
    }
    pthread_mutex_lock(&arr->lock);
    size_t total = 0;
    for (size_t i = 0; i < arr->size; i++) {
        total += strlen(arr->data[i]);
    }
    char *ret = calloc(total + 1, sizeof(char));
    if (ret) {
        for (size_t i = 0; i < arr->size; i++) {
            strcat(ret, arr->data[i]);
        }
    }
    pthread_mutex_unlock(&arr->lock);
    return ret;
}

size_t ymp1_array_length(array *arr) {
    return arr ? arr->size : 0;
}

void ymp1_array_reverse(array *arr) {
    if (!arr) {
        return;
    }
    for (size_t i = 0; i < arr->size / 2; i++) {
        char *tmp = arr->data[i];
        arr->data[i] = arr->data[arr->size - 1 - i];
        arr->data[arr->size - 1 - i] = tmp;
    }
}

void ymp1_array_uniq(array *arr) {
    if (!arr) {
        return;
    }
    size_t write = 0;
    for (size_t i = 0; i < arr->size; i++) {
        bool dup = false;
        for (size_t j = 0; j < write; j++) {
            if (strcmp(arr->data[j], arr->data[i]) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) {
            free(arr->data[i]);
            continue;
        }
        arr->data[write++] = arr->data[i];
    }
    arr->size = write;
}

void ymp1_array_insert(array *arr, char *value, size_t index) {
    if (!arr || !value) {
        return;
    }
    if (index > arr->size) {
        index = arr->size;
    }
    if (!ymp1_array_reserve(arr, arr->size + 1)) {
        return;
    }
    memmove(&arr->data[index + 1], &arr->data[index],
            (arr->size - index) * sizeof(char *));
    arr->data[index] = strdup(value);
    arr->size++;
}

static int cmp_strings(const void *a, const void *b) {
    const char *sa = *(const char *const *) a;
    const char *sb = *(const char *const *) b;
    return strcmp(sa ? sa : "", sb ? sb : "");
}

void ymp1_array_sort(array *arr) {
    if (arr && arr->size > 1) {
        qsort(arr->data, arr->size, sizeof(char *), cmp_strings);
    }
}

void ymp1_array_unref(array *arr) {
    if (!arr) {
        return;
    }
    for (size_t i = 0; i < arr->size; i++) {
        free(arr->data[i]);
    }
    free(arr->data);
    pthread_mutex_destroy(&arr->lock);
    free(arr);
}

void ymp1_array_pop(array *arr, size_t index) {
    if (!arr || index >= arr->size) {
        return;
    }
    free(arr->data[index]);
    memmove(&arr->data[index], &arr->data[index + 1],
            (arr->size - index - 1) * sizeof(char *));
    arr->size--;
}

bool ymp1_array_has(array *arr, char *item) {
    if (!arr || !item) {
        return false;
    }
    for (size_t i = 0; i < arr->size; i++) {
        if (strcmp(arr->data[i], item) == 0) {
            return true;
        }
    }
    return false;
}

void ymp1_array_remove(array *arr, char *item) {
    if (!arr || !item) {
        return;
    }
    for (size_t i = 0; i < arr->size; i++) {
        if (strcmp(arr->data[i], item) == 0) {
            ymp1_array_pop(arr, i);
            return;
        }
    }
}

/* Logging and error mapping */
void ymp1_print(char *msg) {
    ymp1b_log(0, msg ? msg : "");
}

void ymp1_warning(char *msg) {
    ymp1b_log(2, msg ? msg : "");
}

void ymp1_debug(char *msg) {
    ymp1b_log(1, msg ? msg : "");
}

void ymp1_debug_fn(char *message) {
    ymp1_debug(message);
}

void ymp1_info(char *msg) {
    ymp1b_log(3, msg ? msg : "");
}

void ymp1_print_stderr(char *msg) {
    fputs(msg ? msg : "", stderr);
}

void ymp1_warning_fn(char *message) {
    ymp1_warning(message);
}

void ymp1_info_fn(char *message) {
    ymp1_info(message);
}

void ymp1_logger_init(void) {
}

void ymp1_set_terminal_title(char *message) {
    if (message) {
        printf("\033]0;%s\007", message);
        fflush(stdout);
    }
}

void ymp1_print_fn(const gchar *message, gboolean new_line, gboolean err) {
    FILE *out = err ? stderr : stdout;
    if (message) {
        fputs(message, out);
    }
    if (new_line) {
        fputc('\n', out);
    }
    fflush(out);
}

void ymp1_error(int status) {
    ymp1b_error(status);
}

void ymp1_error_add(char *message) {
    ymp1b_error_add(message ? message : "");
}

gboolean ymp1_has_error(void) {
    return ymp1b_has_error() ? TRUE : FALSE;
}

/* String, file and process helpers */
gchar *ymp1_readfile(const gchar *path) {
    return ymp1b_readfile(path);
}

gchar *ymp1_readfile_byte(const gchar *path, guint64 n) {
    if (!path || !ymp1_isfile(path)) {
        return xstrdup("");
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        return xstrdup("");
    }
    guint64 size = (guint64) st.st_size;
    if (size == 0 || (n != 0 && size < n)) {
        return xstrdup("");
    }
    if (n == 0) {
        n = size;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return xstrdup("");
    }
    char *buf = calloc((size_t) n + 1, sizeof(char));
    if (!buf) {
        fclose(fp);
        return xstrdup("");
    }
    size_t got = fread(buf, 1, (size_t) n, fp);
    buf[got] = '\0';
    fclose(fp);
    return buf;
}

gchar *ymp1_readfile_cached(const gchar *path) {
    return ymp1b_readfile_cached(path);
}

gchar *ymp1_readfile_raw(const gchar *path) {
    return ymp1b_readfile_raw(path);
}

void ymp1_file_cache_reset(void) {
    ymp1b_file_cache_reset();
}

void ymp1_writefile(const gchar *path, const gchar *ctx) {
    ymp1b_writefile(path, ctx);
}

gchar *ymp1_trim(const gchar *data) {
    return ymp1b_trim(data);
}

gint ymp1_count_tab(const gchar *data) {
    if (!data) {
        return 0;
    }
    int cnt = 0;
    while (data[cnt] == ' ') {
        cnt++;
    }
    return cnt;
}

gchar *ymp1_join(const gchar *f, gchar **arr, gint len) {
    if (!f || !arr) {
        return xstrdup("");
    }
    if (len < 0) {
        len = 0;
        while (arr[len]) {
            len++;
        }
    }
    size_t total = 1;
    for (int i = 0; i < len && arr[i]; i++) {
        total += strlen(arr[i]) + strlen(f);
    }
    char *ret = calloc(total + 1, sizeof(char));
    if (!ret) {
        return NULL;
    }
    for (int i = 0; i < len && arr[i]; i++) {
        if (i > 0) {
            strcat(ret, f);
        }
        strcat(ret, arr[i]);
    }
    return ret;
}

gboolean ymp1_startswith(const gchar *data, const gchar *f) {
    if (!data || !f) {
        return FALSE;
    }
    return strncmp(data, f, strlen(f)) == 0 ? TRUE : FALSE;
}

gboolean ymp1_endswith(const gchar *data, const gchar *f) {
    if (!data || !f) {
        return FALSE;
    }
    size_t dl = strlen(data);
    size_t fl = strlen(f);
    if (fl > dl) {
        return FALSE;
    }
    return strcmp(data + dl - fl, f) == 0 ? TRUE : FALSE;
}

gchar *ymp1_url_encode(const gchar *url) {
    if (!url) {
        return NULL;
    }
    size_t len = strlen(url);
    char *ret = calloc(len * 3 + 1, sizeof(char));
    if (!ret) {
        return NULL;
    }
    size_t j = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char) url[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            ret[j++] = (char) c;
        } else {
            snprintf(ret + j, 4, "%%%02X", c);
            j += 3;
        }
    }
    ret[j] = '\0';
    return ret;
}

gchar *ymp1_url_decode(const gchar *url) {
    if (!url) {
        return NULL;
    }
    size_t len = strlen(url);
    char *ret = calloc(len + 1, sizeof(char));
    if (!ret) {
        return NULL;
    }
    size_t j = 0;
    for (size_t i = 0; i < len; i++) {
        if (url[i] == '%' && i + 2 < len &&
            isxdigit((unsigned char) url[i + 1]) &&
            isxdigit((unsigned char) url[i + 2])) {
            char hex[3] = { url[i + 1], url[i + 2], '\0' };
            ret[j++] = (char) strtol(hex, NULL, 16);
            i += 2;
        } else {
            ret[j++] = url[i];
        }
    }
    ret[j] = '\0';
    return ret;
}

void ymp1_csort(gchar **arr, gint len) {
    if (arr && len > 1) {
        qsort(arr, (size_t) len, sizeof(char *), cmp_strings);
    }
}

gchar **ymp1_ssplit(const gchar *data, const gchar *f, gint *result_length1) {
    int n = 0;
    if (result_length1) {
        *result_length1 = 0;
    }
    if (!data || !f || data[0] == '\0') {
        return NULL;
    }
    if (f[0] == '\0' || strstr(data, f) == NULL) {
        char **ret = calloc(2, sizeof(char *));
        if (!ret) {
            return NULL;
        }
        ret[0] = strdup(data);
        if (result_length1) {
            *result_length1 = 1;
        }
        return ret;
    }
    array *a = array_new();
    if (!a) {
        return NULL;
    }
    const char *p = data;
    size_t flen = strlen(f);
    for (;;) {
        const char *q = strstr(p, f);
        size_t len = q ? (size_t) (q - p) : strlen(p);
        if (len > 0) {
            char *part = calloc(len + 1, sizeof(char));
            if (part) {
                memcpy(part, p, len);
                array_add(a, part);
                free(part);
            }
        }
        if (!q) {
            break;
        }
        p = q + flen;
    }
    char **ret = ymp1_array_get(a, &n);
    ymp1_array_unref(a);
    if (result_length1) {
        *result_length1 = n;
    }
    return ret;
}

gchar *ymp1_sbasename(const gchar *path) {
    if (!path || path[0] == '\0') {
        return xstrdup("");
    }
    int count = 0;
    char **parts = ymp1_ssplit(path, "/", &count);
    char *ret = xstrdup((count > 0 && parts && parts[count - 1])
                            ? parts[count - 1]
                            : "");
    if (parts) {
        for (int i = 0; i < count; i++) {
            free(parts[i]);
        }
        free(parts);
    }
    return ret;
}

gchar *ymp1_sdirname(const gchar *path) {
    if (!path || path[0] == '\0') {
        return xstrdup("");
    }
    int count = 0;
    char **parts = ymp1_ssplit(path, "/", &count);
    size_t total = 2;
    for (int i = 0; i + 1 < count; i++) {
        total += strlen(parts[i]) + 1;
    }
    if (path[0] == '/') {
        total += 1;
    }
    char *ret = calloc(total + 1, sizeof(char));
    if (!ret) {
        for (int i = 0; i < count; i++) {
            free(parts[i]);
        }
        free(parts);
        return NULL;
    }
    if (path[0] == '/') {
        strcat(ret, "/");
    }
    for (int i = 0; i + 1 < count; i++) {
        strcat(ret, parts[i]);
        strcat(ret, "/");
    }
    if (parts) {
        for (int i = 0; i < count; i++) {
            free(parts[i]);
        }
        free(parts);
    }
    return ret;
}

gint *ymp1_sindex(const gchar *f, gchar **arr, gint len, gint *result_length1) {
    if (result_length1) {
        *result_length1 = 0;
    }
    if (!f || !arr) {
        return NULL;
    }
    if (len < 0) {
        len = 0;
        while (arr[len]) {
            len++;
        }
    }
    int count = 0;
    for (int i = 0; i < len; i++) {
        if (arr[i] && strcmp(arr[i], f) == 0) {
            count++;
        }
    }
    if (count == 0) {
        return NULL;
    }
    int *ret = calloc((size_t) count, sizeof(int));
    int n = 0;
    for (int i = 0; i < len; i++) {
        if (arr[i] && strcmp(arr[i], f) == 0) {
            ret[n++] = i;
        }
    }
    if (result_length1) {
        *result_length1 = n;
    }
    return ret;
}

gchar **ymp1_uniq(gchar **arr, gint len, gint *result_length1) {
    if (result_length1) {
        *result_length1 = 0;
    }
    if (!arr) {
        return NULL;
    }
    if (len < 0) {
        len = 0;
        while (arr[len]) {
            len++;
        }
    }
    array *a = array_new();
    for (int i = 0; i < len; i++) {
        if (arr[i] && !ymp1_array_has(a, arr[i])) {
            ymp1_array_add(a, arr[i]);
        }
    }
    int n = 0;
    char **ret = ymp1_array_get(a, &n);
    ymp1_array_unref(a);
    if (result_length1) {
        *result_length1 = n;
    }
    return ret;
}

gchar *ymp1_run_printf(gchar *format, ...) {
    if (!format) {
        return xstrdup("");
    }
    va_list ap;
    va_start(ap, format);
    va_list ap2;
    va_copy(ap2, ap);
    int size = vsnprintf(NULL, 0, format, ap);
    va_end(ap);
    if (size < 0) {
        va_end(ap2);
        return xstrdup("");
    }
    char *ret = calloc((size_t) size + 1, sizeof(char));
    if (ret) {
        vsnprintf(ret, (size_t) size + 1, format, ap2);
    }
    va_end(ap2);
    return ret;
}

gchar *ymp1_colorize(const gchar *msg, gint color) {
    (void) color;
    return xstrdup(msg ? msg : "");
}

void ymp1_brainfuck(const gchar *code, gint size) {
    (void) code;
    (void) size;
}

gboolean ymp1_filesize_placeholder(void);
guint64 ymp1_filesize(const gchar *path) {
    struct stat st;
    if (!path || stat(path, &st) != 0) {
        return 0;
    }
    return (guint64) st.st_size;
}

void ymp1_fs_sync(void) {
    sync();
}

static int mkdir_p(const char *path) {
    if (!path || path[0] == '\0') {
        return -1;
    }
    char *copy = strdup(path);
    if (!copy) {
        return -1;
    }
    char *p = copy;
    if (*p == '/') {
        p++;
    }
    for (; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(copy, 0755) != 0 && errno != EEXIST) {
                free(copy);
                return -1;
            }
            *p = '/';
        }
    }
    int rc = 0;
    if (mkdir(copy, 0755) != 0 && errno != EEXIST) {
        rc = -1;
    }
    free(copy);
    return rc;
}

void ymp1_create_dir(const gchar *path) {
    mkdir_p(path);
}

gboolean ymp1_isdir(const gchar *path) {
    if (!path) {
        return FALSE;
    }
    struct stat st;
    if (lstat(path, &st) != 0 || S_ISLNK(st.st_mode)) {
        return FALSE;
    }
    return S_ISDIR(st.st_mode) ? TRUE : FALSE;
}

gboolean ymp1_isfile(const gchar *path) {
    if (!path) {
        return FALSE;
    }
    struct stat st;
    if (lstat(path, &st) != 0) {
        return FALSE;
    }
    return ymp1_isdir(path) ? FALSE : TRUE;
}

gboolean ymp1_issymlink(const gchar *path) {
    struct stat st;
    return path && lstat(path, &st) == 0 && S_ISLNK(st.st_mode) ? TRUE : FALSE;
}

gboolean ymp1_isexists(const gchar *path) {
    return path && access(path, F_OK) == 0 ? TRUE : FALSE;
}

gboolean ymp1_iself(const gchar *path) {
    if (!path) {
        return FALSE;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return FALSE;
    }
    unsigned char magic[4] = { 0 };
    size_t n = fread(magic, 1, sizeof(magic), fp);
    fclose(fp);
    return n == 4 && magic[0] == 0x7f && magic[1] == 'E' &&
                   magic[2] == 'L' && magic[3] == 'F'
               ? TRUE
               : FALSE;
}

gboolean ymp1_is64bit(const gchar *path) {
    if (!path) {
        return FALSE;
    }
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return FALSE;
    }
    unsigned char hdr[5] = { 0 };
    size_t n = fread(hdr, 1, sizeof(hdr), fp);
    fclose(fp);
    return n == 5 && hdr[4] == 2 ? TRUE : FALSE;
}

void ymp1_cd(const gchar *path) {
    if (!path) {
        return;
    }
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        if (mkdir(path, 0777) != 0) {
            return;
        }
    }
    if (chdir(path) != 0) {
        /* ignore */
    }
}

gint ymp1_remove(const gchar *path) {
    if (!path) {
        return -1;
    }
    return unlink(path) == 0 ? 0 : -1;
}

gint ymp1_rmdir(const gchar *path) {
    if (!path) {
        return -1;
    }
    return rmdir(path) == 0 ? 0 : -1;
}

gint ymp1_remove_dir(const gchar *path) {
    if (!ymp1_isdir(path)) {
        return 0;
    }
    return rmdir(path) == 0 ? 0 : -1;
}

gint ymp1_remove_file(const gchar *path) {
    if (!ymp1_isfile(path)) {
        return 0;
    }
    return unlink(path) == 0 ? 0 : -1;
}

gint ymp1_remove_all(const gchar *path) {
    ymp1b_remove_all(path);
    return 0;
}

void ymp1_move_file(const gchar *src, const gchar *desc) {
    ymp1b_move_file(src, desc);
}

void ymp1_copy_file(const gchar *src, const gchar *desc) {
    ymp1b_copy_file(src, desc);
}

gchar **ymp1_listdir(const gchar *path, gint *result_length1) {
    int n = 0;
    char **ret = ymp1b_listdir(path, &n);
    if (result_length1) {
        *result_length1 = n;
    }
    return ret;
}

gchar **ymp1_find(const gchar *path, gint *result_length1) {
    int n = 0;
    char **ret = ymp1b_find(path, &n);
    if (result_length1) {
        *result_length1 = n;
    }
    return ret;
}

gchar *ymp1_sreadlink(const gchar *path) {
    return ymp1b_sreadlink(path);
}

gchar *ymp1_srealpath(const gchar *path) {
    if (!path || path[0] == '\0' || strcmp(path, "/") == 0) {
        return xstrdup("/");
    }
    char *resolved = NULL;
    if (path[0] != '/' || strstr(path, "/../") != NULL) {
        resolved = realpath(path, NULL);
    }
    if (!resolved || resolved[0] == '\0') {
        free(resolved);
        return xstrdup(path);
    }
    return resolved;
}

gchar *ymp1_p_realpath(const gchar *path) {
    return ymp1_srealpath(path);
}

gchar *ymp1_safedir(const gchar *dir) {
    return xstrdup(dir ? dir : "");
}

gboolean ymp1_is_empty_dir(const gchar *path) {
    DIR *dir = path ? opendir(path) : NULL;
    if (!dir) {
        return FALSE;
    }
    struct dirent *ent;
    bool empty = true;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") != 0 && strcmp(ent->d_name, "..") != 0) {
            empty = false;
            break;
        }
    }
    closedir(dir);
    return empty ? TRUE : FALSE;
}

gchar *ymp1_get_content_type(const gchar *path) {
    const char *slash = path ? strrchr(path, '.') : NULL;
    if (!slash) {
        return xstrdup("application/octet-stream");
    }
    if (strcmp(slash, ".txt") == 0 || strcmp(slash, ".md") == 0) {
        return xstrdup("text/plain");
    }
    if (strcmp(slash, ".yaml") == 0 || strcmp(slash, ".yml") == 0) {
        return xstrdup("text/yaml");
    }
    if (strcmp(slash, ".zip") == 0) {
        return xstrdup("application/zip");
    }
    if (strcmp(slash, ".ymp") == 0) {
        return xstrdup("application/x-ymp");
    }
    return xstrdup("application/octet-stream");
}

gchar *ymp1_calculate_sha1sum(const gchar *path) {
    return ymp1b_calculate_hash(2, path);
}

gchar *ymp1_calculate_sha256sum(const gchar *path) {
    return ymp1b_calculate_hash(1, path);
}

gchar *ymp1_calculate_md5sum(const gchar *path) {
    return ymp1b_calculate_hash(3, path);
}

gchar *ymp1_calculate_checksum(const gchar *path, GChecksumType type) {
    int ymp_type = 1;
    switch ((int) type) {
    case 0:
        ymp_type = 3;
        break;
    case 1:
        ymp_type = 2;
        break;
    case 2:
        ymp_type = 1;
        break;
    case 3:
        ymp_type = 0;
        break;
    default:
        ymp_type = 1;
        break;
    }
    return ymp1b_calculate_hash(ymp_type, path);
}

gint ymp1_run_args(gchar **args, gint args_length1) {
    if (!args) {
        return 1;
    }
    int len = args_length1;
    if (len < 0) {
        len = 0;
        while (args[len]) {
            len++;
        }
    }
    char **tmp = calloc((size_t) len + 1, sizeof(char *));
    if (!tmp) {
        return 1;
    }
    for (int i = 0; i < len; i++) {
        tmp[i] = args[i];
    }
    int status = ymp1b_run_args(tmp, false);
    free(tmp);
    return status;
}

gint ymp1_run_args_silent(gchar **args, gint args_length1) {
    if (!args) {
        return 1;
    }
    int len = args_length1;
    if (len < 0) {
        len = 0;
        while (args[len]) {
            len++;
        }
    }
    char **tmp = calloc((size_t) len + 1, sizeof(char *));
    if (!tmp) {
        return 1;
    }
    for (int i = 0; i < len; i++) {
        tmp[i] = args[i];
    }
    int status = ymp1b_run_args(tmp, true);
    free(tmp);
    return status;
}

gint ymp1_run(const gchar *command) {
    if (!command) {
        return 1;
    }
    char *cmd = strdup(command);
    if (!cmd) {
        return 1;
    }
    char *args[] = { (char *) "/bin/sh", (char *) "-c", cmd, NULL };
    int status = ymp1b_run_args(args, false);
    free(cmd);
    return status;
}

gint ymp1_run_silent(const gchar *command) {
    if (!command) {
        return 1;
    }
    char *cmd = strdup(command);
    if (!cmd) {
        return 1;
    }
    char *args[] = { (char *) "/bin/sh", (char *) "-c", cmd, NULL };
    int status = ymp1b_run_args(args, true);
    free(cmd);
    return status;
}

gchar *ymp1_getoutput(const gchar *command) {
    return ymp1b_getoutput(command);
}

gboolean ymp1_fetch(const gchar *url, const gchar *path) {
    return ymp1b_fetch(url, path) == 0 ? TRUE : FALSE;
}

gchar *ymp1_fetch_string(const gchar *url) {
    if (!url) {
        return NULL;
    }
    char tmp[] = "/tmp/ymp1-fetch-XXXXXX";
    int fd = mkstemp(tmp);
    if (fd < 0) {
        return NULL;
    }
    close(fd);
    unlink(tmp);
    if (ymp1b_fetch(url, tmp) != 0) {
        return NULL;
    }
    char *data = ymp1b_readfile(tmp);
    unlink(tmp);
    return data;
}

void ymp1_load_plugin(const gchar *path) {
    ymp1b_load_plugin(path);
}

void ymp1_single_instance(void) {
    ymp1b_single_instance();
}

gchar *ymp1_which(const gchar *cmd) {
    return ymp1b_which(cmd);
}

gint ymp1_get_uid_by_user(const gchar *username) {
    struct passwd *pw = username ? getpwnam(username) : NULL;
    return pw ? (gint) pw->pw_uid : -1;
}

void ymp1_switch_user(const gchar *username) {
    struct passwd *pw = username ? getpwnam(username) : NULL;
    if (pw) {
        setgid(pw->pw_gid);
        setuid(pw->pw_uid);
    }
}

gboolean ymp1_is_root(void) {
    return geteuid() == 0 ? TRUE : FALSE;
}

gint ymp1_sandbox(const gchar *type, gchar **args, gint args_length1) {
    (void) type;
    (void) args;
    (void) args_length1;
    return 0;
}

void ymp1_skeleton_daemon(void) {
    pid_t pid = fork();
    if (pid > 0) {
        _exit(0);
    }
    if (pid == 0) {
        setsid();
    }
}

void ymp1_tty_size_init(void) {
}

gint ymp1_get_tty_width(void) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
        return ws.ws_col;
    }
    return 80;
}

gint ymp1_get_tty_height(void) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0) {
        return ws.ws_row;
    }
    return 24;
}

void ymp1_block_sigint(void) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigprocmask(SIG_BLOCK, &set, NULL);
}

void ymp1_unblock_sigint(void) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigprocmask(SIG_UNBLOCK, &set, NULL);
}

gint ymp1_fork(void) {
    return (gint) fork();
}

glong ymp1_get_epoch(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (glong) (tv.tv_sec * 1000000L + tv.tv_usec);
}

void ymp1_freeze(void) {
    sync();
}

gboolean ymp1_is_oem_available(void) {
    return TRUE;
}

gboolean ymp1_usr_is_merged(void) {
    struct stat a;
    struct stat b;
    if (stat("/bin", &a) == 0 && stat("/usr/bin", &b) == 0) {
        return (a.st_dev == b.st_dev && a.st_ino == b.st_ino) ? TRUE : FALSE;
    }
    return FALSE;
}

gboolean ymp1_yesno(const gchar *message) {
    if (message) {
        printf("%s [y/N] ", message);
        fflush(stdout);
    }
    char buf[16] = { 0 };
    if (!fgets(buf, sizeof(buf), stdin)) {
        return FALSE;
    }
    return (buf[0] == 'y' || buf[0] == 'Y') ? TRUE : FALSE;
}

void ymp1_print_array(gchar **arr, gint len) {
    if (!arr) {
        return;
    }
    if (len < 0) {
        len = 0;
        while (arr[len]) {
            len++;
        }
    }
    for (int i = 0; i < len; i++) {
        ymp1_print_fn(arr[i], TRUE, FALSE);
    }
}

void ymp1_shitcat(const gchar *data) {
    if (data) {
        ymp1_print_fn(data, FALSE, FALSE);
    }
}

void ymp1_print_with_amogus(const gchar *data) {
    ymp1_shitcat(data);
}

gint ymp1_deb_extract(const gchar *debfile, const gchar *output) {
    return ymp1b_deb_extract(debfile, output) ? 0 : 1;
}

gint ymp1_deb_create(const gchar *fpath, const gchar *output) {
    return ymp1b_deb_create(fpath, output) ? 0 : 1;
}

gint ymp1_debian_convert(const gchar *file) {
    return ymp1b_debian_convert(file) ? 0 : 1;
}

gint ymp1_debian_update_catalog(void) {
    return ymp1b_debian_update_catalog() ? 0 : 1;
}

gchar *ymp1_find_debian_pkgname_from_catalog(const gchar *fname) {
    return ymp1b_find_debian_pkgname(fname);
}

void ymp1_create_debian_metadata(const gchar *path) {
    ymp1b_create_debian_metadata(path);
}

gint ymp1_start_httpd(void) {
    char *args[] = { NULL };
    return ymp1b_run_operation("httpd", args);
}

void ymp1_sign_file(const gchar *path) {
    ymp1b_gpg_sign_file(path);
}

void ymp1_gpg_export_file(const gchar *path) {
    ymp1b_gpg_export_file(path);
}

gboolean ymp1_verify_file(const gchar *path) {
    return ymp1b_verify_file(path) ? TRUE : FALSE;
}

void ymp1_add_gpg_key(const gchar *path, const gchar *name) {
    ymp1b_gpg_add_key(path, name);
}

void ymp1_sign_elf(const gchar *path) {
    ymp1b_sign_elf(path);
}

gboolean ymp1_verify_elf(const gchar *path) {
    return ymp1b_verify_elf(path) ? TRUE : FALSE;
}

typedef struct {
    int kind; /* 0 = operation, 1 = script */
    char *op;
    char **args;
    size_t argc;
    char *script;
} LegacyJob;

static LegacyJob *legacy_jobs = NULL;
static size_t legacy_job_count = 0;
static size_t legacy_job_cap = 0;
static LegacyJob *legacy_backup = NULL;
static size_t legacy_backup_count = 0;
static size_t legacy_backup_cap = 0;

static void legacy_job_clear(LegacyJob *job) {
    if (!job) {
        return;
    }
    free(job->op);
    for (size_t i = 0; i < job->argc; i++) {
        free(job->args[i]);
    }
    free(job->args);
    free(job->script);
    memset(job, 0, sizeof(*job));
}

static void legacy_jobs_clear(LegacyJob **jobs, size_t *count, size_t *cap) {
    if (jobs && *jobs) {
        for (size_t i = 0; i < *count; i++) {
            legacy_job_clear(&(*jobs)[i]);
        }
        free(*jobs);
    }
    if (jobs) {
        *jobs = NULL;
    }
    if (count) {
        *count = 0;
    }
    if (cap) {
        *cap = 0;
    }
}

static LegacyJob *legacy_job_push(LegacyJob **jobs, size_t *count, size_t *cap) {
    if (*count >= *cap) {
        size_t new_cap = *cap ? *cap * 2 : 8;
        LegacyJob *tmp = realloc(*jobs, new_cap * sizeof(LegacyJob));
        if (!tmp) {
            return NULL;
        }
        *jobs = tmp;
        *cap = new_cap;
    }
    LegacyJob *job = &(*jobs)[(*count)++];
    memset(job, 0, sizeof(*job));
    return job;
}

static void legacy_job_clone(const LegacyJob *src, LegacyJob *dst) {
    memset(dst, 0, sizeof(*dst));
    dst->kind = src->kind;
    dst->argc = src->argc;
    if (src->kind == 0) {
        dst->op = src->op ? strdup(src->op) : NULL;
        if (src->argc > 0) {
            dst->args = calloc(src->argc + 1, sizeof(char *));
            if (dst->args) {
                for (size_t i = 0; i < src->argc; i++) {
                    dst->args[i] = src->args[i] ? strdup(src->args[i]) : NULL;
                }
            }
        }
    } else {
        dst->script = src->script ? strdup(src->script) : NULL;
    }
}

static int run_legacy_op(const char *op, gchar **args, gint len) {
    if (!op) {
        return 1;
    }
    int count = len;
    if (count < 0) {
        count = 0;
        if (args) {
            while (args[count]) {
                count++;
            }
        }
    }
    char **list = calloc((size_t) count + 1, sizeof(char *));
    if (!list) {
        return 1;
    }
    for (int i = 0; i < count; i++) {
        list[i] = args ? args[i] : NULL;
    }
    int status = ymp1b_run_operation(op, list);
    free(list);
    return status;
}

gint ymp1_ymp_run(void) {
    int status = 0;
    for (size_t i = 0; i < legacy_job_count; i++) {
        LegacyJob *job = &legacy_jobs[i];
        if (job->kind == 0) {
            status = ymp1b_run_operation(job->op, job->args);
        } else {
            status = ymp1b_run_script(job->script);
        }
        if (status > 0) {
            break;
        }
    }
    legacy_jobs_clear(&legacy_jobs, &legacy_job_count, &legacy_job_cap);
    return status;
}

void ymp1_add_process(const gchar *type, gchar **args, gint args_length1) {
    if (!type) {
        return;
    }
    LegacyJob *job = legacy_job_push(&legacy_jobs, &legacy_job_count, &legacy_job_cap);
    if (!job) {
        return;
    }
    job->kind = 0;
    job->op = strdup(type);
    int count = args_length1;
    if (count < 0) {
        count = 0;
        if (args) {
            while (args[count]) {
                count++;
            }
        }
    }
    if (count < 0) {
        count = 0;
    }
    job->argc = (size_t) count;
    job->args = calloc((size_t) count + 1, sizeof(char *));
    for (int i = 0; args && i < count; i++) {
        job->args[i] = args[i] ? strdup(args[i]) : NULL;
    }
}

void ymp1_add_script(const gchar *data) {
    LegacyJob *job = legacy_job_push(&legacy_jobs, &legacy_job_count, &legacy_job_cap);
    if (!job) {
        return;
    }
    job->kind = 1;
    job->script = data ? strdup(data) : strdup("");
}

static void legacy_copy_jobs(LegacyJob **dst, size_t *dst_count, size_t *dst_cap,
                             LegacyJob *src, size_t src_count) {
    *dst = NULL;
    *dst_count = 0;
    *dst_cap = 0;
    for (size_t i = 0; i < src_count; i++) {
        LegacyJob *job = legacy_job_push(dst, dst_count, dst_cap);
        if (!job) {
            break;
        }
        legacy_job_clone(&src[i], job);
    }
}

void ymp1_backup_process(void) {
    legacy_jobs_clear(&legacy_backup, &legacy_backup_count, &legacy_backup_cap);
    legacy_copy_jobs(&legacy_backup, &legacy_backup_count, &legacy_backup_cap,
                     legacy_jobs, legacy_job_count);
}

void ymp1_restore_process(void) {
    legacy_jobs_clear(&legacy_jobs, &legacy_job_count, &legacy_job_cap);
    legacy_copy_jobs(&legacy_jobs, &legacy_job_count, &legacy_job_cap,
                     legacy_backup, legacy_backup_count);
}

void ymp1_clear_process(void) {
    legacy_jobs_clear(&legacy_jobs, &legacy_job_count, &legacy_job_cap);
}

gint ymp1_help_main(gchar **args, gint args_length1) {
    return run_legacy_op("help", args, args_length1);
}

gint ymp1_exec_main(gchar **args, gint args_length1) {
    return run_legacy_op("exec", args, args_length1);
}

gint ymp1_clean_main(gchar **args, gint args_length1) {
    return run_legacy_op("clean", args, args_length1);
}

void ymp1_write_version(void) {
    const char *version = ymp1b_get_value("VERSION");
    printf("YMP\n    : Yerli ve Milli Paket Yoneticisi\n");
    if (version) {
        printf("Version: ymp %s\n", version);
    }
    fflush(stdout);
}

gchar *ymp1_get_ld_path(const gchar *dep) {
    if (!dep || dep[0] == '\0') {
        return xstrdup("");
    }
    if (strchr(dep, '/') || ymp1_isfile(dep)) {
        return xstrdup(dep);
    }
    char *destdir = ymp1_get_destdir();
    char *storage = ymp1_get_storage();
    char *manifest = build_string("%sfiles/%s", storage, dep);
    char *data = ymp1_isfile(manifest) ? ymp1b_readfile(manifest) : NULL;
    free(manifest);
    char *result = NULL;
    if (data) {
        char *save = NULL;
        for (char *line = strtok_r(data, "\n", &save); line;
             line = strtok_r(NULL, "\n", &save)) {
            char *space = strchr(line, ' ');
            if (!space) {
                continue;
            }
            char *path = space + 1;
            while (*path == ' ') {
                path++;
            }
            if (!strstr(path, ".so")) {
                continue;
            }
            char *full = build_string("%s%s", destdir, path);
            char *copy = strdup(full);
            if (copy) {
                char *dir = dirname(copy);
                result = xstrdup(dir);
                free(copy);
            }
            free(full);
            if (result) {
                break;
            }
        }
        free(data);
    }
    if (!result) {
        const char *dirs[] = { "/lib", "/lib64", "/usr/lib", "/usr/lib64",
                               "/usr/local/lib", NULL };
        for (size_t i = 0; dirs[i] && !result; i++) {
            char *candidate = build_string("lib%s.so", dep);
            char *path = build_string("%s/%s", dirs[i], candidate);
            if (ymp1_isfile(path)) {
                result = xstrdup(dirs[i]);
            }
            free(candidate);
            free(path);
        }
    }
    free(storage);
    free(destdir);
    return result ? result : xstrdup("");
}


static const char *legacy_yaml_data(yamlfile *self, const gchar *fdata) {
    if (fdata) {
        return fdata;
    }
    return self ? self->data : NULL;
}

yamlfile *ymp1_yamlfile_new(void) {
    yamlfile *self = calloc(1, sizeof(yamlfile));
    if (self) {
        self->ref_count = 1;
    }
    return self;
}

yamlfile *ymp1_yamlfile_construct(GType object_type) {
    (void) object_type;
    return ymp1_yamlfile_new();
}

void ymp1_yamlfile_load(yamlfile *self, const gchar *path) {
    if (!self) {
        return;
    }
    free(self->data);
    self->data = path ? ymp1b_readfile_raw(path) : NULL;
    if (path && !self->data) {
        self->data = xstrdup("");
    }
}

gchar *ymp1_yamlfile_get(yamlfile *self, const gchar *path) {
    if (!self || self->data == NULL || !path) {
        return xstrdup("");
    }
    char *area = ymp1b_yaml_get_area(self->data, path);
    return area ? area : xstrdup("");
}

gboolean ymp1_yamlfile_has_area(yamlfile *self, const gchar *fdata,
                                const gchar *path) {
    const char *data = legacy_yaml_data(self, fdata);
    return ymp1b_yaml_has_area(data, path) ? TRUE : FALSE;
}

gchar **ymp1_yamlfile_get_area_list(yamlfile *self, const gchar *fdata,
                                    const gchar *path, gint *result_length1) {
    const char *data = legacy_yaml_data(self, fdata);
    int length = 0;
    char **ret = ymp1b_yaml_get_area_list(data, path, &length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

gchar **ymp1_yamlfile_get_area_names(yamlfile *self, const gchar *fdata,
                                     gint *result_length1) {
    int length = 0;
    char **ret = ymp1b_yaml_get_area_names(legacy_yaml_data(self, fdata),
                                           &length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

gchar *ymp1_yamlfile_get_value(yamlfile *self, const gchar *data,
                               const gchar *name) {
    char *ret = ymp1b_yaml_get_value(legacy_yaml_data(self, data), name);
    return ret ? ret : xstrdup("");
}

gchar **ymp1_yamlfile_get_array(yamlfile *self, const gchar *data,
                                const gchar *name, gint *result_length1) {
    int length = 0;
    char **ret = ymp1b_yaml_get_array(legacy_yaml_data(self, data), name, &length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

gchar *ymp1_yamlfile_get_area(yamlfile *self, const gchar *data,
                              const gchar *path) {
    char *ret = ymp1b_yaml_get_area(legacy_yaml_data(self, data), path);
    return ret ? ret : xstrdup("");
}

static const char *legacy_archive_form(int format) {
    switch (format) {
    case 1:
        return "tar";
    case 2:
        return "p7zip";
    case 3:
        return "cpio";
    case 4:
        return "ar";
    default:
        return "zip";
    }
}

static const char *legacy_archive_filter(int filter) {
    switch (filter) {
    case 1:
        return "gzip";
    case 2:
        return "xz";
    default:
        return "none";
    }
}

archive *ymp1_archive_new(void) {
    archive *arch = calloc(1, sizeof(archive));
    if (!arch) {
        return NULL;
    }
    arch->a = ymp1_array_new();
    arch->aformat = 0;
    arch->afilter = 0;
    return arch;
}

void ymp1_archive_unref(archive *arch) {
    if (!arch) {
        return;
    }
    free(arch->archive_path);
    free(arch->target_path);
    if (arch->a) {
        ymp1_array_unref(arch->a);
    }
    free(arch);
}

void ymp1_archive_load(archive *arch, char *path) {
    if (!arch) {
        return;
    }
    free(arch->archive_path);
    arch->archive_path = path ? strdup(path) : NULL;
}

void ymp1_archive_set_target(archive *arch, char *path) {
    if (!arch) {
        return;
    }
    free(arch->target_path);
    arch->target_path = path ? strdup(path) : NULL;
}

void ymp1_archive_add(archive *arch, char *path) {
    if (arch && arch->a && path) {
        ymp1_array_add(arch->a, path);
    }
}

void ymp1_archive_set_type(archive *data, char *form, char *filt) {
    if (!data) {
        return;
    }
    const char *f = form ? form : "zip";
    if (strcmp(f, "tar") == 0) {
        data->aformat = 1;
    } else if (strcmp(f, "p7zip") == 0 || strcmp(f, "7z") == 0) {
        data->aformat = 2;
    } else if (strcmp(f, "cpio") == 0) {
        data->aformat = 3;
    } else if (strcmp(f, "ar") == 0) {
        data->aformat = 4;
    } else {
        data->aformat = 0;
    }
    const char *filter = filt ? filt : "none";
    if (strcmp(filter, "gzip") == 0 || strcmp(filter, "gz") == 0) {
        data->afilter = 1;
    } else if (strcmp(filter, "xz") == 0) {
        data->afilter = 2;
    } else {
        data->afilter = 0;
    }
}

int ymp1_archive_is_archive(archive *arch, char *path) {
    (void) arch;
    if (!path) {
        return 0;
    }
    return ymp1b_archive_is_archive(path);
}

char **ymp1_archive_list_files(archive *arch, int *len) {
    if (len) {
        *len = 0;
    }
    if (!arch || !arch->archive_path) {
        return NULL;
    }
    int count = 0;
    char **ret = ymp1b_archive_list_files(arch->archive_path, &count);
    if (len) {
        *len = count;
    }
    return ret;
}

char *ymp1_archive_readfile(archive *arch, char *path) {
    if (!arch || !arch->archive_path || !path) {
        return NULL;
    }
    return ymp1b_archive_readfile(arch->archive_path, path);
}

void ymp1_archive_extract_all(archive *arch) {
    if (!arch || !arch->archive_path) {
        return;
    }
    const char *target = arch->target_path ? arch->target_path : ".";
    ymp1b_archive_extract_all(arch->archive_path, target);
}

void ymp1_archive_extract(archive *arch, char *path) {
    if (!arch || !arch->archive_path || !path) {
        return;
    }
    const char *target = arch->target_path ? arch->target_path : ".";
    ymp1b_archive_extract(arch->archive_path, target, path);
}

void ymp1_archive_create_archive(archive *arch) {
    if (!arch || !arch->archive_path) {
        return;
    }
    int count = 0;
    char **files = ymp1_array_get(arch->a, &count);
    ymp1b_archive_write(arch->archive_path,
                        legacy_archive_form(arch->aformat),
                        legacy_archive_filter(arch->afilter), files);
    for (int i = 0; i < count; i++) {
        free(files[i]);
    }
    free(files);
}

void ymp1_archive_create(archive *arch) {
    ymp1_archive_create_archive(arch);
}

void ymp1_archive_write(archive *data, const char *outname,
                        const char **filename) {
    if (!outname) {
        return;
    }
    size_t count = 0;
    if (filename) {
        while (filename[count]) {
            count++;
        }
    }
    char **files = calloc(count + 1, sizeof(char *));
    if (!files) {
        return;
    }
    for (size_t i = 0; i < count; i++) {
        files[i] = (char *) filename[i];
    }
    const char *form = data ? legacy_archive_form(data->aformat) : "zip";
    const char *filt = data ? legacy_archive_filter(data->afilter) : "none";
    ymp1b_archive_write(outname, form, filt, files);
    free(files);
}

jobs *ymp1_jobs_new(void) {
    jobs *j = calloc(1, sizeof(jobs));
    if (!j) {
        return NULL;
    }
    j->max = 32;
    j->parallel = 1;
    j->jobs = calloc((size_t) j->max, sizeof(job));
    if (!j->jobs) {
        free(j);
        return NULL;
    }
    pthread_cond_init(&j->cond, NULL);
    return j;
}

void ymp1_jobs_unref(jobs *j) {
    if (!j) {
        return;
    }
    free(j->jobs);
    pthread_cond_destroy(&j->cond);
    free(j);
}

void ymp1_jobs_add(jobs *j, void (*callback)(void *, ...), void *ctx,
                   void *args, ...) {
    if (!j || !callback) {
        return;
    }
    if (j->total >= j->max) {
        int new_max = j->max + 32;
        job *tmp = realloc(j->jobs, (size_t) new_max * sizeof(job));
        if (!tmp) {
            return;
        }
        j->jobs = tmp;
        j->max = new_max;
    }
    job *entry = &j->jobs[j->total];
    entry->callback = callback;
    entry->ctx = ctx;
    entry->args = args;
    entry->id = j->total;
    j->total++;
    j->current++;
}

void ymp1_jobs_run(jobs *j) {
    if (!j) {
        return;
    }
    for (int i = 0; i < j->total; i++) {
        job *entry = &j->jobs[i];
        if (entry->callback) {
            entry->callback(entry->ctx, entry->args);
        }
        j->finished++;
        if (j->current > 0) {
            j->current--;
        }
    }
}


static char *legacy_normalize_metadata(const char *input, bool *found_area,
                                       bool *is_source) {
    if (found_area) {
        *found_area = false;
    }
    if (is_source) {
        *is_source = false;
    }
    if (!input) {
        return NULL;
    }
    char *cur = strdup(input);
    if (!cur) {
        return NULL;
    }
    if (ymp1b_yaml_has_area(cur, "ymp")) {
        char *area = ymp1b_yaml_get_area(cur, "ymp");
        if (area) {
            free(cur);
            cur = area;
        }
    }
    if (ymp1b_yaml_has_area(cur, "source")) {
        char *area = ymp1b_yaml_get_area(cur, "source");
        if (area) {
            free(cur);
            cur = area;
            if (found_area) {
                *found_area = true;
            }
            if (is_source) {
                *is_source = true;
            }
        }
    } else if (ymp1b_yaml_has_area(cur, "package")) {
        char *area = ymp1b_yaml_get_area(cur, "package");
        if (area) {
            free(cur);
            cur = area;
            if (found_area) {
                *found_area = true;
            }
            if (is_source) {
                *is_source = false;
            }
        }
    }
    return cur;
}

static package *legacy_package_alloc(void) {
    package *self = calloc(1, sizeof(package));
    if (!self) {
        return NULL;
    }
    self->ref_count = 1;
    self->priv = calloc(1, sizeof(LegacyPackagePriv));
    if (!self->priv) {
        free(self);
        return NULL;
    }
    return self;
}

static void legacy_package_clear_fields(package *self) {
    free(self->name);
    free(self->version);
    free(self->repo_address);
    free(self->target);
    self->name = NULL;
    self->version = NULL;
    self->repo_address = NULL;
    self->target = NULL;
    if (self->dependencies) {
        for (gint i = 0; i < self->dependencies_length1; i++) {
            free(self->dependencies[i]);
        }
        free(self->dependencies);
        self->dependencies = NULL;
    }
    self->dependencies_length1 = 0;
    LegacyPackagePriv *priv = (LegacyPackagePriv *) self->priv;
    if (priv) {
        free(priv->metadata);
        free(priv->files);
        free(priv->links);
        free(priv->path);
        memset(priv, 0, sizeof(*priv));
    }
}

static bool legacy_package_apply(package *self, const char *metadata,
                                 bool is_source, const char *files,
                                 const char *links, const char *path) {
    if (!self) {
        return false;
    }
    legacy_package_clear_fields(self);
    LegacyPackagePriv *priv = (LegacyPackagePriv *) self->priv;
    if (!metadata) {
        self->is_source = is_source;
        return false;
    }
    bool found = false;
    bool source = is_source;
    char *norm = legacy_normalize_metadata(metadata, &found, &source);
    if (!norm) {
        return false;
    }
    if (found) {
        self->is_source = source;
    } else {
        self->is_source = is_source;
    }
    priv->metadata = norm;
    priv->files = files ? strdup(files) : NULL;
    priv->links = links ? strdup(links) : NULL;
    priv->path = path ? strdup(path) : NULL;
    self->name = ymp1b_yaml_get_value(norm, "name");
    if (!self->name) {
        self->name = xstrdup("");
    }
    self->version = ymp1b_yaml_get_value(norm, "version");
    if (!self->version) {
        self->version = xstrdup("");
    }
    char *rel = ymp1b_yaml_get_value(norm, "release");
    self->release = (rel && strlen(rel) > 0) ? atoi(rel) : 0;
    free(rel);
    int count = 0;
    self->dependencies = ymp1b_yaml_get_array(norm, "depends", &count);
    self->dependencies_length1 = count;
    return true;
}

package *ymp1_package_new(void) {
    return legacy_package_alloc();
}

package *ymp1_package_construct(GType object_type) {
    (void) object_type;
    return legacy_package_alloc();
}

void ymp1_package_load_from_data(package *self, const gchar *metadata) {
    legacy_package_apply(self, metadata, self ? self->is_source : false,
                         NULL, NULL, NULL);
}

void ymp1_package_set_pkgarea(package *self, const gchar *area,
                              gboolean is_src) {
    if (!self || !area) {
        return;
    }
    legacy_package_apply(self, area, is_src ? true : false, NULL, NULL, NULL);
}

void ymp1_package_load_from_archive(package *self, const gchar *path) {
    if (!self || !path) {
        return;
    }
    char *files = NULL;
    char *links = NULL;
    bool source = false;
    char *metadata = ymp1b_package_archive_metadata(path, &files, &links, &source);
    if (metadata) {
        legacy_package_apply(self, metadata, source, files, links, path);
    }
    free(metadata);
    free(files);
    free(links);
}

void ymp1_package_load(package *self, const gchar *path) {
    if (!self || !path) {
        return;
    }
    if (ymp1_isfile(path) && ymp1b_archive_is_archive(path)) {
        ymp1_package_load_from_archive(self, path);
        return;
    }
    if (ymp1_isdir(path)) {
        char *meta_path = build_string("%s/metadata.yaml", path);
        char *files_path = build_string("%s/files", path);
        char *links_path = build_string("%s/links", path);
        char *metadata = ymp1b_readfile_raw(meta_path);
        char *files = ymp1_isfile(files_path) ? ymp1b_readfile_raw(files_path) : NULL;
        char *links = ymp1_isfile(links_path) ? ymp1b_readfile_raw(links_path) : NULL;
        if (metadata) {
            legacy_package_apply(self, metadata, self->is_source, files, links, path);
        }
        free(metadata);
        free(files);
        free(links);
        free(meta_path);
        free(files_path);
        free(links_path);
        return;
    }
    char *data = ymp1b_readfile_raw(path);
    if (data) {
        legacy_package_apply(self, data, self->is_source, NULL, NULL, path);
    }
    free(data);
}

static char **legacy_manifest_list(const char *manifest, int *len,
                                   bool files_format) {
    if (len) {
        *len = 0;
    }
    if (!manifest) {
        return NULL;
    }
    array *items = ymp1_array_new();
    char *copy = strdup(manifest);
    if (!copy) {
        ymp1_array_unref(items);
        return NULL;
    }
    char *save = NULL;
    for (char *line = strtok_r(copy, "\n", &save); line;
         line = strtok_r(NULL, "\n", &save)) {
        size_t line_len = strlen(line);
        while (line_len > 0 && (line[line_len - 1] == '\r' ||
                                line[line_len - 1] == ' ')) {
            line[--line_len] = '\0';
        }
        if (line_len == 0) {
            continue;
        }
        if (files_format) {
            char *space = strchr(line, ' ');
            if (space) {
                char *path = space + 1;
                while (*path == ' ') {
                    path++;
                }
                ymp1_array_add(items, path);
            } else {
                ymp1_array_add(items, line);
            }
        } else {
            char *space = strchr(line, ' ');
            if (space) {
                *space = '\0';
            }
            ymp1_array_add(items, line);
        }
    }
    free(copy);
    int count = 0;
    char **ret = ymp1_array_get(items, &count);
    ymp1_array_unref(items);
    if (len) {
        *len = count;
    }
    return ret;
}

gchar **ymp1_package_list_files(package *self, gint *result_length1) {
    LegacyPackagePriv *priv = self ? (LegacyPackagePriv *) self->priv : NULL;
    int length = 0;
    char **ret = priv ? legacy_manifest_list(priv->files, &length, true) : NULL;
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

gchar **ymp1_package_list_links(package *self, gint *result_length1) {
    LegacyPackagePriv *priv = self ? (LegacyPackagePriv *) self->priv : NULL;
    int length = 0;
    char **ret = priv ? legacy_manifest_list(priv->links, &length, false) : NULL;
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

gchar *ymp1_package_get(package *self, const gchar *name) {
    if (!self || !name) {
        return xstrdup("");
    }
    LegacyPackagePriv *priv = (LegacyPackagePriv *) self->priv;
    if (!priv || !priv->metadata) {
        if (strcmp(name, "name") == 0) {
            return xstrdup(self->name ? self->name : "");
        }
        if (strcmp(name, "version") == 0) {
            return xstrdup(self->version ? self->version : "");
        }
        return xstrdup("");
    }
    char *val = ymp1b_yaml_get_value(priv->metadata, name);
    return val ? val : xstrdup("");
}

gchar **ymp1_package_gets(package *self, const gchar *name,
                          gint *result_length1) {
    if (result_length1) {
        *result_length1 = 0;
    }
    if (!self || !name) {
        return NULL;
    }
    LegacyPackagePriv *priv = (LegacyPackagePriv *) self->priv;
    if (!priv || !priv->metadata) {
        return NULL;
    }
    int length = 0;
    char **ret = ymp1b_yaml_get_array(priv->metadata, name, &length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

gboolean ymp1_package_is_unsafe(package *self) {
    if (!self) {
        return FALSE;
    }
    LegacyPackagePriv *priv = (LegacyPackagePriv *) self->priv;
    return ymp1b_package_is_unsafe(priv ? priv->metadata : NULL) ? TRUE : FALSE;
}

gchar *ymp1_package_get_uri(package *self) {
    return ymp1_package_get(self, "uri");
}

void ymp1_package_download(package *self) {
    if (!self) {
        return;
    }
    LegacyPackagePriv *priv = (LegacyPackagePriv *) self->priv;
    if (!priv || !priv->metadata || !self->repo_address) {
        return;
    }
    char *path = ymp1b_package_download_ex(priv->metadata, self->repo_address);
    if (path) {
        free(priv->path);
        priv->path = path;
    }
}

void ymp1_package_download_only(package *self) {
    ymp1_package_download(self);
}

void ymp1_package_extract(package *self) {
    if (!self) {
        return;
    }
    LegacyPackagePriv *priv = (LegacyPackagePriv *) self->priv;
    if (!priv) {
        return;
    }
    if (!priv->path) {
        ymp1_package_download(self);
    }
    if (priv->path) {
        ymp1b_package_extract(priv->path);
    }
}

void ymp1_package_build(package *self) {
    if (!self) {
        return;
    }
    LegacyPackagePriv *priv = (LegacyPackagePriv *) self->priv;
    if (!priv || !priv->path) {
        return;
    }
    char *args[] = { priv->path, NULL };
    ymp1b_run_operation("build", args);
}

gboolean ymp1_package_is_installed(package *self) {
    if (!self || !self->name) {
        return FALSE;
    }
    return ymp1b_package_is_installed_name(self->name) ? TRUE : FALSE;
}

gchar **ymp1_list_installed_packages(gint *result_length1) {
    int length = 0;
    char **ret = ymp1b_list_installed(&length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

package *ymp1_get_installed_package(const gchar *name) {
    if (!name) {
        return NULL;
    }
    char *files = NULL;
    char *links = NULL;
    bool source = false;
    char *metadata = ymp1b_package_installed_metadata(name, &files, &links, &source);
    if (!metadata) {
        return NULL;
    }
    package *pkg = legacy_package_alloc();
    if (!pkg) {
        free(metadata);
        free(files);
        free(links);
        return NULL;
    }
    char *destdir = ymp1_get_destdir();
    char *storage = ymp1_get_storage();
    char *path = build_string("%smetadata/%s.yaml", storage, name);
    legacy_package_apply(pkg, metadata, source, files, links, path);
    free(path);
    free(storage);
    free(destdir);
    free(metadata);
    free(files);
    free(links);
    return pkg;
}

gboolean ymp1_is_installed_package(const gchar *name) {
    return ymp1b_package_is_installed_name(name) ? TRUE : FALSE;
}

gchar **ymp1_get_upgradable_packages(gint *result_length1) {
    int length = 0;
    char **ret = ymp1b_get_upgradable(&length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

gchar **ymp1_resolve_dependencies(gchar **names, gint names_length1,
                                  gint *result_length1) {
    int length = 0;
    char **ret = ymp1b_resolve_packages(names, names_length1, false, &length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

gchar **ymp1_resolve_reverse_dependencies(gchar **names, gint names_length1,
                                          gint *result_length1) {
    int length = 0;
    char **ret = ymp1b_resolve_packages(names, names_length1, true, &length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

static repository *legacy_repository_wrap(void *inner, const char *name,
                                          const char *address) {
    repository *repo = calloc(1, sizeof(repository));
    if (!repo) {
        if (inner) {
            ymp1b_repo_free(inner);
        }
        return NULL;
    }
    repo->ref_count = 1;
    repo->priv = calloc(1, sizeof(LegacyRepositoryPriv));
    if (!repo->priv) {
        if (inner) {
            ymp1b_repo_free(inner);
        }
        free(repo);
        return NULL;
    }
    ((LegacyRepositoryPriv *) repo->priv)->inner = inner;
    repo->name = xstrdup(name);
    repo->address = xstrdup(address);
    return repo;
}

repository *ymp1_repository_new(void) {
    return legacy_repository_wrap(ymp1b_repo_new(), "", "");
}

repository *ymp1_repository_construct(GType object_type) {
    (void) object_type;
    return ymp1_repository_new();
}

void ymp1_repository_load(repository *self, const gchar *repo_name) {
    if (!self || !repo_name) {
        return;
    }
    LegacyRepositoryPriv *priv = (LegacyRepositoryPriv *) self->priv;
    if (!priv) {
        return;
    }
    void *inner = NULL;
    char *address = NULL;
    if (ymp1b_repo_load(&inner, repo_name, &address) == 0) {
        if (priv->inner) {
            ymp1b_repo_free(priv->inner);
        }
        priv->inner = inner;
        free(self->name);
        free(self->address);
        self->name = xstrdup(repo_name);
        self->address = address ? address : xstrdup("");
    } else {
        free(address);
    }
}

repository **ymp1_get_repos(gint *result_length1) {
    if (result_length1) {
        *result_length1 = 0;
    }
    void *pair = ymp1b_load_repo_pair();
    size_t count = ymp1b_repo_pair_len(pair);
    repository **ret = calloc(count + 1, sizeof(repository *));
    if (!ret) {
        ymp1b_repo_pair_free(pair);
        return NULL;
    }
    size_t out = 0;
    for (size_t i = 0; i < count; i++) {
        void *inner = ymp1b_repo_pair_take(pair, i);
        if (!inner) {
            continue;
        }
        char *name = ymp1b_repo_name(inner);
        char *address = ymp1b_repo_uri(inner);
        repository *repo = legacy_repository_wrap(inner, name, address);
        free(name);
        free(address);
        if (repo) {
            ret[out++] = repo;
        }
    }
    ymp1b_repo_pair_free(pair);
    if (result_length1) {
        *result_length1 = (gint) out;
    }
    return ret;
}

static package *legacy_package_from_repo(const char *name, bool source,
                                         bool find_source) {
    if (!name) {
        return NULL;
    }
    char *repo_uri = NULL;
    bool found = false;
    char *metadata = ymp1b_find_repo_metadata_ex(name, source, &repo_uri, &found);
    if (!metadata) {
        free(repo_uri);
        return NULL;
    }
    package *pkg = legacy_package_alloc();
    if (pkg) {
        legacy_package_apply(pkg, metadata, source, NULL, NULL, NULL);
        pkg->is_source = find_source;
        free(pkg->repo_address);
        pkg->repo_address = repo_uri ? repo_uri : xstrdup("");
    } else {
        free(repo_uri);
    }
    free(metadata);
    return pkg;
}

gboolean ymp1_is_available_package(const gchar *name) {
    if (!name) {
        return FALSE;
    }
    bool found = false;
    char *metadata = ymp1b_find_repo_metadata_ex(name, false, NULL, &found);
    free(metadata);
    return found ? TRUE : FALSE;
}

gboolean ymp1_is_available_source(const gchar *name) {
    if (!name) {
        return FALSE;
    }
    bool found = false;
    char *metadata = ymp1b_find_repo_metadata_ex(name, true, NULL, &found);
    free(metadata);
    return found ? TRUE : FALSE;
}

gboolean ymp1_is_available_from_repository(const gchar *name) {
    return (ymp1_is_available_package(name) || ymp1_is_available_source(name))
               ? TRUE
               : FALSE;
}

package *ymp1_get_package_from_repository(const gchar *name) {
    return legacy_package_from_repo(name, false, false);
}

package *ymp1_get_source_from_repository(const gchar *name) {
    return legacy_package_from_repo(name, true, true);
}

package *ymp1_get_from_repository(const gchar *name) {
    package *pkg = ymp1_get_source_from_repository(name);
    if (pkg) {
        return pkg;
    }
    return ymp1_get_package_from_repository(name);
}

package *ymp1_get_package(const gchar *name) {
    package *pkg = ymp1_get_package_from_repository(name);
    if (pkg) {
        return pkg;
    }
    pkg = ymp1_get_source_from_repository(name);
    if (pkg) {
        return pkg;
    }
    return ymp1_get_installed_package(name);
}

package *ymp1_get_package_from_file(const gchar *path) {
    if (!path) {
        return NULL;
    }
    package *pkg = legacy_package_alloc();
    if (!pkg) {
        return NULL;
    }
    ymp1_package_load(pkg, path);
    LegacyPackagePriv *priv = (LegacyPackagePriv *) pkg->priv;
    if (!priv || !priv->metadata) {
        ymp1_package_unref(pkg);
        return NULL;
    }
    return pkg;
}

gchar **ymp1_get_repo_address(gint *result_length1) {
    int length = 0;
    char **ret = ymp1b_get_repo_addresses(&length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

void ymp1_update_repo(void) {
    ymp1_set_value("update", "true");
    char *args[] = { NULL };
    ymp1b_run_operation("repo", args);
    ymp1_set_value("update", "false");
}

gchar **ymp1_list_available_packages(gint *result_length1) {
    int length = 0;
    char **ret = ymp1b_list_available(false, &length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

gchar *ymp1_create_index_data(const gchar *fpath) {
    if (!fpath) {
        return NULL;
    }
    char *ret = ymp1b_create_index_data(fpath);
    return ret ? ret : xstrdup("");
}


static char *legacy_ympbuild_context(ympbuild *self) {
    if (!self) {
        return NULL;
    }
    if (!self->priv) {
        self->priv = calloc(1, sizeof(LegacyYmpbuildPriv));
    }
    LegacyYmpbuildPriv *priv = (LegacyYmpbuildPriv *) self->priv;
    if (!priv) {
        return NULL;
    }
    if (priv->ctx) {
        return priv->ctx;
    }
    const char *src = self->ympbuild_srcpath;
    if (src && strlen(src) > 0) {
        if (ymp1b_archive_is_archive(src)) {
            priv->ctx = ymp1b_archive_readfile(src, "ympbuild");
        } else if (ymp1_isdir(src)) {
            char *file = build_string("%s/ympbuild", src);
            if (file) {
                priv->ctx = ymp1b_readfile_raw(file);
                free(file);
            }
        } else if (ymp1_isfile(src)) {
            priv->ctx = ymp1b_readfile_raw(src);
        }
    }
    if (!priv->ctx && self->ympbuild_buildpath &&
        strlen(self->ympbuild_buildpath) > 0) {
        if (ymp1_isdir(self->ympbuild_buildpath)) {
            char *file = build_string("%s/ympbuild", self->ympbuild_buildpath);
            if (file) {
                priv->ctx = ymp1b_readfile_raw(file);
                free(file);
            }
        } else if (ymp1_isfile(self->ympbuild_buildpath)) {
            priv->ctx = ymp1b_readfile_raw(self->ympbuild_buildpath);
        }
    }
    return priv->ctx;
}

static void legacy_ympbuild_paths(ympbuild *self, const char **src_path,
                                  const char **build_path) {
    const char *src = (self && self->ympbuild_srcpath &&
                       self->ympbuild_srcpath[0] != '\0')
                          ? self->ympbuild_srcpath
                          : "./";
    const char *build = (self && self->ympbuild_buildpath &&
                         self->ympbuild_buildpath[0] != '\0')
                            ? self->ympbuild_buildpath
                            : src;
    if (src_path) {
        *src_path = src;
    }
    if (build_path) {
        *build_path = build;
    }
}

ympbuild *ymp1_ympbuild_new(void) {
    ympbuild *self = calloc(1, sizeof(ympbuild));
    if (!self) {
        return NULL;
    }
    self->ref_count = 1;
    self->priv = calloc(1, sizeof(LegacyYmpbuildPriv));
    if (!self->priv) {
        free(self);
        return NULL;
    }
    return self;
}

ympbuild *ymp1_ympbuild_construct(GType object_type) {
    (void) object_type;
    return ymp1_ympbuild_new();
}

void ymp1_ympbuild_set_ympbuild_srcpath(ympbuild *self, const gchar *path) {
    if (!self) {
        return;
    }
    free(self->ympbuild_srcpath);
    if (path) {
        char *resolved = ymp1_srealpath(path);
        char *trimmed = resolved ? ymp1b_trim(resolved) : NULL;
        self->ympbuild_srcpath = trimmed ? trimmed : xstrdup(resolved ? resolved : path);
        free(resolved);
    } else {
        self->ympbuild_srcpath = NULL;
    }
    if (self->priv) {
        LegacyYmpbuildPriv *priv = (LegacyYmpbuildPriv *) self->priv;
        free(priv->ctx);
        priv->ctx = NULL;
    }
}

void ymp1_ympbuild_set_ympbuild_buildpath(ympbuild *self, const gchar *path) {
    if (!self) {
        return;
    }
    free(self->ympbuild_buildpath);
    if (path) {
        char *resolved = ymp1_srealpath(path);
        char *trimmed = resolved ? ymp1b_trim(resolved) : NULL;
        self->ympbuild_buildpath = trimmed ? trimmed : xstrdup(resolved ? resolved : path);
        free(resolved);
        ymp1_create_dir(self->ympbuild_buildpath);
    } else {
        self->ympbuild_buildpath = NULL;
    }
    if (self->priv) {
        LegacyYmpbuildPriv *priv = (LegacyYmpbuildPriv *) self->priv;
        free(priv->ctx);
        priv->ctx = NULL;
    }
}

gchar *ymp1_ympbuild_get_ympbuild_value(ympbuild *self, const gchar *variable) {
    char *ctx = legacy_ympbuild_context(self);
    if (!variable) {
        return xstrdup("");
    }
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self, &src, &build);
    char *val = ymp1b_build_get_value_paths(ctx, src, build, variable);
    return val ? val : xstrdup("");
}

gchar **ymp1_ympbuild_get_ympbuild_array(ympbuild *self, const gchar *variable,
                                         gint *result_length1) {
    if (result_length1) {
        *result_length1 = 0;
    }
    if (!variable) {
        return NULL;
    }
    char *ctx = legacy_ympbuild_context(self);
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self, &src, &build);
    int length = 0;
    char **ret = ymp1b_build_get_array_paths(ctx, src, build, variable, &length);
    if (result_length1) {
        *result_length1 = length;
    }
    return ret;
}

gboolean ymp1_ympbuild_ympbuild_has_function(ympbuild *self,
                                             const gchar *function) {
    if (!function) {
        return FALSE;
    }
    char *ctx = legacy_ympbuild_context(self);
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self, &src, &build);
    return ymp1b_build_has_function_paths(ctx, src, build, function) ? TRUE
                                                                     : FALSE;
}

gboolean ymp1_ympbuild_ympbuild_check(ympbuild *self) {
    if (!self) {
        return FALSE;
    }
    const char *src = self->ympbuild_srcpath;
    if (src && strlen(src) > 0) {
        if (ymp1b_archive_is_archive(src)) {
            char *ctx = legacy_ympbuild_context(self);
            return (ctx && ymp1b_build_check(ctx)) ? TRUE : FALSE;
        }
        if (ymp1_isdir(src)) {
            char *file = build_string("%s/ympbuild", src);
            bool ok = file && ymp1b_ympbuild_check_file(file);
            free(file);
            return ok ? TRUE : FALSE;
        }
        if (ymp1_isfile(src)) {
            return ymp1b_ympbuild_check_file(src) ? TRUE : FALSE;
        }
    }
    char *ctx = legacy_ympbuild_context(self);
    return (ctx && ymp1b_build_check(ctx)) ? TRUE : FALSE;
}

gint ymp1_ympbuild_run_ympbuild_function(ympbuild *self,
                                         const gchar *function) {
    if (!function) {
        return 1;
    }
    char *ctx = legacy_ympbuild_context(self);
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self, &src, &build);
    return ymp1b_build_run_function_paths(ctx, src, build, function);
}

void ymp1_ympbuild_ymp_process_binaries(ympbuild *self) {
    if (!self) {
        return;
    }
    char *ctx = legacy_ympbuild_context(self);
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self, &src, &build);
    ymp1b_builder_process_binaries_paths(ctx, src, build);
}

gchar *ymp1_ympbuild_get_ympbuild_metadata(ympbuild *self) {
    char *ctx = legacy_ympbuild_context(self);
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self, &src, &build);
    char *meta = ymp1b_build_metadata_paths(ctx, src, build);
    return meta ? meta : xstrdup("");
}

build_target *ymp1_build_target_new(void) {
    build_target *self = calloc(1, sizeof(build_target));
    if (!self) {
        return NULL;
    }
    self->ref_count = 1;
    return self;
}

build_target *ymp1_build_target_construct(GType object_type) {
    (void) object_type;
    return ymp1_build_target_new();
}

void ymp1_add_build_target(build_target *bt) {
    (void) bt;
}

builder *ymp1_builder_new(void) {
    builder *self = calloc(1, sizeof(builder));
    if (!self) {
        return NULL;
    }
    self->ref_count = 1;
    self->ymp_build = ymp1_ympbuild_new();
    if (!self->ymp_build) {
        free(self);
        return NULL;
    }
    return self;
}

builder *ymp1_builder_construct(GType object_type) {
    (void) object_type;
    return ymp1_builder_new();
}

static bool legacy_builder_ensure_buildpath(builder *self) {
    if (!self || !self->ymp_build) {
        return false;
    }
    if (self->ymp_build->ympbuild_buildpath &&
        self->ymp_build->ympbuild_buildpath[0] != '\0') {
        return true;
    }
    if (!self->ymp_build->ympbuild_srcpath ||
        self->ymp_build->ympbuild_srcpath[0] == '\0') {
        return false;
    }
    char *build = ymp1b_build_buildpath(self->ymp_build->ympbuild_srcpath);
    if (!build) {
        return false;
    }
    ymp1_ympbuild_set_ympbuild_buildpath(self->ymp_build, build);
    free(build);
    return self->ymp_build->ympbuild_buildpath != NULL;
}

static char *legacy_builder_package_name(builder *self) {
    if (!self || !self->ymp_build) {
        return NULL;
    }
    char *ctx = legacy_ympbuild_context(self->ymp_build);
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self->ymp_build, &src, &build);
    char *name = ymp1b_build_get_value_paths(ctx, src, build, "name");
    char *version = ymp1b_build_get_value_paths(ctx, src, build, "version");
    char *release = ymp1b_build_get_value_paths(ctx, src, build, "release");
    char *ret = NULL;
    if (name && version && release && name[0] != '\0' &&
        version[0] != '\0' && release[0] != '\0') {
        ret = build_string("%s_%s_%s", name, version, release);
    }
    free(name);
    free(version);
    free(release);
    return ret;
}

gboolean ymp1_builder_check_build_dependencies(builder *self, gchar **args,
                                               gint args_length1) {
    if (!self || !self->ymp_build) {
        return TRUE;
    }
    char *ctx = legacy_ympbuild_context(self->ymp_build);
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self->ymp_build, &src, &build);
    int status = ymp1b_builder_check_dependencies(ctx, src, build, args,
                                                 args_length1);
    return status ? TRUE : FALSE;
}

gboolean ymp1_builder_set_build_target(builder *self, const gchar *src_path) {
    if (!self || !src_path) {
        return FALSE;
    }
    ymp1b_legacy_no_src_reset();
    if (!self->ymp_build) {
        self->ymp_build = ymp1_ympbuild_new();
        if (!self->ymp_build) {
            return FALSE;
        }
    }
    ymp1_ympbuild_set_ympbuild_srcpath(self->ymp_build, src_path);
    const char *canonical = self->ymp_build->ympbuild_srcpath
                                ? self->ymp_build->ympbuild_srcpath
                                : src_path;
    char *build_path = ymp1b_build_buildpath(canonical);
    if (!build_path) {
        ymp1b_error_add("ympbuild file is invalid!");
        return FALSE;
    }
    remove_all(build_path);
    ymp1_ympbuild_set_ympbuild_buildpath(self->ymp_build, build_path);
    free(self->output_package_name);
    self->output_package_name = legacy_builder_package_name(self);
    if (ymp1_isdir(build_path)) {
        remove_all(build_path);
    }
    free(build_path);
    if (!ymp1_ympbuild_ympbuild_check(self->ymp_build)) {
        ymp1b_error_add("ympbuild file is invalid!");
        return FALSE;
    }
    return TRUE;
}

gboolean ymp1_builder_fetch_package_sources(builder *self) {
    if (!self || !self->ymp_build || !self->ymp_build->ympbuild_srcpath) {
        return FALSE;
    }
    if (!legacy_builder_ensure_buildpath(self)) {
        return FALSE;
    }
    char *ctx = legacy_ympbuild_context(self->ymp_build);
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self->ymp_build, &src, &build);
    ymp1_create_dir(build);
    bool ok = ymp1b_builder_fetch_sources(ctx, src, build);
    return ok ? TRUE : FALSE;
}

gboolean ymp1_builder_extract_package_sources(builder *self) {
    if (!self || !self->ymp_build || !self->ymp_build->ympbuild_srcpath) {
        return FALSE;
    }
    if (!legacy_builder_ensure_buildpath(self)) {
        return FALSE;
    }
    char *ctx = legacy_ympbuild_context(self->ymp_build);
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self->ymp_build, &src, &build);
    ymp1_create_dir(build);
    bool ok = ymp1b_builder_extract_sources(ctx, build);
    return ok ? TRUE : FALSE;
}

static bool legacy_builder_run_action(builder *self, const char *action) {
    char *ctx = legacy_ympbuild_context(self->ymp_build);
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self->ymp_build, &src, &build);
    char *msg = build_string("Running build action: %s\n", action);
    if (msg) {
        ymp1b_log(3, msg);
        free(msg);
    }
    int status = ymp1b_build_run_function_paths(ctx, src, build, action);
    if (status != 0) {
        char *err = build_string("Failed to build package. Action: %s", action);
        if (err) {
            ymp1b_error_add(err);
            free(err);
        }
        return false;
    }
    return true;
}

gboolean ymp1_builder_build_package(builder *self) {
    if (!self || !self->ymp_build) {
        return FALSE;
    }
    if (!legacy_builder_ensure_buildpath(self)) {
        return FALSE;
    }
    const char *src = NULL;
    const char *build = NULL;
    legacy_ympbuild_paths(self->ymp_build, &src, &build);
    ymp1_create_dir(build);
    if (!ymp1_get_bool("no-build")) {
        const char *build_actions[] = { "prepare", "setup", "build", NULL };
        for (size_t i = 0; build_actions[i]; i++) {
            if (!legacy_builder_run_action(self, build_actions[i])) {
                return FALSE;
            }
        }
    }
    if (!ymp1_get_bool("no-package")) {
        const char *install_actions[] = { "test", "package", NULL };
        for (size_t i = 0; install_actions[i]; i++) {
            if (!legacy_builder_run_action(self, install_actions[i])) {
                return FALSE;
            }
        }
        char *ctx = legacy_ympbuild_context(self->ymp_build);
        ymp1b_builder_process_binaries_paths(ctx, src, build);
    }
    return ymp1b_builder_generate_files(build) ? TRUE : FALSE;
}

static char *legacy_builder_join(const char *a, const char *b) {
    if (!a || a[0] == '\0') {
        return xstrdup(b ? b : "");
    }
    if (!b || b[0] == '\0') {
        return xstrdup(a);
    }
    const char *bb = b;
    while (*bb == '/') {
        bb++;
    }
    size_t len = strlen(a);
    if (len > 0 && a[len - 1] == '/') {
        return build_string("%s%s", a, bb);
    }
    return build_string("%s/%s", a, bb);
}

gint ymp1_builder_build_single(builder *self, const gchar *path) {
    if (!self || !path) {
        return 1;
    }
    gint rc = 0;
    ymp1b_legacy_no_src_reset();
    bool unsafe_saved = ymp1_get_bool("unsafe");
    char *outval = ymp1b_get_value("output");
    bool output_unset = (!outval || outval[0] == '\0');
    char *raw_output = outval ? strdup(outval) : xstrdup("");
    char *srcpath = ymp1_srealpath(path);
    char *output = NULL;
    if (!output_unset) {
        output = ymp1_srealpath(raw_output);
    } else {
        output = ymp1_srealpath(srcpath);
    }
    if (!output) {
        output = xstrdup(srcpath);
    }
    char *builddir = ymp1b_build_dir();
    if (!builddir) {
        builddir = xstrdup("/tmp/ymp-build/");
    }
    size_t builddir_len = strlen(builddir);
    while (builddir_len > 0 && builddir[builddir_len - 1] == '/') {
        builddir[--builddir_len] = '\0';
    }
    if (startswith(path, "git@") || endswith(path, ".git")) {
        ymp1_set_bool("unsafe", TRUE);
        char *base = ymp1_sbasename(path);
        char *git_src = base ? legacy_builder_join(builddir, base) : NULL;
        free(base);
        if (isdir(git_src)) {
            ymp1_remove_all(git_src);
        }
        if (output_unset) {
            char *cwd = getcwd(NULL, 0);
            free(output);
            output = cwd ? xstrdup(cwd) : xstrdup(".");
            free(cwd);
        }
        char *git = ymp1_which("git");
        char *args[] = {
            git ? git : (char *) "git", "clone", (char *) path, git_src, NULL
        };
        int status = ymp1b_run_args(args, false);
        free(git);
        if (status != 0) {
            ymp1b_error_add("Failed to fetch git package.");
            free(git_src);
            rc = 2;
            goto cleanup;
        }
        free(srcpath);
        srcpath = git_src;
    } else if (startswith(path, "http://") ||
               startswith(path, "https://")) {
        ymp1_set_bool("unsafe", TRUE);
        char *base = ymp1_sbasename(path);
        char *cachedir = legacy_builder_join(builddir, ".cache");
        char *file = base ? legacy_builder_join(cachedir, base) : NULL;
        free(cachedir);
        if (file) {
            ymp1_create_dir(file);
        }
        char *farg = (file && base) ? legacy_builder_join(file, base) : NULL;
        if (farg && !ymp1_isfile(farg)) {
            ymp1b_fetch(path, farg);
        }
        if (farg) {
            free(srcpath);
            srcpath = farg;
            farg = NULL;
        }
        free(farg);
        free(file);
        free(base);
    }
    free(self->output);
    self->output = xstrdup(output);
    if (!ymp1_isdir(output)) {
        ymp1_create_dir(output);
    }
    if (ymp1_isfile(srcpath)) {
        gchar *md5 = ymp1_calculate_md5sum(srcpath);
        char *srcdir = md5 ? legacy_builder_join(builddir, md5) : NULL;
        free(md5);
        if (!srcdir) {
            rc = 2;
            goto cleanup;
        }
        ymp1_create_dir(srcdir);
        ymp1b_archive_extract_all(srcpath, srcdir);
        free(srcpath);
        srcpath = srcdir;
        char *ympfile = legacy_builder_join(srcpath, "ympbuild");
        bool has_ympfile = ympfile && ymp1_isfile(ympfile);
        free(ympfile);
        if (!has_ympfile) {
            char *msg = build_string("Package is invalid: %s", srcpath);
            if (msg) {
                ymp1b_error_add(msg);
                free(msg);
            }
            rc = 2;
            goto cleanup;
        }
    }
    char *ympfile = legacy_builder_join(srcpath, "ympbuild");
    char *pkgbuild = legacy_builder_join(srcpath, "PKGBUILD");
    if (ympfile && !ymp1_isfile(ympfile) && pkgbuild &&
        ymp1_isfile(pkgbuild)) {
        char *with_path =
            ymp1b_replace(legacy_pkgbuild_header, "@PKGBUILD@", pkgbuild);
        char *md5 = ymp1_calculate_md5sum(pkgbuild);
        char *content = with_path
                            ? build_string("%s\n# Uses PKGBUILD:%s", with_path,
                                           md5 ? md5 : "")
                            : NULL;
        if (content) {
            ymp1b_writefile(ympfile, content);
        }
        free(content);
        free(md5);
        free(with_path);
    }
    if (!ympfile || !ymp1_isfile(ympfile)) {
        free(ympfile);
        free(pkgbuild);
        rc = 0;
        goto cleanup;
    }
    free(ympfile);
    free(pkgbuild);
    if (!ymp1_builder_set_build_target(self, srcpath)) {
        char *msg = build_string("Failed to set build target: %s", srcpath);
        if (msg) {
            ymp1b_error_add(msg);
            free(msg);
        }
        rc = 1;
        goto cleanup;
    }
    ymp1_ympbuild_set_ympbuild_srcpath(self->ymp_build, srcpath);
    char *build_path = ymp1b_build_buildpath(self->ymp_build->ympbuild_srcpath);
    if (build_path) {
        ymp1_ympbuild_set_ympbuild_buildpath(self->ymp_build, build_path);
        free(build_path);
    }
    char *args[] = { srcpath, NULL };
    ymp1b_log(3, "Check build dependencies\n");
    if (!ymp1_builder_check_build_dependencies(self, args, 1)) {
        rc = 1;
        goto cleanup;
    }
    ymp1b_log(3, "Fetch sources\n");
    if (!ymp1_builder_fetch_package_sources(self)) {
        rc = 2;
        goto cleanup;
    }
    if (!ymp1_get_bool("no-source")) {
        ymp1b_log(3, "Create source package\n");
        char *ctx = legacy_ympbuild_context(self->ymp_build);
        const char *build_path_cur = self->ymp_build->ympbuild_buildpath;
        char *pkgname = NULL;
        char *srcpkg = ymp1b_builder_create_source_archive(
            ctx, srcpath, build_path_cur, &pkgname);
        if (pkgname) {
            free(self->output_package_name);
            self->output_package_name = pkgname;
        }
        if (!srcpkg) {
            rc = 1;
            goto cleanup;
        }
        if (strcmp(srcpkg, "ignore") != 0 && self->output_package_name) {
            char *name = build_string("%s_source.ymp",
                                      self->output_package_name);
            char *target = name ? legacy_builder_join(output, name) : NULL;
            if (target) {
                if (!ymp1b_move_file(srcpkg, target)) {
                    rc = 1;
                }
            } else {
                rc = 1;
            }
            free(target);
            free(name);
        }
        free(srcpkg);
        if (rc != 0) {
            goto cleanup;
        }
    }
    if (!ymp1_get_bool("no-binary")) {
        char *ctx = legacy_ympbuild_context(self->ymp_build);
        const char *build_path_cur = self->ymp_build->ympbuild_buildpath;
        char *pkgname = NULL;
        if (!ymp1b_builder_create_metadata_paths(ctx, srcpath, build_path_cur,
                                                 &pkgname)) {
            char *msg = build_string("Failed to create metadata: %s", srcpath);
            if (msg) {
                ymp1b_error_add(msg);
                free(msg);
            }
            free(pkgname);
            rc = 1;
            goto cleanup;
        }
        if (pkgname) {
            free(self->output_package_name);
            self->output_package_name = pkgname;
        }
        ymp1b_log(3, "Create binary package\n");
        if (!ymp1_builder_extract_package_sources(self)) {
            rc = 3;
            goto cleanup;
        }
        if (!ymp1_builder_build_package(self)) {
            rc = 1;
            goto cleanup;
        }
        char *from_msg = build_string("Create binary package from: %s\n",
                                      build_path_cur);
        if (from_msg) {
            ymp1b_log(0, from_msg);
            free(from_msg);
        }
        char *binpkg = ymp1b_builder_create_binary_package(build_path_cur);
        if (!binpkg) {
            rc = 1;
            goto cleanup;
        }
        const char *target_arch = ARCH;
        const char *target_suffix = "ymp";
        if (self->build_target) {
            if (self->build_target->arch && self->build_target->arch[0]) {
                target_arch = self->build_target->arch;
            }
            if (self->build_target->suffix &&
                self->build_target->suffix[0]) {
                target_suffix = self->build_target->suffix;
            }
        }
        char *target_name = build_string("%s_%s.%s",
                                         self->output_package_name
                                             ? self->output_package_name
                                             : "package",
                                         target_arch, target_suffix);
        char *target = target_name
                           ? legacy_builder_join(output, target_name)
                           : NULL;
        if (!target || !ymp1b_move_file(binpkg, target)) {
            rc = 1;
        }
        free(target);
        free(target_name);
        free(binpkg);
        if (rc != 0) {
            goto cleanup;
        }
    }

cleanup:
    ymp1_set_bool("unsafe", unsafe_saved);
    free(raw_output);
    free(srcpath);
    free(output);
    free(builddir);
    return rc;
}

code_runner *ymp1_code_runner_new(void) {
    code_runner *self = calloc(1, sizeof(code_runner));
    if (!self) {
        return NULL;
    }
    self->ref_count = 1;
    self->priv = calloc(1, sizeof(LegacyCodeRunnerPriv));
    if (!self->priv) {
        free(self);
        return NULL;
    }
    return self;
}

code_runner *ymp1_code_runner_construct(GType object_type) {
    (void) object_type;
    return ymp1_code_runner_new();
}

void ymp1_code_runner_load(code_runner *self, const gchar *file) {
    if (!self || !file) {
        return;
    }
    if (!self->priv) {
        self->priv = calloc(1, sizeof(LegacyCodeRunnerPriv));
    }
    LegacyCodeRunnerPriv *priv = (LegacyCodeRunnerPriv *) self->priv;
    if (!priv) {
        return;
    }
    free(priv->file);
    priv->file = strdup(file);
}

gint ymp1_code_runner_run(code_runner *self) {
    if (!self || !self->priv) {
        return 1;
    }
    LegacyCodeRunnerPriv *priv = (LegacyCodeRunnerPriv *) self->priv;
    if (!priv->file) {
        return 1;
    }
    char *args[] = { priv->file, NULL };
    return ymp1b_run_operation("code-runner", args);
}

code_runner_plugin *ymp1_code_runner_plugin_new(void) {
    code_runner_plugin *self = calloc(1, sizeof(code_runner_plugin));
    if (!self) {
        return NULL;
    }
    self->ref_count = 1;
    return self;
}

code_runner_plugin *ymp1_code_runner_plugin_construct(GType object_type) {
    (void) object_type;
    return ymp1_code_runner_plugin_new();
}

void ymp1_add_code_runner_plugin(code_runner_plugin *plug) {
    (void) plug;
}

#pragma GCC visibility pop
