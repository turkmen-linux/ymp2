#include <utils/color.h>

static bool color_enabled = true;

// Enable or disable ANSI color output globally.
visible void color_set_enabled(bool enabled) {
    color_enabled = enabled;
}

// printf-style output with optional bold and foreground color. When colors are
// disabled the format is passed through unchanged.
visible void color_print(bool bold, int color, const char *fmt, ...) {
    va_list ap;

    if (!color_enabled) {
        va_start(ap, fmt);
        vprintf(fmt, ap);
        va_end(ap);
        return;
    }

    // COLOR_DEFAULT emits only the bold SGR attribute (or nothing).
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

    // Reset attributes after the message.
    printf("\x1b[0m");
}
