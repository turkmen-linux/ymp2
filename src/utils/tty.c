#include "utils/tty.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <termios.h>
#include <unistd.h>

static struct termios orig_termios;
static bool has_orig_termios = false;
static bool raw_mode_enabled = false;

// Restore the terminal settings saved by setup_terminos() if raw mode is on.
visible void disable_raw_mode(void) {
    if (!has_orig_termios || !raw_mode_enabled) {
        return;
    }
    tcsetattr(STDIN_FILENO, TCSANOW, &orig_termios);
    raw_mode_enabled = false;
}

// Switch stdin to raw mode, remembering success in raw_mode_enabled.
visible void enable_raw_mode(void) {
    if (!has_orig_termios || raw_mode_enabled) {
        return;
    }
    struct termios raw;
    raw = orig_termios;
    cfmakeraw(&raw);
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0) {
        raw_mode_enabled = true;
    }
}
// Save the original terminal attributes and configure a semi-raw mode with
// canonical input/signals still enabled. Non-TTY stdin is a no-op success.
visible int setup_terminos() {
    if (!isatty(STDIN_FILENO)) {
        return 0;
    }
    struct termios term;
    if (tcgetattr(STDIN_FILENO, &term) < 0) {
        return -1;
    }
    orig_termios = term;
    has_orig_termios = true;
    cfmakeraw(&term);
    cfsetispeed(&term, B115200);
    cfsetospeed(&term, B115200);
    term.c_iflag |= ICRNL | IXON;
    term.c_oflag |= OPOST | ONLCR;
    term.c_lflag |= (ISIG | ICANON | ECHO | ECHOE | ECHOK | ECHOKE);
    if (tcsetattr(STDIN_FILENO, TCSANOW, &term) < 0) {
        return -1;
    }
    return 0;
}
