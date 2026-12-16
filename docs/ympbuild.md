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
- `provides`, `replaces` — arrays written into source metadata when set.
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
`/tmp/ymp-build/cache/<name>-<version>/`. Local files are resolved relative
to the package directory. During the binary build phase, files recognized as
archives are automatically extracted into the build directory and other
files are copied into it.

## Build Functions

The following functions are executed in order when defined:

- `prepare` — prepare or patch sources.
- `setup` — configure the source tree.
- `build` — compile the source tree.
- `package` — install files into the packaging directory.

Functions are optional; an undefined function is skipped. They run with
Bash `set -e` enabled and the current directory set to the build directory.
The `ACTION` variable contains the name of the currently running function.

The build directory is recreated for each build under
`/tmp/ymp-build/<md5-of-ympbuild>/`. The packaging root is `output/` inside
that directory, and it is exported as `DESTDIR`.
`ymp-cli build --output=DIR` controls where the final `.ymp` packages are
written.

By default, build functions run inside a namespace sandbox with `/tmp` as a
fresh tmpfs, the build directory and standard system directories bind
mounted, and network access disabled. Pass `--no-sandbox` to run build
functions directly on the host.

## Build Environment

The generated header (from `data/ympbuild-header.sh`) sets and exports:

- `DESTDIR` — packaging output directory
- `CC`, `CFLAGS`, `CXXFLAGS`, `LDFLAGS` — compiler settings
- `ARCH`, `DEBARCH` — architecture names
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
  --build:cflags="-O2" \
  --build:ldflags="-Wl,--as-needed" \
  --output=./out ./package-dir
```

The header also defines helper functions:

- `meson()` — wraps `meson setup` with `-Ddefault_library=both`,
  `-Dwrap_mode=nodownload`, `-Db_lto=true` and `-Db_pie=true`.
- `use(FLAG)` — tests whether a use flag is enabled.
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
binary package's `depends` list.

## Generated Packages and Metadata

For a directory with `name=foo`, `version=1.0`, `release=1`, the build writes
to the output directory:

- `foo_1.0_1_source.ymp` — source package
- `foo_1.0_1_<ARCH>.ymp` — binary package

The source package records `name`, `version`, `description`, `release`,
`unsafe` (when set), `depends`, `makedepends`, `arch`, `provides`,
`replaces`, `source`, `use-flags` and per-flag dependency lists in its
metadata. The binary package records `name`, `version`, `description`,
`release`, `arch`, `unsafe` (when set) and resolved `depends`, along with
the file/link manifests and payload archive. See [ympfile.md](ympfile.md)
for the package archive layout.

ELF binaries in the packaging output are stripped with `objcopy` unless
`dontstrip` is non-empty. `.a` archives are skipped.
