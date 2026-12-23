/**
 * @file dependency.h
 * @brief Package dependency resolution.
 *
 * Provides functions for resolving dependencies, reverse dependencies,
 * groups, and upgrade candidates from the configured repositories.
 */

#include <data/repository.h>
#include <data/package.h>

/**
 * @brief Resolves the dependencies for a given package name.
 *
 * This function takes the name of a package and returns an array of strings
 * representing the names of the dependencies required by that package.
 * The caller is responsible for freeing the returned array and its contents.
 *
 * @param name The name of the package for which to resolve dependencies.
 * @return A pointer to an array of strings containing the dependency names,
 *         or NULL if the package is not found or an error occurs.
 *
 * @code
 * char* package_name = "example-package";
 * Package** dependencies = resolve_dependency(package_name);
 * if (dependencies) {
 *     for (int i = 0; dependencies[i] != NULL; i++) {
 *         printf("Dependency: %s\n", dependencies[i]);
 *     }
 * } else {
 *     printf("No dependencies found for package: %s\n", package_name);
 * }
 * @endcode
 */
Package** resolve_dependency(char* name);

/**
 * @brief Checks whether a dependency expression is satisfied by an installed
 *        package. Alternatives separated by '|' are checked left to right.
 */
bool dependency_is_installed(const char *dependency);

/**
 * @brief Checks whether any '|' alternative of a dependency expression exists
 *        in the given repositories. Alternatives are checked left to right.
 */
bool dependency_in_repositories(Repository **repos, const char *dependency,
                                bool is_source);

/**
 * @brief Returns true if the dependency expression contains the given
 *        concrete package name as one of its alternatives.
 */
bool dependency_contains(const char *dependency, const char *name);

/**
 * @brief Selects a concrete package name for a dependency expression.
 *
 * Alternatives separated by '|' are evaluated left to right: first installed
 * alternatives, then alternatives available in @p repos (of type
 * @p is_source), and finally the first alternative as a fallback so callers
 * can report the original expression when nothing satisfies it.
 *
 * @return Newly allocated selected package name, or NULL on invalid input.
 */
char *dependency_select_available(const char *dependency, Repository **repos,
                                  bool is_source);

/**
 * @brief Gets packages belonging to a group.
 *
 * Groups are specified with an '@' prefix. Built-in groups
 * include "@universe" (all packages) and "@world" (installed packages).
 *
 * @param name The group name including the '@' prefix.
 * @return A NULL-terminated array of package name strings.
 *         The caller must free the array and its contents.
 *
 * @code
 * char **packages = get_group_packages("@world");
 * for (size_t i = 0; packages && packages[i]; i++) {
 *     printf("%s\n", packages[i]);
 *     free(packages[i]);
 * }
 * free(packages);
 * @endcode
 */
char** get_group_packages (const char* name);

/**
 * @brief Resolves reverse dependencies for a given package.
 *
 * Finds all installed packages that depend on the specified package.
 *
 * @param name The name of the package to find reverse dependencies for.
 * @return A NULL-terminated array of Package pointers.
 *         The returned array is valid until the next call to this function
 *         or to resolve_end().
 *
 * @code
 * Package **users = resolve_reverse_dependency("openssl");
 * for (size_t i = 0; users && users[i]; i++) {
 *     printf("%s depends on openssl\n", users[i]->name);
 * }
 * @endcode
 */
Package** resolve_reverse_dependency(char* name);

/**
 * @brief Determines which installed packages need an upgrade.
 *
 * Compares the installed packages against the provided repositories and
 * collects the names of packages that have a newer version available.
 *
 * @param repos A NULL-terminated array of repositories to check against.
 * @return A NULL-terminated array of package names that need upgrading.
 *         The caller must free the array and its contents.
 *
 * @code
 * Repository **repos = resolve_begin();
 * if (repos) {
 *     char **upgrades = resolve_upgrade(repos);
 *     for (size_t i = 0; upgrades && upgrades[i]; i++) {
 *         printf("upgrade available: %s\n", upgrades[i]);
 *         free(upgrades[i]);
 *     }
 *     free(upgrades);
 *     resolve_end(repos);
 * }
 * @endcode
 */
char** resolve_upgrade(Repository** repos);

/**
 * @brief Loads repositories for dependency resolution.
 *
 * This function initiates the process of loading repositories that are required
 * for resolving dependencies. It prepares the necessary resources and returns
 * a pointer to the loaded repositories. The caller is responsible for managing
 * the lifecycle of the returned repository pointer.
 *
 * @return A pointer to the loaded Repository object. 
 *         Returns NULL if the loading process could not be initiated.
 *
 * @code
 * Repository** repos = resolve_begin();
 * if (repos) {
 *     // Proceed with dependency resolution
 *     // ...
 *     resolve_end(repos); // Free the resources after use
 * } else {
 *     printf("Failed to load repositories.\n");
 * }
 * @endcode
 */
Repository** resolve_begin();

/**
 * @brief Frees the loaded repositories after dependency resolution.
 *
 * This function finalizes the dependency resolution process and frees any
 * resources associated with the loaded repositories. The caller must ensure
 * that the repository pointer passed to this function is valid and was obtained
 * from a previous call to `resolve_begin()`.
 *
 * @param repos A pointer to a pointer of the Repository object to be freed.
 *              This should be the same pointer returned by `resolve_begin()`.
 *
 * @code
 * // Assuming repos was obtained from resolve_begin()
 * resolve_end(repos);
 * @endcode
 */
void resolve_end(Repository** repos);

