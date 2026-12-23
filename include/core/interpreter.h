/**
 * @file interpreter.h
 * @brief Command-line argument parsing and script execution.
 */

#ifndef INTERPRETER_H
#define INTERPRETER_H

#include <stdbool.h>

/**
 * @brief Parses command-line arguments.
 *
 * This function takes an array of command-line arguments and processes them.
 * It may modify the input array or return a new array of parsed arguments.
 *
 * @param args A pointer to an array of strings (char**) representing the command-line arguments.
 *             The first element is typically the name of the program.
 * @param free_strings If true, free the strings in the args array after processing.
 * @return A pointer to an array of strings (char**) containing the parsed arguments.
 *         The caller is responsible for freeing the returned array.
 *         Returns NULL if parsing fails or if args is NULL.
 *
 * @code
 * char *argv[] = { "ymp-cli", "--verbose", "install", "curl", NULL };
 * char **parsed = parse_args(argv, false);
 * if (parsed) {
 *     // parsed[0] is the operation name, remaining entries are its arguments
 * }
 * @endcode
 */
char** parse_args(char** args, bool free_strings);

/**
 * @brief Executes ympsh script contents.
 *
 * Interprets the provided script text and executes its commands.
 *
 * @param script NUL-terminated string containing the ympsh script source.
 * @return An integer indicating the success or failure of the script execution.
 *         Returns 0 on success, or a non-zero error code on failure.
 *
 * @code
 * int status = run_script(
 *     "set name World\n"
 *     "print Hello $name\n");
 * if (status != 0) {
 *     fprintf(stderr, "script failed\n");
 * }
 * @endcode
 */
int run_script(const char* script);

/**
 * @brief Runs an interactive ympsh shell on standard input.
 *
 * Reads commands line by line, prompting when standard input is a terminal.
 * Multi-line if/while blocks are collected until their matching terminator.
 *
 * @return The status of the last executed command (0 on EOF).
 */
int run_interactive_shell(void);

#endif
