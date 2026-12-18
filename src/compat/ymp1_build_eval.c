#include <config.h>
#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <core/variable.h>
#include <utils/file.h>
#include <utils/process.h>
#include <utils/string.h>

#include "ymp1_bridge.h"

static void legacy_free_list(char **list) {
    if (!list) {
        return;
    }
    for (size_t i = 0; list[i]; i++) {
        free(list[i]);
    }
    free(list);
}

static char *legacy_shell_quote(const char *value) {
    size_t len = 3;
    for (const char *p = value ? value : ""; *p; p++) {
        len += (*p == '\'') ? 4 : 1;
    }
    char *ret = calloc(len + 1, sizeof(char));
    if (!ret) {
        return NULL;
    }
    char *out = ret;
    *out++ = '\'';
    for (const char *p = value ? value : ""; *p; p++) {
        if (*p == '\'') {
            memcpy(out, "'\\''", 4);
            out += 4;
        } else {
            *out++ = *p;
        }
    }
    *out++ = '\'';
    *out = '\0';
    return ret;
}

static void legacy_write_quoted(FILE *fp, const char *value) {
    fputc('\'', fp);
    for (const char *p = value ? value : ""; *p; p++) {
        if (*p == '\'') {
            fputs("'\\''", fp);
        } else {
            fputc(*p, fp);
        }
    }
    fputc('\'', fp);
}

static char *legacy_write_temp_text(const char *prefix, const char *data) {
    char *path = strdup(prefix);
    if (!path) {
        return NULL;
    }
    int fd = mkstemp(path);
    if (fd < 0) {
        free(path);
        return NULL;
    }
    FILE *fp = fdopen(fd, "w");
    if (!fp) {
        close(fd);
        unlink(path);
        free(path);
        return NULL;
    }
    if (data) {
        fputs(data, fp);
    }
    fclose(fp);
    return path;
}

static int legacy_run_capture(const char *script_text, bool clean_env,
                              char **output) {
    if (output) {
        *output = NULL;
    }
    char *script = legacy_write_temp_text("/tmp/ymp1-eval-XXXXXX", script_text);
    if (!script) {
        return 1;
    }
    int pipefd[2];
    if (pipe(pipefd) != 0) {
        unlink(script);
        free(script);
        return 1;
    }
    pid_t pid = fork();
    if (pid == 0) {
        close(pipefd[0]);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) {
                close(devnull);
            }
        }
        dup2(pipefd[1], STDOUT_FILENO);
        if (pipefd[1] > STDERR_FILENO) {
            close(pipefd[1]);
        }
        if (clean_env) {
            clearenv();
        }
        execl("/bin/bash", "bash", script, (char *) NULL);
        _exit(127);
    }
    close(pipefd[1]);
    size_t cap = 1024;
    size_t len = 0;
    char *buf = calloc(cap, sizeof(char));
    if (!buf) {
        close(pipefd[0]);
        if (pid > 0) {
            int status = 0;
            waitpid(pid, &status, 0);
        }
        unlink(script);
        free(script);
        return 1;
    }
    ssize_t n;
    while ((n = read(pipefd[0], buf + len, cap - len - 1)) > 0) {
        len += (size_t) n;
        if (len + 1 >= cap) {
            cap *= 2;
            char *tmp = realloc(buf, cap);
            if (!tmp) {
                break;
            }
            buf = tmp;
        }
    }
    buf[len] = '\0';
    close(pipefd[0]);
    int status = 0;
    if (pid > 0) {
        waitpid(pid, &status, 0);
    } else {
        status = 1 << 8;
    }
    unlink(script);
    free(script);
    int rc = 1;
    if (WIFEXITED(status)) {
        rc = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        rc = 128 + WTERMSIG(status);
    }
    if (output) {
        *output = buf;
    } else {
        free(buf);
    }
    return rc;
}

static char **legacy_split_words(const char *data, int *count) {
    if (count) {
        *count = 0;
    }
    char **ret = calloc((data ? strlen(data) / 2 + 2 : 1), sizeof(char *));
    if (!ret) {
        return NULL;
    }
    int n = 0;
    const char *p = data ? data : "";
    while (*p) {
        while (*p == ' ') {
            p++;
        }
        if (!*p) {
            break;
        }
        const char *start = p;
        while (*p && *p != ' ') {
            p++;
        }
        size_t len = (size_t) (p - start);
        char *part = calloc(len + 1, sizeof(char));
        if (!part) {
            break;
        }
        memcpy(part, start, len);
        ret[n++] = part;
    }
    if (count) {
        *count = n;
    }
    return ret;
}

