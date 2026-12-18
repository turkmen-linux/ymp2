#include <utils/color.h>

static bool color_enabled = true;

visible void color_set_enabled(bool enabled) {
    color_enabled = enabled;
}

visible void color_print(bool bold, int color, const char *fmt, ...) {
    va_list ap;

    if (!color_enabled) {
        va_start(ap, fmt);
        vprintf(fmt, ap);
        va_end(ap);
        return;
    }

    if (color == COLOR_DEFAULT) {
        if (bold) {
            printf("\x1b[;1m");
        }
    } else if (bold) {
        printf("\x1b[%d;1m", color + 30);
    } else {
        printf("\x1b[%dm", color + 30);
    }

    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);

    printf("\x1b[0m");
}
