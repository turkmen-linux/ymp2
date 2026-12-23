/**
 * @file sandbox.h
 * @brief Namespace sandboxing for build isolation.
 */

#ifndef _sandbox_h
#define _sandbox_h

#include <sched.h>
#include <stdbool.h>
#include <sys/types.h>

#include <utils/array.h>

/**
 * @struct sandbox_handle_t
 * @brief Holds the sandbox configuration.
 */
typedef struct {
    int flags;          /**< Namespace unshare flags. */
    char *hostname;     /**< Hostname inside the sandbox. */
    char *rootfs;       /**< Temporary root filesystem path. */
    uid_t uid;          /**< Host uid mapped to root inside the sandbox. */
    gid_t gid;          /**< Host gid mapped to root inside the sandbox. */
    array *binds;       /**< Registered mounts as "src target" strings. */
    array *ro_binds;    /**< Registered read-only bind mounts. */
    bool network;       /**< Whether to share the host network. */
} sandbox_handle_t;

/**
 * @brief Creates a sandbox handle with default settings.
 */
sandbox_handle_t *sandbox_new();

/**
 * @brief Sets the hostname used inside the sandbox.
 */
void sandbox_configure_hostname(sandbox_handle_t *sandbox, const char *hostname);

/**
 * @brief Sets the temporary root filesystem path used by the sandbox.
 */
void sandbox_configure_rootfs(sandbox_handle_t *sandbox, const char *rootfs);

/**
 * @brief Sets the unshare flags.
 */
void sandbox_configure_flags(sandbox_handle_t *sandbox, int flags);

/**
 * @brief Sets the host uid/gid mapped to root inside the sandbox.
 */
void sandbox_configure_user(sandbox_handle_t *sandbox, uid_t uid, gid_t gid);

/**
 * @brief Applies the configuration and enters the sandbox.
 *
 * Creates the namespaces, sets the hostname and writes the id mappings.
 *
 * @code
 * sandbox_handle_t *sandbox = sandbox_new();
 * if (!sandbox) {
 *     return 1;
 * }
 * sandbox_configure_hostname(sandbox, "build");
 * sandbox_configure_bind_ro(sandbox, "/usr", "/usr");
 * sandbox_configure_network(sandbox, false);
 *
 * sandbox_apply(sandbox);
 * sandbox_unref(sandbox);
 * execvp(argv[1], &argv[1]); // run inside the sandbox
 * @endcode
 */
void sandbox_apply(sandbox_handle_t *sandbox);

/**
 * @brief Frees a sandbox handle.
 */
void sandbox_unref(sandbox_handle_t *sandbox);

/**
 * @brief Registers a mount into the sandbox.
 *
 * A "tmpfs" source is mounted as a fresh tmpfs, anything else is bind mounted.
 * The mount is applied later by sandbox_apply().
 */
void sandbox_configure_bind(sandbox_handle_t *sandbox, const char *src, const char *target);

/**
 * @brief Registers a read-only bind mount into the sandbox.
 *
 * The bind mount is remounted read-only after mounting and is applied later
 * by sandbox_apply().
 *
 * @param sandbox The sandbox handle.
 * @param src Host path to bind mount.
 * @param target Absolute mount point inside the sandbox root.
 */
void sandbox_configure_bind_ro(sandbox_handle_t *sandbox, const char *src, const char *target);

/**
 * @brief Enables network access in the sandbox.
 *
 * When enabled, the sandbox shares the host network instead of
 * isolating a private network namespace.
 */
void sandbox_configure_network(sandbox_handle_t *sandbox, bool enabled);

/**
 * @brief Enters the sandbox with the default configuration.
 */
void sandbox();

#endif