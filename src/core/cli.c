#include <config.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/interpreter.h>
#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <utils/color.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/string.h>

#define red "\033[31;1m"
#define nop "\033[0m"

// CLI entry point: handle --version, load config, parse arguments into an
// operation, then run and clean up the Ymp context.
visible int ymp_main(int argc, char **argv) {
    Ymp *ymp = ymp_init();  // Create ymp context
    if (argc > 1 && iseq(argv[1], "--version")) {
        // Version banner also supports an optional --flag easter egg.
        color_print(BOLD, COLOR_RED, "YMP");
        print("    : %serli ve %silli %sackage manager\n",
              red "Y" nop, red "M" nop, red "P" nop);
        print(_("Version: ymp %s\n"), VERSION);
        print(_("YMP is a reliable and efficient package manager.\n"));
        for (int i = 2; i < argc; i++) {
            if (iseq(argv[i], "--flag")) {
                char *flag = readfile(":/flag.txt");
                print("\n%s\n", flag ? flag : "");
                free(flag);
            }
        }
        fflush(NULL);
        ymp_unref(ymp);
        return 0;
    }
    // Invocation name determines whether an interactive shell is expected when
    // no operation is supplied.
    const char *prog = strrchr(argv[0], '/');
    prog = prog ? prog + 1 : argv[0];
    bool as_ympsh = iseq(prog, "ympsh");
    // Pre-scan --config so configuration is loaded before parse_args applies
    // the remaining CLI options; this keeps explicit CLI values dominant.
    for (int i = 1; i < argc; i++) {
        if (iseq(argv[i], "--")) {
            break;
        }
        if (iseq(argv[i], "--config") && i + 1 < argc) {
            variable_set_value(ymp->variables, "config", argv[i + 1]);
        } else if (strncmp(argv[i], "--config=", 9) == 0) {
            variable_set_value(ymp->variables, "config", argv[i] + 9);
        }
    }
    if (variable_get_value(ymp->variables, "config")[0] != '\0') {
        ymp_reload_config();
    }
    // Parse remaining tokens after configuration has been applied. A first
    // argument that names a file is executed as a script via the shell op.
    char **args = argc > 1 ? parse_args(argv + 1, false) : NULL;
    if (!args || !args[0]) {
        if (as_ympsh) {
            ymp_add(ymp, "shell", NULL);
        } else if (iseq(variable_get_value(ymp->variables, "help"), "true")) {
            ymp_add(ymp, "help", NULL);
        } else {
            print(_("Please provide a command. Use 'ymp help' for usage information.\n"));
            fflush(NULL);
            ymp_unref(ymp);
            return 1;
        }
    } else if (isfile(args[0])) {
        ymp_add(ymp, "shell", (void *) args);
    } else {
        ymp_add(ymp, args[0], args[1] ? (void *) (args + 1) : NULL);
    }
    if (getenv("DEBUG") != NULL) {
        logger_set_status(DEBUG, true);
    }
    int status = ymp_run(ymp);
    ymp_unref(ymp);
    fflush(NULL);
    return status;
}
