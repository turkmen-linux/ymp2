# Configuration and Runtime Variables

ymp2 stores variables in memory for the lifetime of a process. Values are
loaded in this order:

1. Compiled defaults initialized by `ymp_init()`.
2. Persistent configuration from `/etc/ymp.yaml`.
3. Generic command-line options or `set` calls in ympsh scripts, which
   override defaults and configuration-file values.

## Persistent Configuration (`/etc/ymp.yaml`)

If `/etc/ymp.yaml` exists, `ymp_init()` loads a small, ymp1-compatible
subset of it. When `DESTDIR` is already set to a non-`/` root before
configuration loading and `${DESTDIR}/etc/ymp.yaml` exists, that file is
used instead. The parser accepts two-level YAML with the top-level sections
`ymp` and `build`, optional quotes around values, full-line `#` comments and
trailing ` #` comments.

Example:

```yaml
ymp:
  use: "foo -bar"
  no-emerge: true
  compress: xz
  verbose: true
build:
  directory: /var/tmp/ymp-build
  jobs: 8
  cc: clang
  cflags: "-O2 -g"
  ldflags: "-Wl,--as-needed"
```

The following keys are recognized:

| Section | Key | Effect |
|---|---|---|
| `ymp` | `use` | Sets `build:use` unless the value is empty or `all` |
| `ymp` | `allow-oem`, `unblock`, `useragent`, `compress`, `no-emerge`, `debug`, `verbose` | Stored as runtime variables |
| `build` | `directory` | Sets `BUILD_DIR`, appending `/` when missing |
| `build` | `jobs` | Sets `build:jobs` |
| `build` | `cc`, `cxx`, `cflags`, `cxxflags`, `ldflags` | Sets the corresponding `build:*` compiler variables |
| `build` | `target` | Sets `build:target` |
| `build` | `debug` | Sets `build:debug` |

In the legacy `ymp1_*` configuration API, the file may also contain other
sections and a `package.use` section keyed by package name. The legacy
builder reads `package.use`, `ymp.use`, the `use` variable and the `USE`
environment variable (in that priority order) when selecting use flags.

## Generic Command-Line Options

Any option in the form `--name=value` is parsed before the operation runs and
stored as the ymp variable `name`. If the value is omitted (`--name`), the
variable is set to the string `true`. For known value-taking options, a
separate argument (`--name value`) is also accepted when the value does not
start with `-`. Options are removed from the operation argument list.

```shell
ymp-cli install --upgrade --destdir=/mnt/target package-name
ymp-cli build --output=./out --build:use="foo bar" ./package-dir
ymp-cli build --builddir /var/tmp/build ./package-dir
ymp-cli exec -- ls --color
```

Aliases:

- `--destdir=...` maps to `DESTDIR`.
- `--builddir=...` and `--build:directory=...` map to `BUILD_DIR`; a
  trailing `/` is added when missing.

A `--` token stops option parsing. All remaining arguments are passed to the
operation without option interpretation; in ympsh scripts, variable and
command expansion is also disabled for the rest of the line.

`--help` (or `--help=true`) on any operation shows the help text for that
operation; with no operation, `ymp-cli --help` shows the main help.
`ymp-cli --version` prints version information; adding `--flag` also prints
the ASCII flag resource.

## Logging and Output Options

Logger output is configured when `ymp_run()` starts:

- `--quiet` — suppress normal output, debug and info messages, and warnings.
  Errors are still printed. `help`, `print`, `get`, `info` and `list` also
  explicitly suppress output when `quiet` is set.
- `--no-color` — disable ANSI color output.
- `--debug` — enable debug log messages (debug builds emit timing and trace
  messages).
- `--verbose` — enable informational log messages.
- `--ignore-warning` — suppress warning messages while keeping errors.

## Environment

- `DEBUG` — when set, ymp enables the `debug` variable and debug logging.
- `USE` — fallback use-flag list for the legacy ymp1 builder.
- `PATH` — used when resolving external programs and inside build
  environments.
- `HOME` — used for build environments and template email/maintainer
  defaults from `~/.gitconfig`.

## Default Variables

The following variables are initialized by `ymp_init()`:

| Variable | Default | Description |
|---|---|---|
| `VERSION` | compiled version | Read-only ymp version |
| `plugindir` | compiled `PLUGINDIR` | Read-only plugin directory (when plugin support is enabled) |
| `BUILD_DIR` | `/tmp/ymp-build/` | Base build directory |
| `build:cc` | `gcc` | C compiler passed to the ympbuild header |
| `build:cxx` | `g++` | C++ compiler passed to the ympbuild header |
| `build:cflags` | `-O2 -s` | C flags passed to the ympbuild header |
| `build:cxxflags` | `-O2 -s` | C++ flags passed to the ympbuild header |
| `build:ldflags` | empty | Linker flags passed to the ympbuild header |
| `DESTDIR` | `/` | Target root filesystem prefix for package data and storage |
| `no-emerge` | `false` | When `true`, resolve binary packages instead of source packages |

