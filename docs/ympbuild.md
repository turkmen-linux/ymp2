# Building with ympbuild

A package is built from a directory containing an `ympbuild` file:

```shell
ymp-cli build --output=./out /path/to/package
```

`ympbuild` is a Bash script that defines package variables and build
functions. The file is syntax-checked with `bash -n` before the binary build
phase. `ymp-cli build` creates a source package and then a binary package
from the same directory. Arguments starting with `git://` or ending in
`.git` are cloned with `git` before the build.

Build input can be a local package directory or a git repository URL
recognized as described above.

The native build flow is:

1. Check build dependencies (`makedepends`, `depends`, and enabled
   `<flag>_depends`) unless `--ignore-dependency` is set.
2. Prepare the source cache and, unless `--no-source` is set, write the
   source package to the output directory.
3. Unless `--no-binary` is set, create the build directory, run the build
   functions (`--no-build` and `--no-package` can skip groups of them),
   validate the output filesystem, strip binaries, and write the binary
   package.
4. If `--install` is set, install the built binary package.

A source-level ymp1-compatible builder is also available through `libymp`;
its additional ympbuild conventions are described in
[Legacy ymp1 builder compatibility](#legacy-ymp1-builder-compatibility).

## Minimal ympbuild

```bash
#!/usr/bin/env bash
name=example
version=1.0
release=1
url='https://example.org'
description='example package'
email='maintainer@example.org'
maintainer='linuxuser'
license=('GPLv3')

depends=()
makedepends=()
source=("https://example.org/example-1.0.tar.gz")
sha256sums=('e71e9336b233dd41c01a09006f787d1ab8a3caaf7ac302e7cd590f02fdceb309')

uses=()
uses_extra=()
arch=('x86_64')

prepare() {
    :
}

setup() {
    ./configure --prefix=/usr
}

build() {
    make
}

package() {
    make install DESTDIR="$DESTDIR"
}
```

The `template` operation can create a starter file:

```shell
ymp-cli template --name example --version 1.0 --output ./example
```

## Variables

- `name` — package name (required).
- `version` — package version (required).
- `release` — package release number used in package filenames and upgrade
  comparisons (required for package creation).
- `url` — upstream URL.
- `description` — package description.
- `email` — maintainer email.
- `maintainer` — maintainer name.
- `license` — license array included in template-generated ympbuild files.
- `arch` — supported architectures array; stored in source metadata. Binary
  metadata records the host architecture from `uname -m`.
- `depends` — runtime dependencies.
- `makedepends` — build dependencies; stored in source metadata.
- `provides`, `replaces`, `group` — arrays written into source metadata
  when set; `group` is also written into binary package metadata.
- `buildtypes` — array of build type names. When defined, each build
  function runs once per entry with `BUILDTYPE` set, followed by one final
  run with `BUILDTYPE=main`.
- `dontstrip` — when set to a non-empty value, skip stripping ELF files in
  the packaging output.
- `unsafe` — when set to a non-empty value (for example `unsafe=true`), the
  generated metadata marks the package as `unsafe: true`; installing it
  requires `--unsafe` and quarantine validation requires `--allow-unsafe`.

## Source Files and Hashes

`source` is an array of source entries. An entry can be a local file
relative to the package directory or a URL fetched with libcurl.

Hashes are selected from the first non-empty array in this priority order:

1. `sha512sums`
2. `sha256sums`
3. `sha1sums`
4. `md5sums`

Each entry in the selected hash array corresponds by index to the entry in
`source`. Use `SKIP` to skip verification for a source. Each source entry
needs a corresponding hash entry, and a mismatched hash fails the build.

Sources are downloaded or copied into the cache at
`<BUILD_DIR>/cache/<name>-<version>/`. Local files are resolved relative
to the package directory; URLs are fetched with libcurl. If a source file
already exists in the cache it is not downloaded again, but its hash is
still verified. A failed fetch or hash mismatch removes the cached/partial
file. During the binary build phase, files recognized as archives are
automatically extracted into the build directory and other files are copied
into it.

The source package is written before the binary build and contains the
`ympbuild` file, generated source metadata and cached source files.

## Build Functions

The following functions are executed in order when defined:

- `prepare` — prepare or patch sources.
- `setup` — configure the source tree.
- `build` — compile the source tree.
- `test` — run package tests.
- `package` — install files into the packaging directory.

Functions are optional; an undefined function is skipped. They run with
Bash `set -e` enabled and the current directory set to the build directory.
The `ACTION` variable contains the name of the currently running function.
If `buildtypes` is set, each defined action is called once for each listed
build type (with `BUILDTYPE` exported) and once more with `BUILDTYPE=main`.

`--no-build` skips `prepare`, `setup` and `build`; `--no-package` skips
`test` and `package`. `--no-source` skips writing the source package and
`--no-binary` stops after the source package.

After the actions complete, the packaging output is checked unless
`--unsafe` is set: files may not be placed directly in the root directory,
symlinks may not use absolute targets, broken symlinks are rejected, and
paths matching `${DESTDIR}${STORAGE}/restricted.list` are rejected. The
build fails if a check reports an error.

The build directory is recreated for each build under
`<BUILD_DIR>/<md5-of-ympbuild>/` (`/tmp/ymp-build/` by default; override
with `--builddir=DIR` or `--build:directory=DIR`). The packaging root is
`output/` inside that directory, and it is exported as `DESTDIR`.
`ymp-cli build --output=DIR` controls where the final `.ymp` packages are
written; when omitted, packages are written to the package argument
directory.

By default, build functions run inside a namespace sandbox with `/tmp` as a
fresh tmpfs, the build directory and standard system directories bind
mounted, and network access disabled. Pass `--no-sandbox` to run build
functions directly on the host.

## Build Environment

The generated header (from `data/ympbuild-header.sh`) sets and exports:

- `DESTDIR` — packaging output directory
- `CC`, `CXX`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS` — compiler settings
- `ARCH`, `DEBARCH` — architecture names
- `YMPVER`, `TARGET`, `DISTRO` — read-only build identity values
- `GOCACHE`, `GOMODCACHE`, `GOTMPDIR` — Go cache paths under the build directory
- `UUID`, `API_KEY` — generated build UUID and `build:token` value
- `NOCONFIGURE=1`, `NO_COLOR=1`, `VERBOSE=1`, `FORCE_UNSAFE_CONFIGURE=1`,
  `PYTHONDONTWRITEBYTECODE=1`, `V=1`, `LANG=C.UTF-8`
- `SHELL`, `EDITOR`, `PAGER`, `CONFIG_SHELL` — non-interactive defaults

The child process also receives `PATH` starting with the build directory
and `HOME` pointing at the build directory.

Compiler defaults can be changed with runtime variables:

```shell
ymp-cli build \
  --build:cc=clang \
  --build:cxx=clang++ \
  --build:cflags="-O2" \
  --build:ldflags="-Wl,--as-needed" \
  --output=./out ./package-dir
```

The header also defines helper functions:

- `meson()` — wraps `meson setup` with `-Ddefault_library=both`,
  `-Dwrap_mode=nodownload`, `-Db_lto=true` and `-Db_pie=true`.
- `target(NAME)` — returns success when `NAME` equals the build target
  (`BUILD_TARGET`).
- `buildtype(NAME)` — returns success when `NAME` equals the current
  `BUILDTYPE`.
- `use(FLAG)` — tests whether a use flag is enabled; unknown flags print an
  error and return failure.
- `use_opt(FLAG, ENABLED, DISABLED)` — prints one of two values based on a
  use flag; `use_arg` is an alias for `use_opt`.
- `eapply PATCH...` — applies patches with `patch -Np1`.

## Use Flags

Use flags are declared with `uses` and `uses_extra` arrays, and flag-specific
dependencies with `<flag>_depends` arrays:

```bash
uses=(foo bar)
uses_extra=(baz)
foo_depends=(libfoo)

setup() {
    ./configure --prefix=/usr $(use_opt foo --with-foo --without-foo)
}

package() {
    make install DESTDIR="$DESTDIR"
    if use bar; then
        install -Dm755 extra "$DESTDIR/usr/bin/extra"
    fi
}
```

Pass flags with the generic `--build:use` option:

```shell
ymp-cli build --build:use="foo bar" --output=./out ./package
```

If `build:use` is empty, all flags in `uses` are enabled. Include `extra` to
expand `uses_extra` as well. Selected flags are exposed to the build header
as `use_<flag>=31`, and `<flag>_depends` entries are added to the generated
binary package's `depends` list. In `/etc/ymp.yaml`, `ymp.use` maps to
`build:use`; the special value `all` is ignored because enabling all
regular `uses` flags is already the default.

## Generated Packages and Metadata

For a directory with `name=foo`, `version=1.0`, `release=1`, the build writes
to the output directory:

- `foo_1.0_1_source.ymp` — source package
- `foo_1.0_1_<ARCH>.ymp` — binary package

The source package records `name`, `version`, `description`, `release`,
`unsafe` (when set), `depends`, `makedepends`, `arch`, `provides`,
`replaces`, `source`, `group`, `use-flags` and per-flag dependency lists in
its metadata. The binary package records `name`, `version`, `description`,
`release`, `arch`, `unsafe` (when set) and resolved `depends`, along with
the file/link manifests and payload archive. See [ympfile.md](ympfile.md)
for the package archive layout.

The binary payload is `data.tar.gz` by default. `--compress=xz` writes
`data.tar.xz`, and `--compress=none` writes an uncompressed `data.tar`;
`gz` is accepted as an alias for `gzip`. An `archive-hash` SHA-1 field is
appended to the binary metadata for the payload archive, and the outer
`.ymp` container is an uncompressed ZIP archive.

ELF binaries in the packaging output are stripped with `objcopy` unless
`dontstrip` is non-empty. `.a` archives are skipped.

## Legacy ymp1 builder compatibility

The `libymp` source-compatibility layer implements the ymp1 builder API
(`builder_build_single()`, `builder_build_package()`,
`ympbuild_get_ympbuild_value()`, and related `ymp1_*` symbols) with ymp1
semantics. It can be used by existing ymp1 C code compiled against
`<ymp/ymp.h>`; see [libymp.md](libymp.md) for the header and symbol setup.

Legacy builds evaluate the ympbuild file under Bash together with the
ymp1-style header resource (`data/ymp1-ympbuild-header.sh`) and source the
package `ympbuild`. Notable differences from the native ymp2 builder:

- The build directory is the normalized join of `DESTDIR` and `BUILD_DIR`
  (`ymp1_get_build_dir()`), with per-package build directories named by the
  MD5 of the `ympbuild` and source caches under `<build dir>/.cache/`.
- The legacy header defines ymp1 variables such as `installdir`,
  `INSTALL_ROOT`, `PREFIX`, `USER`, `HOME` and `jobs` (substituted from
  `build:jobs`, defaulting to `nproc`; `build:api-key` falls back to
  `build:token`), along with the compiler/build variables and helpers
  `ymp_print_metadata`, `target`, `buildtype`, `use`, `use_opt`, `eapply`
  and `meson`.
- Source entries support `name::url` renaming, local files, HTTP(S) URLs,
  and git sources (`git@...` or `.git` suffixes cloned into a bare cache
  and materialized with a `.git` directory). `sha256sums` are checked
  first; if absent, the builder warns and falls back to `md5sums`. `SKIP`
  bypasses a hash check, and `noextract` disables automatic archive
  extraction. If no `source` entries are defined, a warning is printed and
  source fetching is skipped.
- Use flags are selected in this priority order: `package.use` (keyed by
  package name), the `use` variable, `ymp.use` in configuration, then the
  `USE` environment variable. Selected flags and the host architecture are
  declared as `use_<flag>=31`. Build functions run once per entry in
  `buildtypes`, or once with `BUILDTYPE=main` when `buildtypes` is unset;
  `--no-build` and `--no-package` skip their respective action groups.
- Binary processing removes ymp1 garbage directories (`/var/lib/ymp`,
  `/tmp`, `/run`, `/dev`, `/data`, `/home`) from the packaging output,
  strips ELF files with `objcopy` and `strip` unless `dontstrip` is set
  (skipping `.a` and `.o`), warns about ELF class mismatches under
  `lib64`/`lib32`, removes `usr/share/info/dir` and `.pyc` files, and warns
  about files in nonstandard directories such as `/usr/local` and `/share`.
- Filesystem checks reject files in the packaging root, absolute symlink
  targets and broken symlinks, warn about empty regular files, and can be
  bypassed with `--unsafe` (which also marks generated metadata unsafe).
- Source metadata uses the ymp1 `archive:` key for sources; binary metadata
  records `arch`, `archive-hash` and `archive-size`. Source packages are
  written as `<name>_<version>_<release>_source.ymp` and binary packages as
  `<name>_<version>_<release>_<arch>.ymp`. The output directory comes from
  the `output` variable, defaulting to the package source directory.
  `--install` installs missing build dependencies using the `install`
  operation.
- Inputs may be a package directory, a `.ymp` archive, a local source
  archive, an HTTP(S) URL, or a git URL. If no `ympbuild` exists but a
  `PKGBUILD` is present, a ymp1-compatible wrapper is generated
  (`data/ymp1-pkgbuild-header.sh`) that maps PKGBUILD fields
  (`pkgname`, `pkgver`, `pkgrel`, `pkgdesc`, and the `archlinux`/`unsafe`
  groups) and provides `pkgdir`, `srcdir`, `msg`, `msg2` and `arch-meson`.
