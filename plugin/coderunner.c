/*
 * code-runner plugin
 *
 * Registers the "code-runner" operation (alias "cdrn"). A job file is a small
 * YAML-like document with top-level name, on-fail, steps and jobs keys. Each
 * job currently supports the local runner: its commands are executed in order
 * through "/bin/bash -c" in a clean child environment containing only a
 * standard PATH plus the entries listed in the job's environs field.
 *
 * Parsing is intentionally self-contained so this operation does not depend on
 * the ymp2 build/YAML helpers beyond reading the job file and writing errors.
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/operations.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/string.h>

static VariableManager *vars;
static Ymp *ymp_instance;

// Starter job file written by "code-runner --create FILE".
static const char *code_runner_template =
    "\nname: example\n"
    "on-fail: fail-job\n"
    "\n"
    "steps:\n"
    "  - main\n"
    "\n"
    "jobs:\n"
    "  main:\n"
    "    uses: local\n"
    "    image: undefined\n"
    "    environs:\n"
    "      - prefix=/usr\n"
    "    run:\n"
    "      - echo hello world\n"
    "\n"
    "  fail-job:\n"
    "    uses: local\n"
    "    image: undefined\n"
    "    run: |\n"
    "      echo \"Failed\"\n"
    "\n"
    "\n"
    "\n";

// One job entry from the "jobs" mapping.
typedef struct {
    char *name;
    char *uses;
    char **environs;
    size_t environ_count;
    size_t environ_capacity;
    char **run;
    size_t run_count;
    size_t run_capacity;
} CodeRunnerJob;

// Parsed representation of a code-runner job file.
typedef struct {
    char *name;
    char *on_fail;
    char **steps;
    size_t step_count;
    size_t step_capacity;
    CodeRunnerJob *jobs;
    size_t job_count;
    size_t job_capacity;
} CodeRunnerFile;

// Return a newly allocated copy of [start, end) with surrounding whitespace
// removed. If end is NULL, the input is treated as NUL-terminated.
static char *cr_trim_copy(const char *start, const char *end) {
    if (!start) {
        return strdup("");
    }
    if (!end) {
        end = start + strlen(start);
    }
    while (start < end &&
           (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n')) {
        start++;
    }
    while (end > start &&
           (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) {
        end--;
    }
    size_t len = (size_t) (end - start);
    char *ret = calloc(len + 1, sizeof(char));
    if (!ret) {
        return NULL;
    }
    memcpy(ret, start, len);
    return ret;
}

// Strip one matching pair of surrounding single or double quotes in place.
static char *cr_unquote(char *value) {
    if (!value) {
        return NULL;
    }
    size_t len = strlen(value);
    if (len >= 2 &&
        ((value[0] == '"' && value[len - 1] == '"') ||
         (value[0] == '\'' && value[len - 1] == '\''))) {
        value[len - 1] = '\0';
        memmove(value, value + 1, len - 1);
    }
    return value;
}

// Append a duplicated string to a growable string list.
static bool cr_list_add(char ***list, size_t *count, size_t *capacity, const char *value) {
    if (*count >= *capacity) {
        size_t new_capacity = *capacity ? *capacity * 2 : 8;
        char **new_list = realloc(*list, new_capacity * sizeof(char *));
        if (!new_list) {
            return false;
        }
        *list = new_list;
        *capacity = new_capacity;
    }
    char *copy = strdup(value ? value : "");
    if (!copy) {
        return false;
    }
    (*list)[(*count)++] = copy;
    return true;
}

// Allocate the next zero-initialized job slot in a parsed file.
static CodeRunnerJob *cr_add_job(CodeRunnerFile *file) {
    if (file->job_count >= file->job_capacity) {
        size_t new_capacity = file->job_capacity ? file->job_capacity * 2 : 8;
        CodeRunnerJob *new_jobs =
            realloc(file->jobs, new_capacity * sizeof(CodeRunnerJob));
        if (!new_jobs) {
            return NULL;
        }
        memset(new_jobs + file->job_capacity, 0,
               (new_capacity - file->job_capacity) * sizeof(CodeRunnerJob));
        file->jobs = new_jobs;
        file->job_capacity = new_capacity;
    }
    return &file->jobs[file->job_count++];
}

// Look up a job by name.
static CodeRunnerJob *cr_find_job(CodeRunnerFile *file, const char *name) {
    for (size_t i = 0; i < file->job_count; i++) {
        if (file->jobs[i].name && strcmp(file->jobs[i].name, name) == 0) {
            return &file->jobs[i];
        }
    }
    return NULL;
}

// Release all allocations owned by a parsed job file.
static void cr_free_file(CodeRunnerFile *file) {
    if (!file) {
        return;
    }
    free(file->name);
    free(file->on_fail);
    for (size_t i = 0; i < file->step_count; i++) {
        free(file->steps[i]);
    }
    free(file->steps);
    for (size_t i = 0; i < file->job_count; i++) {
        CodeRunnerJob *job = &file->jobs[i];
        free(job->name);
        free(job->uses);
        for (size_t j = 0; j < job->environ_count; j++) {
            free(job->environs[j]);
        }
        free(job->environs);
        for (size_t j = 0; j < job->run_count; j++) {
            free(job->run[j]);
        }
        free(job->run);
    }
    free(file->jobs);
    memset(file, 0, sizeof(*file));
}

// Count leading spaces/tabs used to determine YAML-like nesting.
static size_t cr_line_indent(const char *line) {
    size_t indent = 0;
    while (line && (line[indent] == ' ' || line[indent] == '\t')) {
        indent++;
    }
    return indent;
}

// Parse a flow-style list such as "[a, b, \"c\"]" into a string list.
static bool cr_parse_inline_list(char ***list, size_t *count, size_t *capacity,
                                 const char *value) {
    char *copy = strdup(value);
    if (!copy) {
        return false;
    }
    size_t len = strlen(copy);
    while (len > 0 && (copy[len - 1] == '\r' || copy[len - 1] == '\n' || copy[len - 1] == ' ')) {
        copy[--len] = '\0';
    }
    char *start = copy;
    while (*start == '[' || *start == ' ') {
        start++;
    }
    len = strlen(start);
    while (len > 0 && (start[len - 1] == ']' || start[len - 1] == ' ')) {
        start[--len] = '\0';
    }
    char *save = NULL;
    for (char *item = strtok_r(start, ",", &save); item;
         item = strtok_r(NULL, ",", &save)) {
        char *trimmed = cr_trim_copy(item, NULL);
        if (trimmed) {
            cr_unquote(trimmed);
            cr_list_add(list, count, capacity, trimmed);
            free(trimmed);
        }
    }
    free(copy);
    return true;
}

// Convert a literal "|" or ">" block into one command string, removing the
// common indentation of the block's non-empty lines.
static void cr_add_block_command(CodeRunnerJob *job, char **lines,
                                 size_t start, size_t end, size_t field_indent) {
    size_t block_indent = (size_t) -1;
    for (size_t i = start; i < end; i++) {
        size_t len = 0;
        while (lines[i][len] && lines[i][len] != '\r') {
            len++;
        }
        if (len == 0) {
            continue;
        }
        size_t indent = cr_line_indent(lines[i]);
        if (indent <= field_indent) {
            continue;
        }
        if (indent < block_indent) {
            block_indent = indent;
        }
    }
    if (block_indent == (size_t) -1) {
        block_indent = field_indent + 2;
    }
    size_t total = 1;
    for (size_t i = start; i < end; i++) {
        size_t len = 0;
        while (lines[i][len] && lines[i][len] != '\r') {
            len++;
        }
        total += len + 1;
    }
    char *block = calloc(total, sizeof(char));
    if (!block) {
        return;
    }
    for (size_t i = start; i < end; i++) {
        size_t len = 0;
        while (lines[i][len] && lines[i][len] != '\r') {
            len++;
        }
        if (len == 0) {
            strcat(block, "\n");
            continue;
        }
        size_t indent = cr_line_indent(lines[i]);
        size_t skip = indent < block_indent ? indent : block_indent;
        strcat(block, lines[i] + skip);
        strcat(block, "\n");
    }
    size_t blen = strlen(block);
    while (blen > 0 && block[blen - 1] == '\n') {
        block[--blen] = '\0';
    }
    if (block[0] != '\0') {
        cr_list_add(&job->run, &job->run_count, &job->run_capacity, block);
    }
    free(block);
}

// Parse the indentation-sensitive job file format. The parser recognizes the
// top-level name/on-fail/steps/jobs keys, list and block forms for steps,
// environs and run, and ignores comments and blank lines.
static CodeRunnerFile *cr_parse_file(const char *data) {
    CodeRunnerFile *file = calloc(1, sizeof(CodeRunnerFile));
    if (!file) {
        return NULL;
    }
    char **lines = split(data, "\n");
    if (!lines) {
        free(file);
        return NULL;
    }
    size_t line_count = 0;
    while (lines[line_count]) {
        line_count++;
    }
    enum { SEC_NONE, SEC_STEPS, SEC_JOBS } section = SEC_NONE;
    CodeRunnerJob *current_job = NULL;
    size_t job_indent = 0;
    for (size_t i = 0; i < line_count; i++) {
        char *raw = lines[i];
        size_t indent = cr_line_indent(raw);
        char *content = raw + indent;
        char *trimmed = cr_trim_copy(content, NULL);
        if (!trimmed) {
            continue;
        }
        if (trimmed[0] == '\0' || trimmed[0] == '#') {
            free(trimmed);
            continue;
        }
        if (indent == 0) {
            current_job = NULL;
            char *colon = strchr(trimmed, ':');
            if (!colon) {
                free(trimmed);
                section = SEC_NONE;
                continue;
            }
            *colon = '\0';
            char *key = cr_trim_copy(trimmed, NULL);
            char *value = cr_trim_copy(colon + 1, NULL);
            cr_unquote(value);
            if (strcmp(key, "name") == 0) {
                free(file->name);
                file->name = value;
                value = NULL;
            } else if (strcmp(key, "on-fail") == 0) {
                free(file->on_fail);
                file->on_fail = value;
                value = NULL;
            } else if (strcmp(key, "steps") == 0) {
                section = SEC_STEPS;
                if (value && value[0] == '[') {
                    cr_parse_inline_list(&file->steps, &file->step_count,
                                         &file->step_capacity, value);
                }
            } else if (strcmp(key, "jobs") == 0) {
                section = SEC_JOBS;
                job_indent = 0;
            } else {
                section = SEC_NONE;
            }
            free(key);
            free(value);
            free(trimmed);
            continue;
        }
        if (section == SEC_STEPS) {
            if (strncmp(trimmed, "- ", 2) == 0) {
                char *step = cr_trim_copy(trimmed + 2, NULL);
                if (step) {
                    cr_unquote(step);
                    cr_list_add(&file->steps, &file->step_count,
                                &file->step_capacity, step);
                    free(step);
                }
            }
            free(trimmed);
            continue;
        }
        if (section != SEC_JOBS) {
            free(trimmed);
            continue;
        }
        if (job_indent == 0) {
            job_indent = indent;
        }
        if (indent == job_indent) {
            char *colon = strchr(trimmed, ':');
            if (colon) {
                char *job_name = cr_trim_copy(trimmed, colon);
                if (job_name) {
                    cr_unquote(job_name);
                    current_job = cr_add_job(file);
                    if (current_job) {
                        current_job->name = job_name;
                    } else {
                        free(job_name);
                    }
                }
            }
            free(trimmed);
            continue;
        }
        if (!current_job || indent < job_indent) {
            free(trimmed);
            continue;
        }
        char *colon = strchr(trimmed, ':');
        if (!colon) {
            free(trimmed);
            continue;
        }
        *colon = '\0';
        char *key = cr_trim_copy(trimmed, NULL);
        char *value = cr_trim_copy(colon + 1, NULL);
        if (!key || !value) {
            free(key);
            free(value);
            free(trimmed);
            continue;
        }
        if (strcmp(key, "uses") == 0) {
            cr_unquote(value);
            free(current_job->uses);
            current_job->uses = value;
            value = NULL;
        } else if (strcmp(key, "environs") == 0) {
            if (value[0] == '[') {
                cr_parse_inline_list(&current_job->environs,
                                     &current_job->environ_count,
                                     &current_job->environ_capacity, value);
            } else if (value[0] == '\0') {
                size_t j = i + 1;
                for (; j < line_count; j++) {
                    size_t child_indent = cr_line_indent(lines[j]);
                    char *child = lines[j] + child_indent;
                    char *child_trim = cr_trim_copy(child, NULL);
                    if (!child_trim) {
                        continue;
                    }
                    if (child_trim[0] == '\0') {
                        free(child_trim);
                        continue;
                    }
                    if (child_indent <= indent ||
                        strncmp(child_trim, "- ", 2) != 0) {
                        free(child_trim);
                        break;
                    }
                    char *env = cr_trim_copy(child_trim + 2, NULL);
                    if (env) {
                        cr_unquote(env);
                        cr_list_add(&current_job->environs,
                                    &current_job->environ_count,
                                    &current_job->environ_capacity, env);
                        free(env);
                    }
                    free(child_trim);
                }
                i = j > 0 ? j - 1 : i;
            }
        } else if (strcmp(key, "run") == 0) {
            if (value[0] == '[') {
                cr_parse_inline_list(&current_job->run,
                                     &current_job->run_count,
                                     &current_job->run_capacity, value);
            } else if (value[0] == '|' || value[0] == '>') {
                size_t j = i + 1;
                for (; j < line_count; j++) {
                    size_t raw_len = 0;
                    while (lines[j][raw_len] && lines[j][raw_len] != '\r') {
                        raw_len++;
                    }
                    if (raw_len == 0) {
                        continue;
                    }
                    if (cr_line_indent(lines[j]) <= indent) {
                        break;
                    }
                }
                cr_add_block_command(current_job, lines, i + 1, j, indent);
                i = j > 0 ? j - 1 : i;
            } else if (value[0] != '\0') {
                cr_unquote(value);
                cr_list_add(&current_job->run, &current_job->run_count,
                            &current_job->run_capacity, value);
            } else {
                size_t j = i + 1;
                for (; j < line_count; j++) {
                    size_t child_indent = cr_line_indent(lines[j]);
                    char *child = lines[j] + child_indent;
                    char *child_trim = cr_trim_copy(child, NULL);
                    if (!child_trim) {
                        continue;
                    }
                    if (child_trim[0] == '\0') {
                        free(child_trim);
                        continue;
                    }
                    if (child_indent <= indent ||
                        strncmp(child_trim, "- ", 2) != 0) {
                        free(child_trim);
                        break;
                    }
                    char *cmd = cr_trim_copy(child_trim + 2, NULL);
                    if (cmd) {
                        cr_list_add(&current_job->run, &current_job->run_count,
                                    &current_job->run_capacity, cmd);
                        free(cmd);
                    }
                    free(child_trim);
                }
                i = j > 0 ? j - 1 : i;
            }
        }
        free(key);
        free(value);
        free(trimmed);
    }
    for (size_t i = 0; i < line_count; i++) {
        free(lines[i]);
    }
    free(lines);
    return file;
}

// Run one command with "/bin/bash -c" in a child process whose environment is
// cleared and rebuilt from the job's "key=value" environs entries.
static int cr_run_local_command(const char *command, char **environs, size_t environ_count) {
    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) {
        return 1;
    }
    if (pid == 0) {
        clearenv();
        setenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 1);
        for (size_t i = 0; i < environ_count; i++) {
            const char *env = environs[i];
            const char *eq = env ? strchr(env, '=') : NULL;
            if (!eq || eq == env) {
                continue;
            }
            char *key = cr_trim_copy(env, eq);
            const char *value = eq + 1;
            if (key) {
                setenv(key, value, 1);
                free(key);
            }
        }
        char *args[] = { (char *) "/bin/bash", (char *) "-c", (char *) command, NULL };
        execv(args[0], args);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        return 1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return 1;
}

// Execute all commands in a job. Only the built-in local runner is supported;
// execution stops at the first failing command.
static int cr_run_job(CodeRunnerJob *job) {
    const char *plugin = (job->uses && job->uses[0]) ? job->uses : "local";
    print("Run operation:%s\n", job->name ? job->name : "");
    if (!iseq(plugin, "local")) {
        char *msg = build_string(_("Unsupported code-runner plugin: %s\n"), plugin);
        error_add(msg);
        free(msg);
        return 1;
    }
    print("Init plugin:%s\n", plugin);
    print("Run plugin:%s\n", plugin);
    int status = 0;
    for (size_t i = 0; i < job->run_count; i++) {
        status = cr_run_local_command(job->run[i], job->environs, job->environ_count);
        if (status != 0) {
            break;
        }
        fprintf(stderr, "Finish:%s\n", job->name ? job->name : "");
    }
    print("Clean plugin:%s\n", plugin);
    if (status != 0 && job->name) {
        fprintf(stderr, "Failed:%s\n", job->name);
    }
    return status;
}

// Run the file's steps in order. On failure, run the optional on-fail job
// before reporting the original failure.
static int cr_run_steps(CodeRunnerFile *file) {
    if (!file->step_count) {
        return 0;
    }
    for (size_t i = 0; i < file->step_count; i++) {
        const char *step = file->steps[i];
        CodeRunnerJob *job = cr_find_job(file, step);
        if (!job) {
            char *msg = build_string(_("Job not found: %s\n"), step);
            error_add(msg);
            free(msg);
            fprintf(stderr, "Failed:%s\n", step);
            return 1;
        }
        int status = cr_run_job(job);
        if (status != 0) {
            if (file->on_fail && file->on_fail[0]) {
                CodeRunnerJob *fail_job = cr_find_job(file, file->on_fail);
                if (fail_job) {
                    int fail_status = cr_run_job(fail_job);
                    if (fail_status != 0) {
                        status = fail_status;
                    }
                } else {
                    char *msg = build_string(_("Job not found: %s\n"), file->on_fail);
                    error_add(msg);
                    free(msg);
                }
            }
            char *msg = build_string(_("Line 0: Process: code-runner failed. Exited with %d.\n"), status);
            error_add(msg);
            free(msg);
            return status ? status : 1;
        }
    }
    return 0;
}

// Read, parse and run a single job file.
static int cr_run_path(const char *path) {
    char *data = readfile(path);
    if (!data) {
        char *msg = build_string(_("Failed to read file: %s\n"), path);
        error_add(msg);
        free(msg);
        return 1;
    }
    CodeRunnerFile *file = cr_parse_file(data);
    free(data);
    if (!file) {
        error_add(_("Failed to parse code-runner job file.\n"));
        return 1;
    }
    int status = cr_run_steps(file);
    cr_free_file(file);
    free(file);
    return status;
}

// Operation entry point for "code-runner". With --create, write the starter
// template to the first argument; otherwise run each argument as a job file.
static int coderunner_main(char **args) {
    if (iseq(variable_get_value(vars, "create"), "true")) {
        if (!args || !args[0]) {
            char *help_args[] = { "code-runner", NULL };
            return operation_main(ymp_instance->manager, "help", help_args);
        }
        writefile(args[0], code_runner_template);
        if (!isfile(args[0])) {
            char *msg = build_string(_("Failed to create job file: %s\n"), args[0]);
            error_add(msg);
            free(msg);
            return 1;
        }
        return 0;
    }
    if (!args || !args[0]) {
        char *help_args[] = { "code-runner", NULL };
        return operation_main(ymp_instance->manager, "help", help_args);
    }
    const char *plugindir = variable_get_value(vars, "plugindir");
    if (plugindir && strlen(plugindir) > 0 && !isdir(plugindir)) {
        warning(_("%s directory does not exists.\n"), plugindir);
    }
    int status = 0;
    for (size_t i = 0; args[i]; i++) {
        status = cr_run_path(args[i]);
        if (status != 0) {
            return status;
        }
    }
    return status;
}

// Register the code-runner operation when the plugin shared object is loaded.
visible void plugin_init(Ymp *ymp) {
    vars = ymp->variables;
    ymp_instance = ymp;
    Operation op;
    memset(&op, 0, sizeof(op));
    op.name = "code-runner";
    op.alias = "cdrn";
    op.description = _("Run code-runner jobs.");
    op.min_args = 0;
    op.help = help_new();
    help_add_parameter(op.help, "--create", _("create new from template"));
    help_add_parameter(op.help, "--plugindir", _("plugin directory"));
    op.call = (callback) coderunner_main;
    operation_register(ymp->manager, op);
}