Additional variables are created when the corresponding option is used.
Commonly used variables include:

| Variable | Used by | Description |
|---|---|---|
| `OPERATION` | operation manager | Name of the currently running operation; cleared afterwards |
| `EXIT_CODE` | `exec` | Exit code of the last command run by `exec` |
| `quiet`, `no-color`, `ignore-warning` | logger | Output suppression and color control |
| `verbose`, `debug` | logger | Enable informational and debug log output |
| `output` | `build`, `template`, `debian` | Output directory |
| `install` | `build` | Install the built package after a successful build |
| `upgrade` | `install` | Upgrade installed packages before installing arguments |
| `sync-single` | `install` | Install packages one at a time and validate quarantine per package |
| `ignore-dependency`, `ignore-satisfied`, `reinstall` | `install`, `build` | Dependency and install behavior controls |
| `download-only`, `ignore-quarantine` | `install` | Skip installation or quarantine validation |
| `no-sysconf` | `sysconf`, `bootstrap` | Skip sysconf hook execution |
| `no-sandbox` | build | Disable the sandbox used while running ympbuild functions |
| `no-source`, `no-binary`, `no-build`, `no-package` | `build` | Skip build stages |
| `ignore-gpg` | `repo`, `verify_file` | Skip repository signature verification |
| `unsafe`, `allow-unsafe` | build, package extraction, quarantine | Allow packages marked `unsafe: true` |
| `compress` | build, legacy builder | Payload compression: `gzip`/`gz`, `xz` or `none` |
| `name` | `repo`, `key`, `template` | Repository, key or template package name |
| `mirror` | `bootstrap`, `repo`, `debian` | Repository or Debian mirror URI |
| `target` | `extract`, `fetch`, `repo --mirror`, `debian` | Target directory |
| `type`, `algorithm` | `compress`, `template` | Archive type/compression algorithm or template build type |
| `build:use` | build | Space-separated use flags (see below) |
| `build:token` | build header | Value substituted for `@APIKEY@` |
| `build:jobs` | legacy build header | Jobs value substituted for `@jobs@` (defaults to `nproc`) |
| `build:target` | legacy build header | Target value substituted for `@BUILD_TARGET@` |
| `build:debug` | legacy config | Retained build debug setting |
| `buildtypes` | legacy build header | Array of build types to run each function for |
| `repicent` | `repo --index` | GPG recipient used to sign the repository index |
| `without-files`, `without-metadata` | `remove` | Keep files or database records during removal |
| `copy`, `move`, `remove`, `extract` | `file` | Select the file operation |
| `silent` | `exec` | Discard child output |

Use flags are read from `build:use` during a build. For example,
`--build:use="foo bar"` enables the listed flags. If `build:use` is empty,
all flags declared in `uses` are enabled; including `extra` expands the
package's `uses_extra` flags. Configuring `ymp.use: all` in `/etc/ymp.yaml`
is ignored because enabling all regular `uses` flags is already the default.
The legacy ymp1 builder also accepts `use` and `USE` as fallbacks and
supports `<flag>_depends` dependency propagation.

## Storage Layout

`STORAGE` defaults to `/var/lib/ymp/` at build time. All storage paths are
prefixed with `DESTDIR`:

```text
${DESTDIR}${STORAGE}/
  index/                 repository index cache (<name>.yaml, <name>.yaml.gpg)
  packages/              downloaded package cache
  metadata/              installed package metadata (<package>.yaml)
  files/                 installed file manifests (<package>)
  links/                 installed symlink manifests (<package>)
  gpg/                   imported repository keys (<name>.gpg)
  sources.list.d/        repository source files (one repository per file)
  sources.list           additional repository URI list
  quarantine/            staged package data before validation/sync
  sysconf/               per-hook state directories
  restricted.list        restricted path list created by bootstrap
```

Repository source files contain repository URIs, one per line. A URI may
contain `$uri`, which is replaced with `ymp-index.yaml`, package paths and
other repository-relative paths. Package files are downloaded from the URI
stored in the index and are verified against `md5sum`/`sha256sum` when those
fields are present.

## Build Directories

`BUILD_DIR` defaults to `/tmp/ymp-build/` and can be changed with
`--builddir`, `--build:directory`, or `build.directory` in
`/etc/ymp.yaml`:

```text
/tmp/ymp-build/
  .cache/                    cached git/HTTP build sources
  cache/<name>-<version>/    source cache for a package build
  <md5-of-ympbuild>/         isolated working directory for a build
    output/                  packaging root (DESTDIR/installdir)
    metadata.yaml            generated package metadata
    files                    generated file manifest
    links                    generated symlink manifest
    data.tar.gz              generated binary payload (or data.tar.xz/data.tar)
    package.zip              generated .ymp archive
    source.zip               generated source .ymp archive (legacy builder)
```

`ymp-cli clean` removes the package cache, repository index cache, the
`${DESTDIR}/tmp/ymp-build/` directory and resets the quarantine directory.
