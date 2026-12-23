/*
 * Shell-oriented compatibility operations for ympsh scripts: string/regex
 * matching, directory and environment helpers, numeric conditions/calculator,
 * logic negation, terminal helpers, chroot and stdin-facing utilities.
 */

#include <errno.h>
#include <regex.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/operations.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <utils/array.h>
#include <utils/environment.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/process.h>
#include <utils/string.h>

// Use POSIX extended regex; status 0 means matched (condition-true).
static int match_fn(char **args) {
    if (!args[0] || !args[1]) {
        return 1;
    }
    regex_t re;
    if (regcomp(&re, args[0], REG_EXTENDED | REG_NOSUB) != 0) {
        error_add("Invalid regular expression.\n");
        return 1;
    }
    int status = regexec(&re, args[1], 0, NULL, 0);
    regfree(&re);
    return status == 0 ? 0 : 1;
}

// Change to each directory argument in order, continuing past failures.
static int cd_fn(char **args) {
    int status = 0;
    for (size_t i = 0; args[i]; i++) {
        if (chdir(args[i]) != 0) {
            char *msg = build_string(_("Failed to change directory: %s\n"), args[i]);
            error_add(msg);
            free(msg);
            status = 1;
        }
    }
    return status;
}

// Copy named ymp variables into the process environment.
static int export_fn(char **args) {
    for (size_t i = 0; args[i]; i++) {
        setenv(args[i], get_value(args[i]), 1);
    }
    return 0;
}

// Numeric comparisons returning operation status 0 (true) or 1 (false).
static int lt_fn(char **args) {
    if (!args[0] || !args[1]) {
        return 1;
    }
    return strtod(args[0], NULL) < strtod(args[1], NULL) ? 0 : 1;
}

static int gt_fn(char **args) {
    if (!args[0] || !args[1]) {
        return 1;
    }
    return strtod(args[0], NULL) > strtod(args[1], NULL) ? 0 : 1;
}

// Evaluate "VAR A OP B" for + - * / and store the formatted result in VAR.
static int calc_fn(char **args) {
    if (!args[0] || !args[1] || !args[2] || !args[3]) {
        return 1;
    }
    double left = strtod(args[1], NULL);
    double right = strtod(args[3], NULL);
    double result = 0;
    if (strcmp(args[2], "+") == 0) {
        result = left + right;
    } else if (strcmp(args[2], "-") == 0) {
        result = left - right;
    } else if (strcmp(args[2], "*") == 0) {
        result = left * right;
    } else if (strcmp(args[2], "/") == 0) {
        if (right == 0) {
            error_add(_("Division by zero.\n"));
            return 1;
        }
        result = left / right;
    } else {
        error_add(_("Invalid calculator operator.\n"));
        return 1;
    }
    char value[64];
    snprintf(value, sizeof(value), "%.15g", result);
    set_value(args[0], value);
    return 0;
}

// Negate another operation's status without invoking operation_main so the
// inner operation does not print a failure warning.
static int not_fn(char **args) {
    if (!args[0]) {
        return 1;
    }
    Operation op = get_operation_by_name(global->manager, args[0]);
    if (!op.call) {
        return 1;
    }
    size_t count = 0;
    while (args[1 + count]) {
        count++;
    }
    if (count < op.min_args) {
        return 1;
    }
    int status = op.call(args + 1);
    return status == 0 ? 1 : 0;
}

// Read one line from stdin (trimming CR/LF) and store it in VAR.
static int read_fn(char **args) {
    char *line = NULL;
    size_t cap = 0;
    ssize_t n = getline(&line, &cap, stdin);
    if (n < 0) {
        free(line);
        return 1;
    }
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
        line[--n] = '\0';
    }
    if (args[0]) {
        set_value(args[0], line);
    }
    free(line);
    return 0;
}

// Return the requested exit code as this operation's status.
static int exit_fn(char **args) {
    return args[0] ? atoi(args[0]) : 0;
}

// Emit the terminal reset/clear escape sequence.
static int clear_fn(char **args) {
    (void) args;
    printf("\033c");
    fflush(stdout);
    return 0;
}