static char *legacy_resolve_source(const char *ctx, const char *src_path,
                                   bool *is_temp) {
    if (is_temp) {
        *is_temp = false;
    }
    if (src_path && src_path[0] != '\0') {
        if (isdir(src_path)) {
            char *file = build_string("%s/ympbuild", src_path);
            if (file && isfile(file)) {
                return file;
            }
            free(file);
        } else if (isfile(src_path) &&
                   !ymp1b_archive_is_archive(src_path)) {
            return strdup(src_path);
        }
    }
    if (ctx) {
        char *tmp = legacy_write_temp_text("/tmp/ymp1-src-XXXXXX", ctx);
        if (tmp) {
            if (is_temp) {
                *is_temp = true;
            }
            return tmp;
        }
    }
    return NULL;
}

static char *legacy_eval_value_with_header(const char *header,
                                           const char *source_file,
                                           const char *workdir,
                                           const char *variable) {
    if (!header || !source_file || !variable) {
        return strdup("");
    }
    char *qcd = legacy_shell_quote(workdir ? workdir : "/tmp");
    char *qsrc = legacy_shell_quote(source_file);
    char *script = build_string(
        "cd %s || exit 1\n%s\nsource %s >/dev/null 2>&1\necho ${%s[@]}\n",
        qcd ? qcd : "''", header, qsrc ? qsrc : "''", variable);
    free(qcd);
    free(qsrc);
    if (!script) {
        return strdup("");
    }
    char *raw = NULL;
    legacy_run_capture(script, true, &raw);
    free(script);
    char *stripped = strip(raw ? raw : "");
    free(raw);
    return stripped ? stripped : strdup("");
}

static char *legacy_workdir(const char *build_path, const char *src_path) {
    if (build_path && build_path[0] != '\0') {
        return strdup(build_path);
    }
    if (src_path && isdir(src_path)) {
        return strdup(src_path);
    }
    if (src_path && isfile(src_path)) {
        const char *slash = strrchr(src_path, '/');
        if (slash && slash != src_path) {
            return strndup(src_path, (size_t) (slash - src_path));
        }
    }
    return strdup("/tmp");
}

