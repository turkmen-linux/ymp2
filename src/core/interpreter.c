#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/array.h>
#include <utils/error.h>
#include <utils/string.h>

typedef struct {
    const char *name;
    size_t line;
} label;

static label *labels;
size_t label_max = 32;
size_t label_cur = 0;

static size_t *while_stack = NULL;
static size_t while_stack_max = 32;
static size_t while_depth = 0;

static size_t *ret_stack = NULL;
static size_t ret_stack_max = 32;
static size_t ret_depth = 0;

static void labels_unref() {
    if (!labels) {
        return;
    }
    for (size_t i = 0; i < label_cur; i++) {
        free((char *) labels[i].name);
    }
    free(labels);
    labels = NULL;
    label_cur = 0;
    label_max = 32;
}

static char *exec_capture(const char *cmd) {
    FILE *fp = popen(cmd, "r");
    if (!fp)
        return strdup("");
    // Read the command output incrementally so output larger than a fixed
    // buffer is not truncated.
    char *out = NULL;
    size_t cap = 0;
    char buf[4096];
    while (fgets(buf, sizeof(buf), fp)) {
        size_t n = strlen(buf);
        char *tmp = realloc(out, cap + n + 1);
        if (!tmp) {
            free(out);
            pclose(fp);
            return strdup("");
        }
        out = tmp;
        memcpy(out + cap, buf, n + 1);
        cap += n;
    }
    pclose(fp);
    if (!out)
        return strdup("");
    while (cap > 0 && (out[cap - 1] == '\n' || out[cap - 1] == '\r'))
        out[--cap] = '\0';
    return out;
}

static inline bool is_var_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

/* Expand ymp variables in a shell command string without touching
 * single-quoted sections. Used inside $(...) and `...` substitutions. */
static char *expand_vars(const char *input) {
    if (!input) {
        return strdup("");
    }
    size_t cap = strlen(input) + 32;
    size_t len = 0;
    char *out = calloc(cap, 1);
    if (!out) {
        return NULL;
    }
    bool sq = false, dq = false;
    for (const char *p = input; *p;) {
        if (*p == '\\' && !sq) {
            if (len + 2 >= cap) {
                cap *= 2;
                char *tmp = realloc(out, cap);
                if (!tmp) {
                    free(out);
                    return NULL;
                }
                out = tmp;
            }
            out[len++] = *p++;
            if (*p) {
                out[len++] = *p++;
            }
            continue;
        }
        if (*p == '\'' && !dq) {
            sq = !sq;
        } else if (*p == '"' && !sq) {
            dq = !dq;
        }
        if (*p == '$' && !sq) {
            p++;
            const char *start = NULL;
            const char *end = NULL;
            if (*p == '{') {
                p++;
                start = p;
                while (*p && *p != '}')
                    p++;
                end = p;
                if (*p == '}')
                    p++;
            } else if (is_var_char(*p)) {
                start = p;
                while (is_var_char(*p))
                    p++;
                end = p;
            }
            if (start && end > start) {
                size_t vlen = (size_t) (end - start);
                char *name = calloc(1, vlen + 1);
                if (!name) {
                    free(out);
                    return NULL;
                }
                memcpy(name, start, vlen);
                const char *val = get_value(name);
                free(name);
                size_t add = val ? strlen(val) : 0;
                if (len + add >= cap) {
                    while (len + add >= cap)
                        cap *= 2;
                    char *tmp = realloc(out, cap);
                    if (!tmp) {
                        free(out);
                        return NULL;
                    }
                    out = tmp;
                }
                if (val) {
                    memcpy(out + len, val, add);
                    len += add;
                }
                continue;
            }
            if (!start) {
                /* Not a ymp reference (for example $? or $@). */
                if (len + 2 >= cap) {
                    cap *= 2;
                    char *tmp = realloc(out, cap);
                    if (!tmp) {
                        free(out);
                        return NULL;
                    }
                    out = tmp;
                }
                out[len++] = '$';
                if (*p) {
                    out[len++] = *p++;
                }
                continue;
            }
            continue;
        }
        if (len + 2 >= cap) {
            cap *= 2;
            char *tmp = realloc(out, cap);
            if (!tmp) {
                free(out);
                return NULL;
            }
            out = tmp;
        }
        out[len++] = *p++;
    }
    out[len] = '\0';
    return out;
}