// Set the terminal window title using the OSC escape sequence.
static int title_fn(char **args) {
    char *title = join(" ", args);
    printf("\033]0;%s\007", title ? title : "");
    fflush(stdout);
    free(title);
    return 0;
}

// Read all of a file, or stdin when path is NULL/"-", for display helpers.
static char *read_input(const char *path, bool *ok) {
    if (ok) {
        *ok = false;
    }
    if (!path || strcmp(path, "-") == 0) {
        size_t cap = 256, len = 0;
        char *data = calloc(cap, 1);
        if (!data) {
            return NULL;
        }
        char line[1024];
        while (fgets(line, sizeof(line), stdin)) {
            size_t n = strlen(line);
            if (len + n + 1 > cap) {
                while (len + n + 1 > cap) {
                    cap *= 2;
                }
                char *tmp = realloc(data, cap);
                if (!tmp) {
                    free(data);
                    return NULL;
                }
                data = tmp;
            }
            memcpy(data + len, line, n);
            len += n;
            data[len] = '\0';
        }
        if (ok) {
            *ok = true;
        }
        return data;
    }
    char *data = readfile(path);
    if (data && ok) {
        *ok = true;
    }
    return data;
}

// Print data centered inside an ASCII box, optionally followed by ASCII art.
static void print_box(const char *data, const char *art) {
    size_t width = 0;
    char **lines = split(data ? data : "", "\n");
    for (size_t i = 0; lines && lines[i]; i++) {
        size_t len = strlen(lines[i]);
        if (len > width) {
            width = len;
        }
    }
    width += 2;
    printf(" + ");
    for (size_t i = 0; i < width; i++) {
        putchar('-');
    }
    printf(" +\n");
    for (size_t i = 0; lines && lines[i]; i++) {
        size_t len = strlen(lines[i]);
        size_t space = width - len;
        printf("|");
        for (size_t j = 0; j < space / 2; j++) {
            putchar(' ');
        }
        fputs(lines[i], stdout);
        for (size_t j = 0; j < space / 2; j++) {
            putchar(' ');
        }
        if (space % 2) {
            putchar(' ');
        }
        printf("|\n");
    }
    printf(" + ");
    for (size_t i = 0; i < width; i++) {
        putchar('-');
    }
    printf(" +\n");
    if (art) {
        fputs(art, stdout);
    }
    for (size_t i = 0; lines && lines[i]; i++) {
        free(lines[i]);
    }
    free(lines);
}

// Demo operation: box the given text/file/stdin with bundled ASCII art.
static int amogus_fn(char **args) {
    bool ok = false;
    char *data = read_input(args[0] ? args[0] : "-", &ok);
    if (!ok) {
        return 1;
    }
    char *art = readfile(":/amogus.txt");
    print_box(data, art ? art : "");
    free(art);
    free(data);
    return 0;
}

// Demo operation: print each character in a random ANSI color.
static int shitcat_fn(char **args) {
    bool ok = false;
    char *data = read_input(args[0] ? args[0] : "-", &ok);
    if (!ok) {
        return 1;
    }
    srand((unsigned) time(NULL));
    for (size_t i = 0; data[i]; i++) {
        if (get_bool("no-color")) {
            putchar(data[i]);
        } else {
            printf("\033[%dm%c\033[0m", 31 + (rand() % 7), data[i]);
        }
    }
    fflush(stdout);
    free(data);
    return 0;
}

// Best-effort silent bind mount/umount helper used by chroot_fn().
static void run_mount_check(const char *action, const char *src, const char *dst) {
    char *cmd[] = { (char *) "mount", (char *) action, (char *) "--bind",
                    (char *) src, (char *) dst, NULL };
    run_args_silent(cmd);
}

