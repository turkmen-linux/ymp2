/**
 * @file tty.h
 * @brief Raw terminal mode management.
 */

/**
 * @brief Disables raw terminal mode and restores original settings.
 */
void disable_raw_mode(void);

/**
 * @brief Enables raw terminal mode for direct character input.
 *
 * @code
 * if (setup_terminos() == 0) {
 *     enable_raw_mode();
 *     int ch = getchar();
 *     disable_raw_mode();
 * }
 * @endcode
 */
void enable_raw_mode(void);

/**
 * @brief Sets up terminal mode.
 *
 * @return 0 on success, or -1 if an error occurs.
 *
 * @code
 * if (setup_terminos() != 0) {
 *     fprintf(stderr, "failed to configure terminal\n");
 * }
 * @endcode
 */
int setup_terminos();