static inline void tok_append(char *tok, size_t size, size_t *pos, char c) {
    if (*pos + 1 < size) {
        tok[(*pos)++] = c;
    }
}

static char **tokenize_line(const char *line, bool *stop_expr) {
    size_t cap = 32, cnt = 0;
    char **args = calloc(cap, sizeof(char *));
    if (!args) {
        return NULL;
    }
    char tok[4096];
    size_t tpos = 0;
    bool dq = false, sq = false, literal = false;
    if (stop_expr)
        *stop_expr = false;

    while (*line) {
        char c = *line;

        if (!dq && !sq && (c == ' ' || c == '\t')) {
            line++;
            if (tpos > 0) {
                tok[tpos] = '\0';
                args[cnt] = strdup(tok);
                cnt++;
                tpos = 0;
                if (cnt >= cap - 1) {
                    cap += 32;
                    char **tmp = realloc(args, cap * sizeof(char *));
                    if (tmp)
                        args = tmp;
                }
            }
            continue;
        }

        if (c == '\'' && !dq) {
            sq = !sq;
            line++;
            continue;
        }
        if (c == '"' && !sq) {
            dq = !dq;
            line++;
            continue;
        }

        if (sq) {
            tok_append(tok, sizeof(tok), &tpos, c);
            line++;
            continue;
        }

        if (c == '\\') {
            line++;
            if (*line) {
                tok_append(tok, sizeof(tok), &tpos, *line);
                line++;
            }
            continue;
        }

        if (literal) {
            tok_append(tok, sizeof(tok), &tpos, c);
            line++;
            continue;
        }

        if (c == '$') {
            line++;
            if (*line == '(') {
                line++;
                size_t depth = 1;
                const char *start = line;
                while (*line && depth > 0) {
                    if (*line == '(')
                        depth++;
                    else if (*line == ')')
                        depth--;
                    if (depth > 0)
                        line++;
                }
                size_t clen = line - start;
                char *cmd = calloc(1, clen + 1);
                if (!cmd)
                    continue;
                memcpy(cmd, start, clen);
                cmd[clen] = '\0';
                if (*line == ')')
                    line++;
                char *expanded = expand_vars(cmd);
                char *out = exec_capture(expanded ? expanded : cmd);
                free(expanded);
                size_t olen = strlen(out);
                if (tpos + olen < sizeof(tok) - 1) {
                    memcpy(tok + tpos, out, olen);
                    tpos += olen;
                }
                free(out);
                free(cmd);
                continue;
            } else if (*line == '{') {
                line++;
                const char *start = line;
                while (*line && *line != '}')
                    line++;
                size_t vlen = line - start;
                char *vname = calloc(1, vlen + 1);
                if (!vname)
                    continue;
                memcpy(vname, start, vlen);
                vname[vlen] = '\0';
                const char *val = get_value(vname);
                if (val) {
                    size_t vallen = strlen(val);
                    if (tpos + vallen < sizeof(tok) - 1) {
                        memcpy(tok + tpos, val, vallen);
                        tpos += vallen;
                    }
                }
                free(vname);
                if (*line == '}')
                    line++;
                continue;
            } else {
                const char *start = line;
                while (*line && is_var_char(*line))
                    line++;
                if (line > start) {
                    size_t vlen = line - start;
                    char *vname = calloc(1, vlen + 1);
                    if (!vname)
                        continue;
                    memcpy(vname, start, vlen);
                    vname[vlen] = '\0';
                    const char *val = get_value(vname);
                    if (val) {
                        size_t vallen = strlen(val);
                        if (tpos + vallen < sizeof(tok) - 1) {
                            memcpy(tok + tpos, val, vallen);
                            tpos += vallen;
                        }
                    }
                    free(vname);
                }
                continue;
            }
        }

        if (c == '`') {
            line++;
            const char *start = line;
            while (*line && *line != '`')
                line++;
            size_t clen = line - start;
            char *cmd = calloc(1, clen + 1);
            if (!cmd)
                continue;
            memcpy(cmd, start, clen);
            cmd[clen] = '\0';
            if (*line == '`')
                line++;
            char *expanded = expand_vars(cmd);
            char *out = exec_capture(expanded ? expanded : cmd);
            free(expanded);
            size_t olen = strlen(out);
            if (tpos + olen < sizeof(tok) - 1) {
                memcpy(tok + tpos, out, olen);
                tpos += olen;
            }
            free(out);
            free(cmd);
            continue;
        }

        if (c == '-' && tpos == 0 && line[1] == '-') {
            line += 2;
            if (*line == ' ' || *line == '\t' || *line == '\0') {
                if (stop_expr)
                    *stop_expr = true;
                literal = true;
                if (cnt >= cap - 1) {
                    cap += 32;
                    char **tmp = realloc(args, cap * sizeof(char *));
                    if (tmp)
                        args = tmp;
                }
                args[cnt++] = strdup("--");
                continue;
            }
            tok_append(tok, sizeof(tok), &tpos, '-');
            tok_append(tok, sizeof(tok), &tpos, '-');
            continue;
        }

        tok_append(tok, sizeof(tok), &tpos, c);
        line++;
    }

    if (tpos > 0) {
        tok[tpos] = '\0';
        args[cnt] = strdup(tok);
        cnt++;
    }
    args[cnt] = NULL;
    return args;
}