static const char legacy_header_template[] =
    "#!/bin/bash\n"
    "export PATH=\"@buildpath@:/usr/sbin:/sbin:/usr/bin:/bin\"\n"
    "declare -r installdir=\"@buildpath@/output\"\n"
    "declare -r jobs=\"-j@jobs@\"\n"
    "export HOME=\"@buildpath@\"\n"
    "export USER=\"root\"\n"
    "export PREFIX=\"/usr\"\n"
    "export DESTDIR=\"$installdir\"\n"
    "export INSTALL_ROOT=\"$installdir\"\n"
    "declare -r YMPVER=\"@VERSION@\"\n"
    "export NOCONFIGURE=1\n"
    "export NO_COLOR=1\n"
    "export VERBOSE=1\n"
    "export FORCE_UNSAFE_CONFIGURE=1\n"
    "export PYTHONDONTWRITEBYTECODE=1\n"
    "export SHELL=\"/bin/bash\"\n"
    "export EDITOR=\"/bin/false\"\n"
    "export PAGER=\"/bin/cat\"\n"
    "export CONFIG_SHELL=\"/bin/bash\"\n"
    "\n"
    "declare -r TARGET=\"@BUILD_TARGET@\"\n"
    "declare -r DISTRO=\"@DISTRO@\"\n"
    "export V=1\n"
    "\n"
    "export CFLAGS=\"-s -DTURKMAN -L@DISTRODIR@ @CFLAGS@\"\n"
    "export CXXFLAGS=\"-s -DTURKMAN -L@DISTRODIR@ @CXXFLAGS@\"\n"
    "export CC=\"@CC@\"\n"
    "export LDFLAGS=\"@LDFLAGS@\"\n"
    "\n"
    "export ARCH=\"@ARCH@\"\n"
    "export DEBARCH=\"@DEBARCH@\"\n"
    "\n"
    "export GOCACHE=\"@buildpath@/go-cache/\"\n"
    "export GOMODCACHE=\"@buildpath@/go/\"\n"
    "export GOTMPDIR=\"@buildpath@\"\n"
    "\n"
    "export LANG=\"C.UTF-8\"\n"
    "\n"
    "declare -r API_KEY='@APIKEY@'\n"
    "\n"
    "exec 0< /dev/null\n"
    "set -o pipefail\n"
    "shopt -s expand_aliases\n"
    "\n"
    "function meson(){\n"
    "    if [[ \"$1\" == \"setup\" ]] ; then\n"
    "        command meson \"$@\" \\\n"
    "            -Ddefault_library=both \\\n"
    "            -Dwrap_mode=nodownload \\\n"
    "            -Db_lto=true \\\n"
    "            -Db_pie=true\n"
    "    else\n"
    "        command meson \"$@\"\n"
    "    fi\n"
    "}\n"
    "\n"
    "function _dump_variables(){\n"
    "    set -o posix ; set\n"
    "}\n"
    "readonly -f _dump_variables\n"
    "\n"
    "function ymp_print_metadata(){\n"
    "    echo \"ymp:\"\n"
    "    echo \"  source:\"\n"
    "    echo \"    name: $(echo $name)\"\n"
    "    echo \"    version: $(echo $version)\"\n"
    "    echo \"    release: $(echo $release)\"\n"
    "    echo \"    description: $(echo $description)\"\n"
    "    if [[ \"${makedepends[@]}\" != \"\" ]] ; then\n"
    "        echo \"    makedepends:\"\n"
    "        for dep in ${makedepends[@]} ; do\n"
    "            echo \"      - $dep\"\n"
    "        done\n"
    "    fi\n"
    "    if [[ \"${arch[@]}\" != \"\" ]] ; then\n"
    "        echo \"    arch:\"\n"
    "        for dep in ${arch[@]} ; do\n"
    "            echo \"      - $dep\"\n"
    "        done\n"
    "    fi\n"
    "    if [[ \"${depends[@]}\" != \"\" ]] ; then\n"
    "        echo \"    depends:\"\n"
    "        for dep in ${depends[@]} ; do\n"
    "            echo \"      - $dep\"\n"
    "        done\n"
    "    fi\n"
    "    if [[ \"${source[@]}\" != \"\" ]] ; then\n"
    "        echo \"    archive:\"\n"
    "        for src in ${source[@]} ; do\n"
    "            echo \"      - ${src}\"\n"
    "        done\n"
    "    fi\n"
    "    if [[ \"${group[@]}\" != \"\" ]] ; then\n"
    "        echo \"    group:\"\n"
    "        for grp in ${group[@]} ; do\n"
    "            echo \"      - ${grp}\"\n"
    "        done\n"
    "    fi\n"
    "    if [[ \"${provides[@]}\" != \"\" ]] ; then\n"
    "        echo \"    provides:\"\n"
    "        for pro in ${provides[@]} ; do\n"
    "            echo \"      - $pro\"\n"
    "        done\n"
    "    fi\n"
    "    if [[ \"${replaces[@]}\" != \"\" ]] ; then\n"
    "        echo \"    replaces:\"\n"
    "        for rep in ${replaces[@]} ; do\n"
    "            echo \"      - $rep\"\n"
    "        done\n"
    "    fi\n"
    "    if [[ \"${uses[@]}\" != \"\" || \"${uses_extra[@]}\" != \"\" ]] ; then\n"
    "        echo \"    use-flags:\"\n"
    "        for use in ${uses[@]} ; do\n"
    "            echo \"      - $use\"\n"
    "        done\n"
    "        for flag in ${uses[@]} ${uses_extra[@]} `uname -m` \"@BUILD_TARGET@\"; do\n"
    "            flag_dep=\"${flag}_depends\"\n"
    "            if [[ \"$(eval echo \\${${flag_dep}[@]})\" != \"\" ]] ; then\n"
    "                echo \"    ${flag}-depends:\"\n"
    "                for dep in $(eval echo \\${${flag_dep}[@]}) ; do\n"
    "                    echo \"      - $dep\"\n"
    "                done\n"
    "            fi\n"
    "        done\n"
    "    fi\n"
    "}\n"
    "readonly -f ymp_print_metadata\n"
    "\n"
    "function target(){\n"
    "    if [[ \"$1\" == \"@BUILD_TARGET@\" ]] ; then\n"
    "        return 0\n"
    "    fi\n"
    "    return 1\n"
    "}\n"
    "readonly -f target\n"
    "\n"
    "function buildtype (){\n"
    "    if [[ \"$1\" == \"$BUILDTYPE\" ]] ; then\n"
    "        return 0\n"
    "    fi\n"
    "    return 1\n"
    "}\n"
    "readonly -f buildtype\n"
    "\n"
    "function use(){\n"
    "    if ! echo ${uses[@]} ${uses_extra[@]} ${arch[@]} all extra | grep \"$1\" >/dev/null; then\n"
    "        echo \"Use flag \\\"$1\\\" is unknown!\"\n"
    "        return 1\n"
    "    fi\n"
    "    if [[ \"${use_all}\" == \"31\" ]] ; then\n"
    "        if echo ${uses[@]} | grep \"$1\" >/dev/null; then\n"
    "            return 0\n"
    "        fi\n"
    "    fi\n"
    "    if [[ \"${use_extra}\" == \"31\" ]] ; then\n"
    "        if echo ${uses_extra[@]} | grep \"$1\" >/dev/null; then\n"
    "            return 0\n"
    "        fi\n"
    "    fi\n"
    "    for use in ${uses[@]} ${uses_extra[@]}; do\n"
    "        if [[ \"${use}\" == \"$1\" ]] ; then\n"
    "            flag=\"use_$1\"\n"
    "            [[ \"${!flag}\" == \"31\" ]]\n"
    "            return $?\n"
    "        fi\n"
    "    done\n"
    "}\n"
    "readonly -f use\n"
    "\n"
    "function use_opt(){\n"
    "    if use \"$1\" ; then\n"
    "        echo $2\n"
    "    else\n"
    "        echo $3\n"
    "    fi\n"
    "}\n"
    "readonly -f use_opt\n"
    "\n"
    "function eapply(){\n"
    "    for aa in $* ; do\n"
    "        patch -Np1 \"$aa\"\n"
    "    done\n"
    "}\n"
    "readonly -f eapply\n"
    "\n";

