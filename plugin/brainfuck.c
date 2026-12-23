#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <utils/file.h>
#include <utils/string.h>

static void brainfuck(char *code, unsigned int size) {
    unsigned int ptr = 0;
    unsigned int i = 0;
    int tmp = 0;
    int values[size];
    for (i = 0; i < size; i++) {
        values[i] = 0;
    }
    for (i = 0; i < strlen(code); i++) {
        if (ptr >= size) {
            print(_("Failed to run brainfuck code: Out of memory\n"));
            return;
        }
        if (code[i] == '>') {
            ptr++;
        } else if (code[i] == '<') {
            // Keep the data pointer within the tape instead of moving before it.
            if (ptr > 0) {
                ptr--;
            }
        } else if (code[i] == '+') {
            values[ptr]++;
        } else if (code[i] == '-') {
            values[ptr]--;

        } else if (code[i] == '[') {
            if (values[ptr] == 0) {
                i++;
                // Skip the loop body, tracking nested '[' / ']' pairs and
                // stopping at the end of the program if no match exists.
                while (code[i] && (code[i] != ']' || tmp != 0)) {
                    if (code[i] == '[') {
                        tmp++;
                    } else if (code[i] == ']') {
                        tmp--;
                    }
                    i++;
                }
            }

        } else if (code[i] == ']') {
            if (values[ptr] != 0) {
                // Jump back to the matching '[' so the loop condition is
                // re-evaluated on the next iteration.
                while (i > 0) {
                    i--;
                    if (code[i] == ']') {
                        tmp++;
                    } else if (code[i] == '[') {
                        if (tmp == 0) {
                            break;
                        }
                        tmp--;
                    }
                }
                if (i > 0) {
                    i--;
                }
            }
        } else if (code[i] == '.') {
            putc(values[ptr], stdout);
        } else if (code[i] == ',') {
            values[ptr] = getc(stdin);
        }
    }
}

static void bf_compile(char *code) {
    FILE *output;
    output = popen("gcc -x c - $CFLAGS -o /tmp/bf.elf", "w");
    // Bail out cleanly if the compiler process could not be started.
    if (!output) {
        return;
    }
    fputs("#include <stdio.h>\n", output);
    fputs("#include <stdlib.h>\n", output);
    fputs("int ptr = 0;", output);
    fputs("unsigned char cell[1024*1024];", output);
    fputs("void main(){", output);
    int i = 0;
    for (i = 0; code[i]; i++) {
        switch (code[i]) {
        case '<':
            fputs("ptr--;", output);
            break;
        case '>':
            fputs("ptr++;", output);
            break;
        case '+':
            fputs("cell[ptr]++;", output);
            break;
        case '-':
            fputs("cell[ptr]--;", output);
            break;
        case '[':
            fputs("while(cell[ptr]){", output);
            break;
        case ']':
            fputs("}", output);
            break;
        case '.':
            fputs("putc(cell[ptr],stdout);", output);
            break;
        case ',':
            fputs("cell[ptr] = getchar();", output);
            break;
        }
    }
    fputs("}", output);
    pclose(output);
}

static Ymp *y;

static int brainfuck_op(void *args) {
    char *code = readfile(((char **) args)[0]);
    if (!code) {
        return 1;
    }
    if (iseq(variable_get_value(y->variables, "compile"), "true")) {
        bf_compile(code);
    } else {
        brainfuck(code, 1024 * 1024);
        putc('\n', stdout);
    }
    free(code);
    return 0;
}

visible void plugin_init(Ymp *ymp) {
    Operation op;
    op.name = "brainfuck";
    op.alias = "bf";
    op.description = _("Brainfuck interpreter");
    op.min_args = 1;
    op.help = help_new();
    help_add_parameter(op.help, "--compile", _("compile brainfuck code instead of interpreting"));
    help_add_string(op.help, _("FILE : brainfuck source file to run"));
    op.call = (callback) brainfuck_op;
    operation_register(ymp->manager, op);
    y = ymp;
}
