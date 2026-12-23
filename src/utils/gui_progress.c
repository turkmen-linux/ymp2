#include <ncurses.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/ymp.h>
#include <utils/file.h>
#include <utils/gui.h>

extern void gui_handle_resize();
extern gui_display_t current_display;
extern bool initialized;

static WINDOW *p_win = NULL;
static gui_progress_bar_t progress_bars[GUI_MAX_BARS];
static int progress_bar_count = 0;
static pthread_mutex_t p_mutex = PTHREAD_MUTEX_INITIALIZER;

static void gui_progress_draw(void);

// Render one progress bar row: title, message, bar, size counters and
// percentage. total == 0 means the total size is not known.
static void draw_progress_bar(WINDOW *w, int y, const char *title, const char *msg, size_t done, size_t total) {
    int w_w, w_h;
    getmaxyx(w, w_h, w_w);
    (void) w_h;

    if (title) {
        wattron(w, A_BOLD);
        mvwprintw(w, y, 2, "%s", title);
        wattroff(w, A_BOLD);
    }

    if (msg) {
        mvwprintw(w, y + 1, 2, "%s", msg);
    }

    // Reserve space for the counter/percentage text on the right.
    int bar_w = w_w - 28;
    int filled = 0;
    int pct = 0;
    if (total > 0) {
        pct = (done * 100) / total;
        filled = (pct * bar_w) / 100;
        if (filled > bar_w)
            filled = bar_w;
    }

    mvwprintw(w, y + 2, 2, "[");
    for (int i = 0; i < bar_w; i++) {
        if (i < filled) {
            waddch(w, '=' | A_BOLD | COLOR_PAIR(4));
        } else if (i == filled) {
            waddch(w, '>' | A_BOLD);
        } else {
            waddch(w, '-');
        }
    }
    waddstr(w, "]");

    char done_str[32], total_str[32];
    format_size(done_str, sizeof(done_str), done);
    format_size(total_str, sizeof(total_str), total);
    mvwprintw(w, y + 2, w_w - 26, "%s/%s", done_str, total_str);

    if (total > 0) {
        mvwprintw(w, y + 2, w_w - 9, "%3d%%", pct);
    } else {
        mvwprintw(w, y + 2, w_w - 9, "   ?");
    }
}

// Register a new progress bar and return its slot index. Lazily initializes
// the GUI on the first bar.
visible int gui_progress_add(const char *id, const char *title, const char *msg, size_t total) {
    if (!id)
        return -1;

    if (progress_bar_count == 0) {
        if (!gui_init()) {
            return -1;
        }
        current_display = GUI_DISPLAY_PROGRESS;
    }

    pthread_mutex_lock(&p_mutex);
    if (progress_bar_count >= GUI_MAX_BARS) {
        pthread_mutex_unlock(&p_mutex);
        return -1;
    }

    // A zero total is normalized to 100 so percentage math stays safe.
    if (total == 0)
        total = 100;

    for (int i = 0; i < GUI_MAX_BARS; i++) {
        if (!progress_bars[i].active) {
            progress_bars[i].id = id ? strdup(id) : NULL;
            progress_bars[i].title = title ? strdup(title) : NULL;
            progress_bars[i].msg = msg ? strdup(msg) : NULL;
            progress_bars[i].done = 0;
            progress_bars[i].total = total;
            progress_bars[i].active = true;
            progress_bar_count++;
            pthread_mutex_unlock(&p_mutex);
            return i;
        }
    }
    pthread_mutex_unlock(&p_mutex);
    return -1;
}

// Update a bar identified by its caller-provided string id and redraw.
visible void gui_progress_update(const char *id, size_t done, size_t total) {
    if (!id)
        return;

    pthread_mutex_lock(&p_mutex);
    for (int i = 0; i < GUI_MAX_BARS; i++) {
        if (progress_bars[i].active && progress_bars[i].id && strcmp(progress_bars[i].id, id) == 0) {
            progress_bars[i].done = done;
            progress_bars[i].total = total;
            pthread_mutex_unlock(&p_mutex);
            gui_progress_draw();
            return;
        }
    }
    pthread_mutex_unlock(&p_mutex);
}

// Free a bar slot by id and refresh (or tear down the GUI when idle).
visible void gui_progress_remove(const char *id) {
    if (!id)
        return;

    pthread_mutex_lock(&p_mutex);
    for (int i = 0; i < GUI_MAX_BARS; i++) {
        if (progress_bars[i].active && progress_bars[i].id && strcmp(progress_bars[i].id, id) == 0) {
            free((void *) progress_bars[i].id);
            free((void *) progress_bars[i].title);
            free((void *) progress_bars[i].msg);
            progress_bars[i].active = false;
            progress_bars[i].id = NULL;
            progress_bars[i].title = NULL;
            progress_bars[i].msg = NULL;
            progress_bar_count--;
            pthread_mutex_unlock(&p_mutex);
            clear();
            gui_progress_draw();
            return;
        }
    }
    if (progress_bar_count == 0) {
        current_display = GUI_DISPLAY_NONE;
        gui_end();
    }
    pthread_mutex_unlock(&p_mutex);
}

// Draw all active progress bars, resizing/recreating the window as needed.
// The mutex protects both the bar array and the shared ncurses window.
static void gui_progress_draw(void) {
    if (!initialized) {
        return;
    }
    pthread_mutex_lock(&p_mutex);

    gui_handle_resize();
    refresh();

    int active_count = 0;
    for (int i = 0; i < GUI_MAX_BARS; i++) {
        if (progress_bars[i].active)
            active_count++;
    }

    if (active_count == 0) {
        if (p_win) {
            delwin(p_win);
            p_win = NULL;
        }
        pthread_mutex_unlock(&p_mutex);
        return;
    }

    int bar_h = 4;
    int h = active_count * bar_h + 4;
    int w = 60;

    // Clamp to the terminal while keeping a small margin when possible.
    int screen_w, screen_h;
    getmaxyx(stdscr, screen_h, screen_w);
    if (w > screen_w)
        w = screen_w - 4;
    if (w > screen_w)
        w = screen_w;
    if (h > screen_h)
        h = screen_h - 4;
    if (h > screen_h)
        h = screen_h;

    // Skip drawing on terminals too small for a readable bar window.
    if (w < 30 || h < 8) {
        if (p_win) {
            delwin(p_win);
            p_win = NULL;
        }
        pthread_mutex_unlock(&p_mutex);
        return;
    }

    // Recreate a centered window whenever layout or dimensions changed.
    int x = (screen_w - w) / 2;
    int y = (screen_h - h) / 2;

    if (p_win)
        delwin(p_win);
    p_win = newwin(h, w, y, x);
    if (!p_win) {
        pthread_mutex_unlock(&p_mutex);
        return;
    }

    wbkgd(p_win, COLOR_PAIR(2));
    keypad(p_win, true);
    box(p_win, 0, 0);

    int cur_y = 1;
    for (int i = 0; i < GUI_MAX_BARS; i++) {
        if (progress_bars[i].active) {
            draw_progress_bar(p_win, cur_y, progress_bars[i].title, progress_bars[i].msg,
                              progress_bars[i].done, progress_bars[i].total);
            cur_y += bar_h;
        }
    }

    wrefresh(p_win);
    pthread_mutex_unlock(&p_mutex);
}