static char *legacy_base_header(const char *build_path) {
    char *header = strdup(legacy_header_template);
    if (!header) {
        return NULL;
    }
    const char *jobs = get_value("build:jobs");
    if (!jobs || jobs[0] == '\0' || strcmp(jobs, "0") == 0) {
        jobs = "`nproc`";
    }
    const char *target = get_value("build:target");
    if (!target || target[0] == '\0') {
        target = BUILD_TARGET;
    }
    const char *apikey = get_value("build:api-key");
    if (!apikey || apikey[0] == '\0') {
        apikey = get_value("build:token");
    }
    struct {
        const char *token;
        const char *value;
    } replacements[] = {
        { "@buildpath@", build_path ? build_path : "" },
        { "@jobs@", jobs },
        { "@VERSION@", VERSION },
        { "@DISTRODIR@", DISTRODIR },
        { "@DISTRO@", DISTRO },
        { "@CFLAGS@", get_value("build:cflags") },
        { "@CXXFLAGS@", get_value("build:cxxflags") },
        { "@CC@", get_value("build:cc") },
        { "@CXX@", get_value("build:cxx") },
        { "@LDFLAGS@", get_value("build:ldflags") },
        { "@BUILD_TARGET@", target },
        { "@ARCH@", ARCH },
        { "@DEBARCH@", DEBARCH },
        { "@APIKEY@", apikey ? apikey : "" },
    };
    for (size_t i = 0; i < sizeof(replacements) / sizeof(replacements[0]);
         i++) {
        char *next = str_replace(header, replacements[i].token,
                                 replacements[i].value
                                     ? replacements[i].value
                                     : "");
        if (next) {
            free(header);
            header = next;
        }
    }
    char *with_nl = build_string("%s\n", header);
    if (with_nl) {
        free(header);
        header = with_nl;
    }
    return header;
}

static char *legacy_selected_use_string(const char *package_name) {
    char *package_use = ymp1b_get_config("package.use",
                                         package_name ? package_name : "");
    if (package_use && package_use[0] != '\0') {
        return package_use;
    }
    free(package_use);
    const char *use = get_value("use");
    if (use && use[0] != '\0') {
        return strdup(use);
    }
    char *config_use = ymp1b_get_config("ymp", "use");
    if (config_use && config_use[0] != '\0') {
        return config_use;
    }
    free(config_use);
    const char *env_use = getenv("USE");
    if (env_use && env_use[0] != '\0') {
        return strdup(env_use);
    }
    return strdup("");
}