static bool option_takes_value(const char *name) {
    static const char *values[] = {
        "destdir", "DESTDIR", "name", "version", "homepage", "description",
        "depends", "makedepends", "email", "maintainer", "license",
        "build-type", "output", "target", "mirror", "repicent", "hostname",
        "bind", "address", "port", "build:cc", "build:cxx", "build:cflags",
        "build:cxxflags", "build:ldflags", "build:token", "build:use",
        "build:directory", "buildtypes", "uses",
        "type", "algorithm", "builddir", "plugindir", "compress", "config",
        "shared", "tmpfs", "rootfs", "uid", "gid", "allow", NULL
    };
    for (size_t i = 0; values[i]; i++) {
        if (strcmp(name, values[i]) == 0) {
            return true;
        }
    }
    return false;
}

visible char **parse_args(char **args, bool free_strings) {

    size_t len = 0;
    size_t offset = 0;

    if (!args) {
        return NULL;
    }
    for (len = 0; args[len]; len++) {
    }

    bool stop_options = false;
    for (size_t i = 0; i < len; i++) {
        if (!args[i]) {
            continue;
        }
        debug("parse: %s\n", args[i]);
        if (!stop_options && iseq(args[i], "--")) {
            stop_options = true;
            if (free_strings) {
                free(args[i]);
            }
            args[i] = NULL;
            continue;
        }
        if (stop_options) {
            continue;
        }
        if (strlen(args[i]) > 2 && args[i][0] == '-' && args[i][1] == '-') {
            for (offset = 0; args[i][offset] && args[i][offset] != '='; offset++) {
            }
            size_t namelen = offset - 2;
            char *var = calloc(namelen + 1, sizeof(char));
            if (!var) {
                continue;
            }
            memcpy(var, args[i] + 2, namelen);
            var[namelen] = '\0';
            const char *varname = var;
            if (strcmp(var, "destdir") == 0) {
                varname = "DESTDIR";
            } else if (strcmp(var, "build:directory") == 0 || strcmp(var, "builddir") == 0) {
                varname = "BUILD_DIR";
            }
            debug("offset=%lld len=%lld\n", offset, strlen(args[i]));
            bool skip_next = false;
            char *next_to_free = NULL;
            if (offset >= strlen(args[i])) {
                char *next = (i + 1 < len) ? args[i + 1] : NULL;
                if (option_takes_value(var) && next && next[0] != '-') {
                    if (strcmp(varname, "BUILD_DIR") == 0) {
                        size_t nlen = strlen(next);
                        char *dir = (nlen > 0 && next[nlen - 1] == '/')
                                        ? strdup(next)
                                        : build_string("%s/", next);
                        set_value(varname, dir);
                        free(dir);
                    } else {
                        set_value(varname, next);
                    }
                    next_to_free = next;
                    args[i + 1] = NULL;
                    skip_next = true;
                } else {
                    set_bool(varname, true);
                }
            } else {
                size_t vlen = strlen(args[i]) - offset - 1;
                char *val = calloc(vlen + 1, sizeof(char));
                if (val) {
                    memcpy(val, args[i] + offset + 1, vlen);
                    val[vlen] = '\0';
                    if (strcmp(varname, "BUILD_DIR") == 0) {
                        size_t nlen = strlen(val);
                        char *dir = (nlen > 0 && val[nlen - 1] == '/')
                                        ? strdup(val)
                                        : build_string("%s/", val);
                        set_value(varname, dir);
                        free(dir);
                    } else {
                        set_value(varname, val);
                    }
                    free(val);
                }
            }
            free(var);
            if (free_strings) {
                free(args[i]);
                free(next_to_free);
            }
            args[i] = NULL;
            if (skip_next) {
                i++;
            }
        }
    }
    size_t out = 0;
    for (size_t i = 0; i < len; i++) {
        if (args[i] == NULL) {
            continue;
        }
        args[out++] = args[i];
    }
    for (size_t i = out; i <= len; i++) {
        args[i] = NULL;
    }
    return args;
}

