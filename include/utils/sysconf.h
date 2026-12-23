/**
 * @file sysconf.h
 * @brief Executable system configuration hook helpers.
 *
 * sysconf hooks are executable files stored in `${DESTDIR}/etc/sysconf.d/`.
 * They are executed by the `sysconf` operation and by package lifecycle
 * operations (`install` and `remove`) with the phase reported through the
 * `OPERATION` environment variable.
 */

#ifndef YMP_UTILS_SYSCONF_H
#define YMP_UTILS_SYSCONF_H

/**
 * @brief Run all sysconf hooks with the current OPERATION value.
 *
 * Hook discovery and execution follow the sysconf operation rules:
 * hidden and non-regular entries in `${DESTDIR}/etc/sysconf.d/` are
 * skipped, per-hook state directories are created under
 * `${DESTDIR}${STORAGE}/sysconf/<hook-name>/`, and hooks run in a child
 * process with a clean environment. When `DESTDIR` is not `/`, hooks are
 * executed inside `chroot DESTDIR`.
 *
 * The function is a no-op when the process is not root or when either the
 * `no-sysconf` or `ignore-sysconf` variable is true. The current value of
 * `OPERATION` is forwarded to every hook.
 *
 * @param args Optional operation arguments; currently ignored. May be NULL.
 * @return 0 when all hooks succeed (or execution is skipped), otherwise a
 *         non-zero hook failure status.
 *
 * @code
 * int status = sysconf_run(NULL);
 * @endcode
 */
int sysconf_run(char **args);

/**
 * @brief Run sysconf hooks for a package lifecycle phase.
 *
 * Temporarily sets the `OPERATION` variable to @p phase, invokes
 * sysconf_run(), and restores the previous `OPERATION` value afterward.
 * Typical phases are `preinst` and `postinst` for `install`, and `prerm`
 * and `postrm` for `remove`.
 *
 * This helper honors the same skip rules as sysconf_run(), including
 * `--no-sysconf` and `--ignore-sysconf`.
 *
 * @param phase Lifecycle operation name passed through OPERATION. If NULL,
 *              no hooks are executed.
 * @param args Optional operation arguments forwarded to sysconf_run().
 * @return The status returned by sysconf_run(), or 0 when @p phase is NULL.
 *
 * @code
 * sysconf_run_phase("postinst", args);
 * @endcode
 */
int sysconf_run_phase(const char *phase, char **args);

#endif