static void legacy_header_append_flag(char **header, const char *flag) {
    if (!header || !*header || !flag || flag[0] == '\0') {
        return;
    }
    size_t len = strlen(flag);
    char *escaped = calloc(len * 2 + 1, sizeof(char));
    if (!escaped) {
        return;
    }
    char *out = escaped;
    for (const char *p = flag; *p; p++) {
        if (*p == '\'') {
            *out++ = '\\';
        }
        *out++ = *p;
    }
    char *next = build_string("%sdeclare -r use_'%s'=31 \n", *header,
                              escaped);
    free(escaped);
    if (next) {
        free(*header);
        *header = next;
    }
}

static char *legacy_build_header(const char *ctx, const char *src_path,
                                 const char *build_path) {
    char *header = legacy_base_header(build_path);
    if (!header) {
        return NULL;
    }
    bool source_temp = false;
    char *source = legacy_resolve_source(ctx, src_path, &source_temp);
    char *workdir = legacy_workdir(build_path, src_path);
    char *name = source
                     ? legacy_eval_value_with_header(header, source,
                                                     workdir, "name")
                     : strdup("");
    char *selected = legacy_selected_use_string(name);
    int count = 0;
    char **flags = legacy_split_words(selected, &count);
    for (int i = 0; i < count; i++) {
        legacy_header_append_flag(&header, flags[i]);
    }
    if (flags) {
        legacy_free_list(flags);
    }
    char *arch_line = build_string("%sdeclare -r use_%s=31 \n", header, ARCH);
    if (arch_line) {
        free(header);
        header = arch_line;
    }
    free(selected);
    free(name);
    free(workdir);
    if (source) {
        if (source_temp) {
            unlink(source);
        }
        free(source);
    }
    return header;
}

char *ymp1b_build_get_value_paths(const char *ctx, const char *src_path,
                                  const char *build_path, const char *name) {
    if (!name) {
        return strdup("");
    }
    char *header = legacy_build_header(ctx, src_path, build_path);
    bool source_temp = false;
    char *source = legacy_resolve_source(ctx, src_path, &source_temp);
    if (!header || !source) {
        free(header);
        free(source);
        return strdup("");
    }
    char *workdir = legacy_workdir(build_path, src_path);
    char *value = legacy_eval_value_with_header(header, source, workdir, name);
    free(workdir);
    if (source_temp) {
        unlink(source);
    }
    free(source);
    free(header);
    return value ? value : strdup("");
}

char **ymp1b_build_get_array_paths(const char *ctx, const char *src_path,
                                   const char *build_path, const char *name,
                                   int *len) {
    if (len) {
        *len = 0;
    }
    char *value = ymp1b_build_get_value_paths(ctx, src_path, build_path, name);
    int count = 0;
    char **ret = legacy_split_words(value, &count);
    free(value);
    if (len) {
        *len = count;
    }
    return ret;
}

bool ymp1b_build_has_function_paths(const char *ctx, const char *src_path,
                                    const char *build_path,
                                    const char *function) {
    if (!function) {
        return false;
    }
    char *header = legacy_build_header(ctx, src_path, build_path);
    bool source_temp = false;
    char *source = legacy_resolve_source(ctx, src_path, &source_temp);
    if (!header || !source) {
        free(header);
        free(source);
        return false;
    }
    char *workdir = legacy_workdir(build_path, src_path);
    char *qcd = legacy_shell_quote(workdir);
    char *qsrc = legacy_shell_quote(source);
    char *qfn = legacy_shell_quote(function);
    char *script = build_string(
        "cd %s || exit 1\n%s\nset +e\nsource %s >/dev/null 2>&1\n"
        "set -e\ndeclare -F %s >/dev/null 2>&1\n",
        qcd ? qcd : "''", header, qsrc ? qsrc : "''", qfn ? qfn : "''");
    free(qcd);
    free(qsrc);
    free(qfn);
    int status = 1;
    if (script) {
        status = legacy_run_capture(script, false, NULL);
        free(script);
    }
    free(workdir);
    if (source_temp) {
        unlink(source);
    }
    free(source);
    free(header);
    return status == 0;
}