// Bind system pseudo-filesystems, run the command in chroot, then unmount.
static int chroot_fn(char **args) {
    if (!args[0]) {
        return 1;
    }
    if (geteuid() != 0) {
        error_add(_("You must be root!\n"));
        return 1;
    }
    char *rootfs = args[0];
    char *cmd = args[1] ? join(" ", args + 1) : strdup("/bin/sh");
    bool custom_env = get_bool("envs");
    if (!custom_env) {
        save_env();
        clear_env();
        setenv("PATH", "/sbin:/bin:/usr/sbin:/usr/bin", 1);
    }
    const char *mounts[] = { "dev", "sys", "proc", "run", NULL };
    for (size_t i = 0; mounts[i]; i++) {
        char *src = build_string("/%s", mounts[i]);
        char *dst = build_string("%s/%s", rootfs, mounts[i]);
        if (isdir(src) && isdir(dst)) {
            run_mount_check("--bind", src, dst);
        }
        free(src);
        free(dst);
    }
    char *chroot_args[] = { (char *) "chroot", rootfs, (char *) "sh",
                            (char *) "-c", cmd, NULL };
    int status = run_args(chroot_args);
    for (size_t i = 0; mounts[i]; i++) {
        char *dst = build_string("%s/%s", rootfs, mounts[i]);
        char *umount_args[] = { (char *) "umount", (char *) "-lf", (char *) "-R",
                                dst, NULL };
        run_args_silent(umount_args);
        free(dst);
    }
    if (!custom_env) {
        restore_env();
    }
    free(cmd);
    return status;
}

// Helper that fills an Operation with defaults and registers it.
static void register_simple_op(OperationManager *manager, const char *name,
                               const char *alias, const char *description,
                               size_t min_args, callback call,
                               const char *help_text) {
    Operation op;
    memset(&op, 0, sizeof(op));
    op.name = (char *) name;
    op.alias = (char *) alias;
    op.description = (char *) description;
    op.min_args = min_args;
    op.help = help_new();
    if (help_text) {
        help_add_string(op.help, help_text);
    }
    op.call = call;
    operation_register(manager, op);
}

// Register all shell compatibility operations.
void shellops_init(OperationManager *manager) {
    register_simple_op(manager, "match", "regex",
                       _("Match string against regular expression"), 2,
                       (callback) match_fn, _("REGEX STRING : match string"));
    register_simple_op(manager, "cd", NULL, _("Change directory"), 0,
                       (callback) cd_fn, _("DIR... : change directory"));
    register_simple_op(manager, "export", NULL,
                       _("Export ymp variable to environment"), 1,
                       (callback) export_fn, _("NAME... : export variable"));
    register_simple_op(manager, "lt", "<",
                       _("Return true if first number is lower than second"), 2,
                       (callback) lt_fn, _("A B : compare numbers"));
    register_simple_op(manager, "gt", ">",
                       _("Return true if first number is greater than second"), 2,
                       (callback) gt_fn, _("A B : compare numbers"));
    register_simple_op(manager, "calc", "=", _("Calculator"), 4,
                       (callback) calc_fn, _("VAR A OP B : calculate value"));
    register_simple_op(manager, "not", "!", _("Logical not"), 1,
                       (callback) not_fn, _("OPERATION [ARGS...] : negate status"));
    register_simple_op(manager, "read", "input", _("Read value from terminal"), 1,
                       (callback) read_fn, _("VAR : read line into variable"));
    register_simple_op(manager, "exit", "bye", _("Exit ymp"), 0,
                       (callback) exit_fn, _("[CODE] : exit status"));
    register_simple_op(manager, "clear", NULL, _("Clear terminal screen"), 0,
                       (callback) clear_fn, NULL);
    register_simple_op(manager, "title", NULL, _("Set terminal title"), 1,
                       (callback) title_fn, _("TITLE... : terminal title"));
    register_simple_op(manager, "amogus", "sus", _("When message is sus."), 1,
                       (callback) amogus_fn, _("FILE : file or - for stdin"));
    register_simple_op(manager, "shitcat", "shit",
                       _("Write message with bad appearance."), 1,
                       (callback) shitcat_fn, _("FILE : file or - for stdin"));
    Operation chroot_op;
    memset(&chroot_op, 0, sizeof(chroot_op));
    chroot_op.name = "chroot";
    chroot_op.description = _("Execute a command in chroot.");
    chroot_op.min_args = 1;
    chroot_op.help = help_new();
    help_add_parameter(chroot_op.help, "--envs", _("share environment variables"));
    help_add_string(chroot_op.help, _("ROOT [COMMAND...] : run command in chroot"));
    chroot_op.call = (callback) chroot_fn;
    operation_register(manager, chroot_op);
}
