/*
 * code-runner plugin
 *
 * Registers the "code-runner" operation (alias "cdrn"). A job file is a small
 * YAML-like document with top-level name, on-fail, steps and jobs keys. Each
 * job currently supports the local runner: its commands are executed in order
 * through "/bin/bash -c" in a clean child environment containing only a
 * standard PATH plus the entries listed in the job's environs field.
 *
 * Job files are parsed with the ymp YAML helpers in utils/yaml.h.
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
#include <utils/yaml.h>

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
    char *jobs_area;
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
    free(file->jobs_area);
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

// Remove trailing line endings from a parsed value in place.
static void cr_strip_trailing_newlines(char *value) {
    if (!value) {
        return;
    }
    size_t len = strlen(value);
    while (len > 0 && (value[len - 1] == '\n' || value[len - 1] == '\r')) {
        value[--len] = '\0';
    }
}

// Parse one job from the jobs area using the ymp YAML helpers. Jobs are loaded
// lazily by name because only steps and the on-fail job can be executed.
static CodeRunnerJob *cr_parse_job(CodeRunnerFile *file, const char *name) {
    if (!file || !name) {
        return NULL;
    }
    CodeRunnerJob *existing = cr_find_job(file, name);
    if (existing) {
        return existing;
    }
    if (!file->jobs_area || !yaml_has_area(file->jobs_area, name)) {
        return NULL;
    }
    char *job_data = yaml_get_area(file->jobs_area, name);
    if (!job_data) {
        return NULL;
    }
    CodeRunnerJob *job = cr_add_job(file);
    if (!job) {
        free(job_data);
        return NULL;
    }
    job->name = strdup(name);
    job->uses = yaml_get_value(job_data, "uses");
    cr_unquote(job->uses);

    int count = 0;
    char **items = yaml_get_array(job_data, "environs", &count);
    for (int i = 0; i < count; i++) {
        cr_unquote(items[i]);
        cr_list_add(&job->environs, &job->environ_count,
                    &job->environ_capacity, items[i]);
    }
    if (items) {
        for (int i = 0; i < count; i++) {
            free(items[i]);
        }
        free(items);
    }

    char *run_value = yaml_get_value(job_data, "run");
    if (run_value && (run_value[0] == '|' || run_value[0] == '>')) {
        char *block = yaml_get_area(job_data, "run");
        if (block) {
            cr_strip_trailing_newlines(block);
            if (block[0] != '\0') {
                cr_list_add(&job->run, &job->run_count, &job->run_capacity,
                            block);
            }
            free(block);
        }
    } else if (run_value && run_value[0] != '\0' && run_value[0] != '[') {
        cr_unquote(run_value);
        cr_list_add(&job->run, &job->run_count, &job->run_capacity, run_value);
    } else {
        count = 0;
        items = yaml_get_array(job_data, "run", &count);
        for (int i = 0; i < count; i++) {
            cr_unquote(items[i]);
            cr_list_add(&job->run, &job->run_count, &job->run_capacity,
                        items[i]);
        }
        if (items) {
            for (int i = 0; i < count; i++) {
                free(items[i]);
            }
            free(items);
        }
    }
    free(run_value);
    free(job_data);
    return job;
}

// Parse the job file through the ymp YAML parser.
static CodeRunnerFile *cr_parse_file(const char *data) {
    if (!data) {
        return NULL;
    }
    CodeRunnerFile *file = calloc(1, sizeof(CodeRunnerFile));
    if (!file) {
        return NULL;
    }
    file->name = yaml_get_value(data, "name");
    cr_unquote(file->name);
    file->on_fail = yaml_get_value(data, "on-fail");
    cr_unquote(file->on_fail);

    int step_count = 0;
    char **steps = yaml_get_array(data, "steps", &step_count);
    for (int i = 0; i < step_count; i++) {
        cr_unquote(steps[i]);
        cr_list_add(&file->steps, &file->step_count, &file->step_capacity,
                    steps[i]);
    }
    if (steps) {
        for (int i = 0; i < step_count; i++) {
            free(steps[i]);
        }
        free(steps);
    }
    if (yaml_has_area(data, "jobs")) {
        file->jobs_area = yaml_get_area(data, "jobs");
    }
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
        CodeRunnerJob *job = cr_parse_job(file, step);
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
                CodeRunnerJob *fail_job = cr_parse_job(file, file->on_fail);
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