char *ymp1b_build_metadata_paths(const char *ctx, const char *src_path,
                                 const char *build_path) {
    char *header = legacy_build_header(ctx, src_path, build_path);
    bool source_temp = false;
    char *source = legacy_resolve_source(ctx, src_path, &source_temp);
    if (!header || !source) {
        free(header);
        free(source);
        return strdup("");
    }
    char *workdir = (src_path && isdir(src_path))
                        ? strdup(src_path)
                        : legacy_workdir(build_path, src_path);
    char *qcd = legacy_shell_quote(workdir);
    char *qsrc = legacy_shell_quote(source);
    char *script = build_string(
        "cd %s || exit 1\n%s\nsource %s >/dev/null 2>&1\nymp_print_metadata\n",
        qcd ? qcd : "''", header, qsrc ? qsrc : "''");
    free(qcd);
    free(qsrc);
    char *output = NULL;
    if (script) {
        legacy_run_capture(script, true, &output);
        free(script);
    }
    free(workdir);
    if (source_temp) {
        unlink(source);
    }
    free(source);
    free(header);
    return output ? output : strdup("");
}

char **ymp1b_build_use_flags(const char *ctx, const char *src_path,
                             const char *build_path, int *len) {
    if (len) {
        *len = 0;
    }
    char *name = ymp1b_build_get_value_paths(ctx, src_path, build_path, "name");
    char *selected = legacy_selected_use_string(name);
    free(name);
    int count = 0;
    char **flags = legacy_split_words(selected, &count);
    free(selected);
    bool all = false;
    for (int i = 0; flags && i < count; i++) {
        if (strcmp(flags[i], "all") == 0) {
            all = true;
            break;
        }
    }
    if (all) {
        if (flags) {
            legacy_free_list(flags);
        }
        flags = ymp1b_build_get_array_paths(ctx, src_path, build_path,
                                            "uses", &count);
    }
    if (!flags) {
        flags = calloc(2, sizeof(char *));
        count = 0;
    }
    if (len) {
        *len = count;
    }
    return flags;
}

int ymp1b_build_run_function_paths(const char *ctx, const char *src_path,
                                   const char *build_path,
                                   const char *function) {
    if (!function || function[0] == '\0') {
        return 0;
    }
    if (!ymp1b_build_has_function_paths(ctx, src_path, build_path, function)) {
        char *msg = build_string("ympbuild function not exists: %s\n",
                                 function);
        if (msg) {
            ymp1b_log(2, msg);
            free(msg);
        }
        return 0;
    }
    char *header = legacy_build_header(ctx, src_path, build_path);
    bool source_temp = false;
    char *source = legacy_resolve_source(ctx, src_path, &source_temp);
    if (!header || !source) {
        free(header);
        free(source);
        return 1;
    }
    char *workdir = legacy_workdir(build_path, src_path);
    int count = 0;
    char **buildtypes = ymp1b_build_get_array_paths(ctx, src_path,
                                                    build_path, "buildtypes",
                                                    &count);
    int status = 0;
    int iterations = count > 0 ? count : 1;
    for (int i = 0; status == 0 && i < iterations; i++) {
        const char *buildtype = count > 0 ? buildtypes[i] : "main";
        char *script = legacy_write_temp_text("/tmp/ymp1-run-XXXXXX", NULL);
        if (!script) {
            status = 1;
            break;
        }
        FILE *fp = fopen(script, "w");
        if (!fp) {
            unlink(script);
            free(script);
            status = 1;
            break;
        }
        fputs("cd ", fp);
        legacy_write_quoted(fp, workdir);
        fputs(" || exit 1\n", fp);
        fputs(header, fp);
        fputc('\n', fp);
        fputs("set +e\nsource ", fp);
        legacy_write_quoted(fp, source);
        fputs("\nexport ACTION=", fp);
        legacy_write_quoted(fp, function);
        fputs("\nexport BUILDTYPE=", fp);
        legacy_write_quoted(fp, buildtype);
        fputs("\nset -e\n", fp);
        fputs(function, fp);
        fputc('\n', fp);
        fclose(fp);
        char *bash = which("bash");
        char *args[] = { bash ? bash : (char *) "/bin/bash", "-e", script,
                         NULL };
        if (get_bool("quiet")) {
            status = run_args_silent(args);
        } else {
            status = run_args(args);
        }
        free(bash);
        unlink(script);
        free(script);
    }
    if (buildtypes) {
        legacy_free_list(buildtypes);
    }
    free(workdir);
    if (source_temp) {
        unlink(source);
    }
    free(source);
    free(header);
    return status;
}
