/**
 * @file color.h
 * @brief Terminal color utilities for styled console output.
 */

#ifndef COLOR_H
#define COLOR_H

#include <stdio.h>
#include <stdarg.h>
#include <stdbool.h>

#include <ncurses.h>

/** @brief Value for bold text styling in color_print(). */
#define BOLD true
/** @brief Value for normal (non-bold) text styling in color_print(). */
#define NORMAL false

/** @brief Value selecting the terminal default foreground color. */
#define COLOR_DEFAULT -1

/**
 * @brief Print formatted text with ANSI color and optional bold styling.
 *
 * @param bold  If true, prints text in bold
 * @param color ANSI color code from ncurses
 * @param fmt   Printf-style format string
 * @param ...   Format arguments
 *
 * @code
 * color_set_enabled(true);
 * color_print(BOLD, COLOR_RED, "Error: %s\n", "file not found");
 * color_print(NORMAL, COLOR_GREEN, "Done\n");
 * @endcode
 */
void color_print(bool bold, int color, const char *fmt, ...);

/**
 * @brief Enable or disable ANSI color escapes globally.
 *
 * @param enabled If false, color_print emits plain text without escapes.
 */
void color_set_enabled(bool enabled);

#endif
