#ifndef _logger_h
#define _logger_h
#include <stdbool.h>

/**
 * @file logger.h
 * @brief Logger module for printing messages with different severity levels.
 *
 * This module provides a simple logging mechanism with different levels of
 * severity: PRINT, DEBUG, WARNING, and INFO. It allows for easy logging
 * of messages with varying importance.
 */

/** @def PRINT
 *  @brief Log level for general print messages.
 */
#define PRINT 0

/** @def DEBUG
 *  @brief Log level for debug messages.
 */
#define DEBUG 1

/** @def WARNING
 *  @brief Log level for warning messages.
 */
#define WARNING 2

/** @def INFO
 *  @brief Log level for informational messages.
 */
#define INFO 3

/** @def ERROR
 *  @brief Log level for error messages.
 */
#define ERROR 4

/**
 * @brief Set the logging status for a specific log type.
 *
 * This function allows enabling or disabling logging for a specific
 * log type (e.g., DEBUG, WARNING, etc.).
 *
 * @param type The log type to set the status for. This should be one of
 *             the defined log levels (PRINT, DEBUG, WARNING, INFO).
 * @param status A boolean value indicating whether to enable (true) or
 *               disable (false) logging for the specified type.
 *
 * @code
 * logger_set_status(DEBUG, true);
 * logger_set_status(WARNING, false);
 * info("processed %d files\n", 3);
 * @endcode
 */
void logger_set_status(int type, bool status);

/**
 * @brief Print a formatted message to the log.
 *
 * This function prints a formatted message to the log based on the
 * specified log type. It supports variable arguments similar to printf.
 *
 * @param caller string. It can be __func__ or NULL.
 * @param file string. It can be __FILE__ or NULL.
 * @param line integer. It can be __LINE__ or 0.
 * @param type The log type for the message. This should be one of the
 *             defined log levels (PRINT, DEBUG, WARNING, INFO).
 * @param format The format string for the message, similar to printf.
 * @param ... Additional arguments for the format string.
 * @return An integer indicating the success or failure of the print operation.
 *
 * @code
 * print_fn(__func__, __FILE__, __LINE__, INFO, "count = %d\n", 42);
 * @endcode
 */
int print_fn(const char* caller, const char* file, int line, int type, const char* format, ...);

/**
 * @brief Macro for printing general messages.
 *
 * This macro simplifies the logging of general print messages.
 *
 * @param A The format string for the message.
 * @param ... Additional arguments for the format string.
 */
#define print(A, ...) print_fn(NULL, NULL, 0, PRINT, A, ##__VA_ARGS__)

#ifndef NDEBUG
/**
 * @brief Macro for printing debug messages.
 *
 * This macro simplifies the logging of debug messages.
 *
 * @param A The format string for the message.
 * @param ... Additional arguments for the format string.
 */
#define debug(A, ...)   print_fn(__func__, __FILE__, __LINE__, DEBUG, A, ##__VA_ARGS__)
#else
#define debug(A, ...)
#endif

/**
 * @brief Macro for printing informational messages.
 *
 * This macro simplifies the logging of informational messages.
 *
 * @param A The format string for the message.
 * @param ... Additional arguments for the format string.
 *
 * @code
 * info("Downloading %s\n", "example.tar.gz");
 * warning("Retrying %d time(s)\n", 2);
 * @endcode
 */
#define info(A, ...)    print_fn(NULL, NULL, 0, INFO, A, ##__VA_ARGS__)

/**
 * @brief Macro for printing warning messages.
 *
 * This macro simplifies the logging of warning messages.
 *
 * @param A The format string for the message.
 * @param ... Additional arguments for the format string.
 */
#define warning(A, ...) print_fn(NULL, NULL, 0, WARNING, A, ##__VA_ARGS__)

#endif
