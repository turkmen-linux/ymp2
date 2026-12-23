# sysconf Hooks

The `sysconf` operation (alias `sc`) runs executable hook files from:

```text
${DESTDIR}/etc/sysconf.d/
```

```shell
ymp-cli sysconf
sudo ymp-cli sysconf
```

It is a no-op when the process is not running as root or when the
`no-sysconf` or `ignore-sysconf` variable is set (for example with
`--no-sysconf` or `--ignore-sysconf`).

## Hook Discovery and State

For each non-hidden regular file in `${DESTDIR}/etc/sysconf.d/`, the
operation:

1. Creates a per-hook state directory at
   `${DESTDIR}${STORAGE}/sysconf/<hook-name>/`.
2. Collects the hook name for execution.

Hook filenames are used as-is; hidden entries (starting with `.`) and
non-file entries are skipped.

## Execution Environment

Hooks run in a child process with:

- A cleared environment, keeping only a standard `PATH`
  (`/sbin:/bin:/usr/sbin:/usr/bin`) and the `OPERATION` variable.
- `OPERATION=sysconf` during a normal `sysconf` invocation.

When `DESTDIR` is `/`, each hook is executed directly by path. When
`DESTDIR` is another directory, ymp runs the hook inside a chroot:

```text
chroot <DESTDIR> /etc/sysconf.d/<hook-name>
```

The `chroot` executable is resolved from `PATH` with fallbacks to
`/usr/sbin/chroot`, `/sbin/chroot` and `/usr/bin/chroot`.

A non-zero hook status is logged as a warning and processing continues with
the remaining hooks.

## Package Lifecycle Hooks

`install` and `remove` invoke the sysconf hooks for package lifecycle
phases, forwarding the phase through the `OPERATION` environment variable:

- `preinst` — before `install` starts.
- `postinst` — after a successful `install` (not for `--download-only`).
- `prerm` — before `remove` starts.
- `postrm` — after `remove` completes.

The `preinst` and `postrm` phases run hooks that are already present in
`${DESTDIR}/etc/sysconf.d/`; a package's own sysconf file is not available
during those phases because it is installed/removed as part of the package.
Passing `--ignore-sysconf` (or `--no-sysconf`) to `install` or `remove`
skips these lifecycle hooks. When package metadata is removed, its state
directory `${DESTDIR}${STORAGE}/sysconf/<package>` is deleted as well.

## Bootstrap Integration

`ymp-cli bootstrap` temporarily sets `no-sysconf` while it installs the base
packages (`busybox`, `base-files`, `glibc`), verifies their installed
metadata, runs `/sbin/ldconfig` inside the target root when present, and
installs any additional requested packages. It then restores the original
`no-sysconf` setting and, unless `--no-sysconf` was given, runs the
`sysconf` operation once in the target root (which executes the hooks via
`chroot` as described above). If a bootstrap step fails before that point,
the original setting is restored and `sysconf` is not run.
