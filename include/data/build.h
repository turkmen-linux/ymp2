#include <stdbool.h>
#ifndef _build_h
#define _build_h
/**
 * @file build.h
 * @brief YMP build context management.
 *
 * This header file defines the structure and functions necessary for managing
 * the context of a YMP (Your Module Package) build. It includes the definition
 * of the `ympbuild` structure, which holds information about the build process,
 * including the context, file path, and header data. This file serves as an
 * interface for initializing, configuring, and executing YMP builds.
 */
/**
 * @struct ympbuild
 * @brief Structure representing a YMP build context.
 *
 * This structure holds the context, path, and header information for a YMP build.
 */
typedef struct {
    char* ctx;    /**< Pointer to the context string. */
    char* path;   /**< Pointer to the path string. */
    char* header; /**< Pointer to the header string. */
} ympbuild;

/**
 * @brief Retrieves a value associated with a given name from the YMP build context.
 *
 * This function searches for a specific name in the YMP build context and returns
 * the corresponding value as a string. If the name is not found, NULL is returned.
 *
 * @param ymp Pointer to a `ympbuild` structure containing the build context.
 * @param name The name of the value to retrieve.
 * 
 * @return A pointer to the value string associated with the given name, or NULL if not found.
 *
 * @note The returned string is newly allocated and must be freed by the caller.
 *
 * @code
 * ympbuild ymp = { .ctx = readfile("ympbuild") };
 * if (ymp.ctx) {
 *     char *name = ympbuild_get_value(&ymp, "name");
 *     printf("package: %s\n", name ? name : "(unset)");
 *     free(name);
 *     free(ymp.ctx);
 * }
 * @endcode
 */
char* ympbuild_get_value(ympbuild* ymp, const char* name);

/**
 * @brief Retrieves an array of values associated with a given name from the YMP build context.
 *
 * This function searches for a specific name in the YMP build context and returns
 * an array of strings corresponding to the values associated with that name. The
 * last element of the array is a NULL pointer to indicate the end of the array.
 * If the name is not found, NULL is returned.
 *
 * @param ymp Pointer to a `ympbuild` structure containing the build context.
 * @param name The name of the values to retrieve.
 * 
 * @return A pointer to an array of strings (char**) containing the values associated with the given name,
 *         or NULL if not found or if memory allocation fails.
 *
 * @note The caller is responsible for freeing the memory allocated for the array and its contents.
 *
 * @code
 * ympbuild ymp = { .ctx = readfile("ympbuild") };
 * char **deps = ympbuild_get_array(&ymp, "depends");
 * for (size_t i = 0; deps && deps[i]; i++) {
 *     printf("dependency: %s\n", deps[i]);
 *     free(deps[i]);
 * }
 * free(deps);
 * free(ymp.ctx);
 * @endcode
 */
char** ympbuild_get_array(ympbuild* ymp, const char* name);

/**
 * @brief Generates a binary package filename from a build path.
 *
 * Constructs a filename in the format "name_version_release_arch.ymp"
 * by reading the ympbuild file at the given path.
 *
 * @param path The directory path containing the ympbuild file.
 * @return A dynamically allocated filename string, or NULL on failure.
 *         The caller must free the returned string.
 *
 * @code
 * char *filename = ympbuild_package_filename("./my-package");
 * if (filename) {
 *     printf("output: %s\n", filename);
 *     free(filename);
 * }
 * @endcode
 */
char* ympbuild_package_filename(const char* path);

/**
 * @brief Generates a source package filename from a build path.
 *
 * Constructs a filename in the format "name_version_release_source.ymp"
 * by reading the ympbuild file at the given path.
 *
 * @param path The directory path containing the ympbuild file.
 * @return A dynamically allocated filename string, or NULL on failure.
 *         The caller must free the returned string.
 */
char* ympbuild_source_filename(const char* path);

/**
 * @brief Builds a YMP context from a specified file path.
 *
 * This function initializes the YMP build context by reading data from the specified
 * file path. It returns true if the build was successful, or false if there was an error.
 *
 * @param path The file path from which to build the YMP context.
 * 
 * @return true if the build was successful, false otherwise.
 *
 * @note The function may modify global or static state. Ensure that the path is valid and accessible.
 *
 * @code
 * if (!build_from_path("./my-package")) {
 *     fprintf(stderr, "build failed\n");
 * }
 * @endcode
 */
bool build_from_path(const char* path);

/**
 * @brief Builds a source representation from the given file path.
 *
 * This function takes a file path as input and constructs a source representation
 * based on the contents of the file located at that path. The source representation
 * is returned as a dynamically allocated string.
 *
 * @param path The path to the source file.
 * @return A pointer to a dynamically allocated string containing the source representation,
 *         or NULL if an error occurs (e.g., if the file does not exist or cannot be read).
 */
char *build_source_from_path(const char* path);

/**
 * @brief Builds a binary representation from the given file path.
 *
 * This function takes a file path as input and constructs a binary representation
 * based on the contents of the file located at that path. The binary representation
 * is returned as a dynamically allocated string.
 *
 * @param path The path to the binary file.
 * @return A pointer to a dynamically allocated string containing the binary representation,
 *         or NULL if an error occurs (e.g., if the file does not exist or cannot be read).
 */
char *build_binary_from_path(const char* path);

/**
 * @brief Creates a package from the given file path.
 *
 * This function takes a file path as input and creates a package based on the contents
 * of the file located at that path. The package is returned as a dynamically allocated string.
 *
 * @param path The path to the file to be packaged.
 * @return A pointer to a dynamically allocated string containing the package,
 *         or NULL if an error occurs (e.g., if the file does not exist or cannot be processed).
 *
 * @code
 * char *package_path = create_package("/tmp/build/root");
 * if (package_path) {
 *     printf("created archive at %s\n", package_path);
 *     free(package_path);
 * }
 * @endcode
 */
char *create_package(const char* path);


/**
 * @brief Executes a specified function within the YMP build context.
 *
 * This function runs a function identified by the given name within the
 * context of the provided YMP build structure. It may perform operations
 * such as building, compiling, or processing based on the function's
 * implementation.
 *
 * @param ymp Pointer to the YMP build context structure.
 * @param name The name of the function to execute.
 * @return int Returns 0 on success, or a negative error code on failure.
 */
int ympbuild_run_function(ympbuild* ymp, const char* name);

/**
 * @brief Check syntax error from given ympbuild file path
 *
 * This function checks ympbuild file syntax errors.
 *
 * @param ympfile The path of ympbuild file.
 * @return  int Returns 0 on success, or an error code on failure.
 *
 * @code
 * if (ympbuild_check("/path/to/package/ympbuild") != 0) {
 *     fprintf(stderr, "ympbuild has syntax errors\n");
 * }
 * @endcode
 */
int ympbuild_check(char* ympfile);

#endif
