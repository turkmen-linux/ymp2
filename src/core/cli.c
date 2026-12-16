#include <config.h>
#include <stdio.h>
#include <stdlib.h>

#include <core/interpreter.h>
#include <core/logger.h>
#include <core/ymp.h>
#include <utils/color.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/string.h>

#define red "\033[31;1m"
#define nop "\033[0m"

visible int ymp_main(int argc, char **argv) {
    Ymp *ymp = ymp_init();  // Create ymp context
    if (argc > 1) {
        bool show_ver = false;
        for (int i = 0; argv[i]; i++) {
            if (iseq(argv[i], "--version")) {
                color_print(BOLD, COLOR_RED, "YMP");
                print("    : %serli ve %silli %sackage manager\n",
                      red "Y" nop, red "M" nop, red "P" nop);
                print(_("Version: ymp %s\n"), VERSION);
                print(_("YMP is a reliable and efficient package manager.\n"));
                show_ver = true;
            } else if (show_ver && iseq(argv[i], "--flag")) {
                char *flag = readfile(":/flag.txt");
                print("\n%s\n", flag ? flag : "");
                free(flag);
            }
        }
        if (show_ver) {
            fflush(NULL);
            ymp_unref(ymp);
            return 0;
        }
        if (isfile(argv[1])) {
            char *script = readfile(argv[1]);
            int script_status = script ? run_script(script) : 1;
            free(script);
            fflush(NULL);
            ymp_unref(ymp);
            return script_status;
        }
        ymp_add(ymp, argv[1], parse_args(argv + 2, false));
    } else {
        print(_("Please provide a command. Use 'ymp help' for usage information.\n"));
        fflush(NULL);
        ymp_unref(ymp);
        return 1;
    }
    if (getenv("DEBUG") != NULL) {
        logger_set_status(DEBUG, true);
    }
    int status = ymp_run(ymp);
    ymp_unref(ymp);
    fflush(NULL);
    return status;
}