static char **parse_line(const char *line) {
    bool stop_expr = false;
    char **ret = tokenize_line(line, &stop_expr);
    // Propagate tokenization failure instead of dereferencing NULL.
    if (!ret) {
        return NULL;
    }
    return parse_args(ret, true);
}

static inline bool is_cond_op(const char *s) {
    return s && (iseq(s, "and") || iseq(s, "or") || iseq(s, "not"));
}

static int eval_cond_chain(char **args, size_t *pos) {
    if (!args[*pos])
        return 1;

    if (iseq(args[*pos], "not")) {
        (*pos)++;
        return !eval_cond_chain(args, pos);
    }

    char *op_name = args[*pos];
    (*pos)++;

    size_t start = *pos;
    size_t count = 0;
    while (args[start + count] && !is_cond_op(args[start + count]))
        count++;

    char **op_args = calloc((count + 1), sizeof(char *));
    if (!op_args) {
        *pos = start + count;
        return 1;
    }
    for (size_t i = 0; i < count; i++)
        op_args[i] = args[start + i];
    op_args[count] = NULL;

    int result = 1;
    Operation op = get_operation_by_name(global->manager, op_name);
    if (op.call && count >= op.min_args)
        result = op.call(op_args);

    free(op_args);
    *pos = start + count;
    return result;
}

static bool eval_conditions(char **args) {
    size_t pos = 0;
    int result = eval_cond_chain(args, &pos);
    while (args[pos]) {
        if (iseq(args[pos], "and")) {
            pos++;
            int right = eval_cond_chain(args, &pos);
            result = (result == 0 && right == 0) ? 0 : 1;
        } else if (iseq(args[pos], "or")) {
            pos++;
            int right = eval_cond_chain(args, &pos);
            result = (result == 0 || right == 0) ? 0 : 1;
        } else {
            break;
        }
    }
    return result == 0;
}

