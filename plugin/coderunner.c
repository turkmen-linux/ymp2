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
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/operations.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <utils/environment.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/process.h>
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
    char *image;
    char *directory;
    char **environs;
    size_t environ_count;
    size_t environ_capacity;
    char **run;
    size_t run_count;
    size_t run_capacity;
} CodeRunnerJob;

typedef struct {
    char *jobs_area;
    char *base_dir;
} CodeRunnerSource;

// Parsed representation of a code-runner job file.
typedef struct {
    char *name;
    char *on_fail;
    char **steps;
    size_t step_count;
    size_t step_capacity;
    CodeRunnerSource *sources;
    size_t source_count;
    size_t source_capacity;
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
    for (size_t i = 0; i < file->source_count; i++) {
        free(file->sources[i].jobs_area);
        free(file->sources[i].base_dir);
    }
    free(file->sources);
    for (size_t i = 0; i < file->step_count; i++) {
        free(file->steps[i]);
    }
    free(file->steps);
    for (size_t i = 0; i < file->job_count; i++) {
        CodeRunnerJob *job = &file->jobs[i];
        free(job->name);
        free(job->uses);
        free(job->image);
        free(job->directory);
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

// Return a newly allocated directory part used as the default job cwd.
static char *cr_dirname_copy(const char *path) {
    if (!path || path[0] == '\0') {
        return strdup(".");
    }
    const char *slash = strrchr(path, '/');
    if (!slash) {
        return strdup(".");
    }
    if (slash == path) {
        return strdup("/");
    }
    size_t len = (size_t) (slash - path);
    char *dir = calloc(len + 1, 1);
    if (dir) {
        memcpy(dir, path, len);
    }
    return dir;
}

static bool cr_add_source(CodeRunnerFile *file, char *jobs_area,
                          const char *base_dir) {
    if (file->source_count >= file->source_capacity) {
        size_t next = file->source_capacity ? file->source_capacity * 2 : 4;
        CodeRunnerSource *tmp =
            realloc(file->sources, next * sizeof(CodeRunnerSource));
        if (!tmp) {
            return false;
        }
        memset(tmp + file->source_capacity, 0,
               (next - file->source_capacity) * sizeof(CodeRunnerSource));
        file->sources = tmp;
        file->source_capacity = next;
    }
    CodeRunnerSource *source = &file->sources[file->source_count++];
    source->jobs_area = jobs_area;
    source->base_dir = base_dir ? strdup(base_dir) : strdup(".");
    return true;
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
    CodeRunnerSource *source = NULL;
    char *job_data = NULL;
    for (size_t i = 0; i < file->source_count; i++) {
        if (file->sources[i].jobs_area &&
            yaml_has_area(file->sources[i].jobs_area, name)) {
            source = &file->sources[i];
            job_data = yaml_get_area(source->jobs_area, name);
            break;
        }
    }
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
    job->image = yaml_get_value(job_data, "image");
    cr_unquote(job->image);
    char *directory = yaml_get_value(job_data, "directory");
    cr_unquote(directory);
    if (directory && directory[0] != '\0') {
        if (directory[0] == '/' || !source || !source->base_dir ||
            source->base_dir[0] == '\0') {
            job->directory = directory;
        } else {
            job->directory = build_string("%s/%s", source->base_dir, directory);
            free(directory);
        }
    } else {
        free(directory);
        job->directory = strdup(source && source->base_dir
                                     ? source->base_dir
                                     : ".");
    }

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

// Parse one job file, append its steps/jobs, then recursively load imports.
// The depth limit guards against circular import chains.
static bool cr_load_data(CodeRunnerFile *file, const char *data,
                         const char *base_dir, int depth) {
    if (!data || depth > 16) {
        return false;
    }
    char *name = yaml_get_value(data, "name");
    cr_unquote(name);
    if (name && name[0] != '\0') {
        free(file->name);
        file->name = name;
    } else {
        free(name);
    }
    char *on_fail = yaml_get_value(data, "on-fail");
    cr_unquote(on_fail);
    if (on_fail && on_fail[0] != '\0') {
        free(file->on_fail);
        file->on_fail = on_fail;
    } else {
        free(on_fail);
    }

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
    char *jobs_area = yaml_has_area(data, "jobs")
                          ? yaml_get_area(data, "jobs")
                          : NULL;
    cr_add_source(file, jobs_area, base_dir);

    int import_count = 0;
    char **imports = yaml_get_array(data, "import", &import_count);
    for (int i = 0; i < import_count; i++) {
        cr_unquote(imports[i]);
        char *import_path = NULL;
        if (imports[i][0] == '/') {
            import_path = strdup(imports[i]);
        } else {
            import_path = build_string("%s/%s", base_dir ? base_dir : ".",
                                       imports[i]);
        }
        char *import_data = import_path ? readfile(import_path) : NULL;
        if (import_data) {
            char *import_dir = cr_dirname_copy(import_path);
            cr_load_data(file, import_data, import_dir, depth + 1);
            free(import_dir);
            free(import_data);
        } else {
            char *msg = build_string(_("Failed to read imported file: %s\n"),
                                     import_path ? import_path : imports[i]);
            error_add(msg);
            free(msg);
        }
        free(import_path);
    }
    if (imports) {
        for (int i = 0; i < import_count; i++) {
            free(imports[i]);
        }
        free(imports);
    }
    return true;
}

// Parse the job file through the ymp YAML parser.
static CodeRunnerFile *cr_parse_file(const char *data, const char *base_dir) {
    if (!data) {
        return NULL;
    }
    CodeRunnerFile *file = calloc(1, sizeof(CodeRunnerFile));
    if (!file) {
        return NULL;
    }
    if (!cr_load_data(file, data, base_dir, 0)) {
        cr_free_file(file);
        free(file);
        return NULL;
    }
    return file;
}

// Run one command with "/bin/bash -c" in a child process whose environment is
// cleared and rebuilt from the job's "key=value" environs entries.
static int cr_run_local_command(const char *command, const char *directory,
                                char **environs, size_t environ_count) {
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
        // Jobs run relative to their configured/base directory.
        if (directory && directory[0] != '\0' && chdir(directory) != 0) {
            _exit(127);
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

static void cr_apply_environs(CodeRunnerJob *job) {
    for (size_t i = 0; i < job->environ_count; i++) {
        const char *env = job->environs[i];
        const char *eq = env ? strchr(env, '=') : NULL;
        if (!eq || eq == env) {
            continue;
        }
        char *key = cr_trim_copy(env, eq);
        if (key) {
            setenv(key, eq + 1, 1);
            free(key);
        }
    }
}

// Locate an executable runner script in the configured plugin directory,
// falling back to the upstream /lib/code-runner directory.
static char *cr_plugin_path(const char *plugin) {
    const char *plugindir = variable_get_value(vars, "plugindir");
    if (!plugindir || plugindir[0] == '\0') {
        plugindir = "/lib/code-runner/";
    }
    char *path = build_string("%s/%s", plugindir, plugin);
    if (path && isfile(path) && access(path, X_OK) == 0) {
        return path;
    }
    free(path);
    if (strcmp(plugindir, "/lib/code-runner/") != 0) {
        path = build_string("/lib/code-runner/%s", plugin);
        if (path && isfile(path) && access(path, X_OK) == 0) {
            return path;
        }
        free(path);
    }
    return NULL;
}

// Run an external runner script using ymp1's ACTION/IMAGE/DIRECTORY/COMMAND
// protocol. The parent environment is restored after the plugin finishes.
static int cr_run_external(CodeRunnerJob *job, const char *plugin,
                           const char *plugin_path) {
    print("Init plugin:%s\n", plugin);
    save_env();
    clear_env();
    setenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 1);
    cr_apply_environs(job);
    setenv("IMAGE", job->image ? job->image : "", 1);
    setenv("DIRECTORY", job->directory ? job->directory : ".", 1);
    char *plugin_args[] = { (char *) plugin_path, NULL };
    setenv("ACTION", "init", 1);
    run_args(plugin_args);
    print("Run plugin:%s\n", plugin);
    int status = 0;
    for (size_t i = 0; i < job->run_count; i++) {
        setenv("ACTION", "run", 1);
        setenv("COMMAND", job->run[i] ? job->run[i] : "", 1);
        status = run_args(plugin_args);
        if (status != 0) {
            if (job->name) {
                fprintf(stderr, "Failed:%s\n", job->name);
            }
            break;
        }
        if (job->name) {
            fprintf(stderr, "Finish:%s\n", job->name);
        }
    }
    print("Clean plugin:%s\n", plugin);
    setenv("ACTION", "clean", 1);
    run_args(plugin_args);
    restore_env();
    return status;
}

// Execute all commands in a job, either through an external runner plugin or
// the built-in local runner. Execution stops at the first failing command.
static int cr_run_job(CodeRunnerJob *job) {
    const char *plugin = (job->uses && job->uses[0]) ? job->uses : "local";
    print("Run operation:%s\n", job->name ? job->name : "");
    // Prefer an external runner script when present; otherwise use built-in local.
    char *plugin_path = cr_plugin_path(plugin);
    if (plugin_path) {
        int status = cr_run_external(job, plugin, plugin_path);
        free(plugin_path);
        return status;
    }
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
        status = cr_run_local_command(job->run[i], job->directory,
                                      job->environs, job->environ_count);
        if (status != 0) {
            fprintf(stderr, "Failed:%s\n", job->name ? job->name : "");
            break;
        }
        fprintf(stderr, "Finish:%s\n", job->name ? job->name : "");
    }
    print("Clean plugin:%s\n", plugin);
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
    char *base_dir = cr_dirname_copy(path);
    CodeRunnerFile *file = cr_parse_file(data, base_dir);
    free(base_dir);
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