visible int run_script(const char *script) {
    char **lines = split(script, "\n");
    int rc = 0;
    if (!labels) {
        labels = calloc(label_max, sizeof(label));
    }
    if (!while_stack) {
        while_stack = calloc(while_stack_max, sizeof(size_t));
    }
    if (!ret_stack) {
        ret_stack = calloc(ret_stack_max, sizeof(size_t));
    }
    for (size_t i = 0; lines[i]; i++) {
        char *ltmp = strip(lines[i]);
        free(lines[i]);
        // Keep a valid empty string if stripping failed, so later checks do
        // not see a NULL line.
        lines[i] = ltmp ? ltmp : strdup("");
        if (!lines[i]) {
            continue;
        }
        if (startswith(lines[i], "label ")) {
            if (label_cur >= label_max) {
                label_max += 32;
                label *tmp = realloc(labels, sizeof(label) * label_max);
                if (tmp)
                    labels = tmp;
            }
            char *lname = strip(lines[i] + 6);
            labels[label_cur].name = lname ? lname : strdup("");
            labels[label_cur].line = i;
            label_cur++;
        }
    }
    for (size_t i = 0; lines[i]; i++) {
        if (strlen(lines[i]) == 0)
            continue;
        if (lines[i][0] == '#')
            continue;
        debug("script:%s\n", lines[i]);
        char **args = parse_line(lines[i]);
        if (!args || !args[0]) {
            free(args);
            continue;
        }

        if (iseq(args[0], "label")) {
            /* A label containing a ret before the next label is treated as
             * a function body and skipped during normal sequential flow.
             * Plain labels (loops) continue executing inline. */
            bool has_ret = false;
            for (size_t k = i + 1; lines[k]; k++) {
                if (startswith(lines[k], "label "))
                    break;
                if (iseq(lines[k], "ret")) {
                    has_ret = true;
                    break;
                }
            }
            if (has_ret) {
                for (i++; lines[i]; i++) {
                    if (iseq(lines[i], "ret"))
                        break;
                }
                if (lines[i] == NULL) {
                    i--;  // keep the outer loop's i++ on the NULL terminator
                }
            }
            goto args_cleanup;
        }
        if (iseq(args[0], "endif")) {
            goto args_cleanup;
        }
        if (iseq(args[0], "if")) {
            bool cond = eval_conditions(args + 1);
            int level = 1;
            size_t cur = i;
            size_t end = i + 1;
            for (; lines[end]; end++) {
                if (strlen(lines[end]) == 0)
                    continue;
                if (startswith(lines[end], "endif")) {
                    level--;
                    if (level == 0)
                        break;
                } else if (startswith(lines[end], "if ")) {
                    level++;
                }
            }
            if (!lines[end]) {
                char *syntax_err = build_string("syntax error at line %d : endif missing\n", cur);
                error_add(syntax_err);
                free(syntax_err);
                error(1);
                goto args_cleanup_err;
            }
            if (!cond) {
                i = end;  // skip to the matching endif
            }
            goto args_cleanup;
        }
        if (iseq(args[0], "while")) {
            int level = 1;
            size_t cur = i;
            size_t end = i + 1;
            for (; lines[end]; end++) {
                if (strlen(lines[end]) == 0)
                    continue;
                if (startswith(lines[end], "endwhile")) {
                    level--;
                    if (level == 0)
                        break;
                } else if (startswith(lines[end], "while ")) {
                    level++;
                }
            }
            if (!lines[end]) {
                char *syntax_err = build_string("syntax error at line %d : endwhile missing\n", cur);
                error_add(syntax_err);
                free(syntax_err);
                error(1);
                goto args_cleanup_err;
            }
            if (while_depth >= while_stack_max) {
                while_stack_max += 32;
                size_t *tmp = realloc(while_stack, while_stack_max * sizeof(size_t));
                if (tmp)
                    while_stack = tmp;
            }
            if (!eval_conditions(args + 1)) {
                i = end;  // skip to the matching endwhile
            } else {
                while_stack[while_depth++] = i;
            }
            goto args_cleanup;
        }
        if (iseq(args[0], "endwhile")) {
            if (while_depth > 0) {
                i = while_stack[--while_depth] - 1;
            }
            goto args_cleanup;
        }
        if (iseq(args[0], "goto")) {
            if (args[1]) {
                bool found = false;
                for (size_t li = 0; li < label_cur; li++) {
                    if (iseq(labels[li].name, args[1])) {
                        if (ret_depth >= ret_stack_max) {
                            ret_stack_max += 32;
                            size_t *tmp = realloc(ret_stack, ret_stack_max * sizeof(size_t));
                            if (tmp)
                                ret_stack = tmp;
                        }
                        ret_stack[ret_depth++] = i;
                        i = labels[li].line;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    warning(_("Unknown label: %s\n"), args[1]);
                }
            }
            goto args_cleanup;
        }
        if (iseq(args[0], "ret")) {
            if (ret_depth > 0) {
                i = ret_stack[--ret_depth];
            }
            goto args_cleanup;
        }
        if (iseq(args[0], "read") || iseq(args[0], "input")) {
            char buf[1024];
            if (fgets(buf, sizeof(buf), stdin)) {
                size_t blen = strlen(buf);
                while (blen > 0 && (buf[blen - 1] == '\n' || buf[blen - 1] == '\r'))
                    buf[--blen] = '\0';
                if (args[1])
                    set_value(args[1], buf);
            }
            goto args_cleanup;
        }
        if (iseq(args[0], "exit") || iseq(args[0], "bye")) {
            if (args[1])
                rc = atoi(args[1]);
            else
                rc = 0;
            for (size_t j = 0; args[j]; j++)
                free(args[j]);
            free(args);
            break;
        }
        rc = operation_main(global->manager, args[0], args + 1);
    args_cleanup:
        for (size_t j = 0; args[j]; j++)
            free(args[j]);
        free(args);
        continue;
    args_cleanup_err:
        for (size_t j = 0; args[j]; j++)
            free(args[j]);
        free(args);
        labels_unref();
        // Reset the control-flow stacks so the next script starts clean.
        if (while_stack) {
            free(while_stack);
            while_stack = NULL;
            while_stack_max = 32;
            while_depth = 0;
        }
        if (ret_stack) {
            free(ret_stack);
            ret_stack = NULL;
            ret_stack_max = 32;
            ret_depth = 0;
        }
        for (size_t i = 0; lines[i]; i++)
            free(lines[i]);
        free(lines);
        return 1;
    }
    labels_unref();
    if (while_stack) {
        free(while_stack);
        while_stack = NULL;
        while_stack_max = 32;
        while_depth = 0;
    }
    if (ret_stack) {
        free(ret_stack);
        ret_stack = NULL;
        ret_stack_max = 32;
        ret_depth = 0;
    }
    for (size_t i = 0; lines[i]; i++)
        free(lines[i]);
    free(lines);
    return rc;
}

visible int run_interactive_shell(void) {
    char *line = NULL;
    size_t cap = 0;
    int rc = 0;
    bool interactive = isatty(fileno(stdin));
    char *buffer = NULL;

    while (1) {
        if (interactive) {
            printf("Ymp >> ");
            fflush(stdout);
        }
        ssize_t n = getline(&line, &cap, stdin);
        if (n < 0) {
            break;
        }
        char *trimmed = strip(line);
        if (!trimmed) {
            continue;
        }
        if (*trimmed == '\0' || *trimmed == '#') {
            free(trimmed);
            continue;
        }
        if (!buffer) {
            if (startswith(trimmed, "if ") || startswith(trimmed, "while ")) {
                buffer = strdup(trimmed);
                free(trimmed);
                continue;
            }
            if (iseq(trimmed, "exit") || startswith(trimmed, "exit ") ||
                iseq(trimmed, "bye") || startswith(trimmed, "bye ")) {
                rc = 0;
                free(trimmed);
                break;
            }
            rc = run_script(trimmed);
            free(trimmed);
            continue;
        }
        // Collect a multi-line block until its matching terminator.
        size_t buflen = strlen(buffer);
        size_t addlen = strlen(trimmed);
        char *next = calloc(buflen + addlen + 2, 1);
        if (!next) {
            free(trimmed);
            break;
        }
        memcpy(next, buffer, buflen);
        next[buflen] = '\n';
        memcpy(next + buflen + 1, trimmed, addlen);
        free(buffer);
        buffer = next;

        int opens = 0;
        int closes = 0;
        char **lines = split(buffer, "\n");
        for (size_t i = 0; lines && lines[i]; i++) {
            char *entry = strip(lines[i]);
            if (!entry) {
                continue;
            }
            if (startswith(entry, "if ") || startswith(entry, "while ")) {
                opens++;
            } else if (iseq(entry, "endif") || iseq(entry, "endwhile")) {
                closes++;
            }
            free(entry);
        }
        if (lines) {
            for (size_t i = 0; lines[i]; i++) {
                free(lines[i]);
            }
            free(lines);
        }
        free(trimmed);
        if (closes >= opens) {
            rc = run_script(buffer);
            free(buffer);
            buffer = NULL;
        }
    }
    free(buffer);
    free(line);
    return rc;
}
