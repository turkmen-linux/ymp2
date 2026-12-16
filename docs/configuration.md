# Configuration and Runtime Variables

ymp2 stores configuration in memory for the lifetime of a process. Variables
are set with generic command-line options, or from ympsh scripts with the
`set` operation, and can be inspected with `get`.

## Generic Command-Line Options

Any option in the form `--name=value` is stored as the ymp variable `name`.
If the value is omitted (`--name`), the variable is set to the string
`true`. These options are removed from the argument list before the operation
runs.

```shell
ymp-cli install --upgrade --destdir=/mnt/target package-name
ymp-cli build --output=./out --build:use="foo bar" ./package-dir
```

`--destdir=...` is an alias for `--DESTDIR=...`.

`--help` (or `--help=true`) on any operation shows the help text for that
operation. `ymp-cli --version` prints version information; adding `--flag`
also prints the ASCII flag resource.

## Environment

- `DEBUG` — when set, ymp enables the `debug` variable and debug logging.
- `PATH` — used when resolving external programs and inside build
  environments.
- `HOME` — used for build environments and template email/maintainer
  defaults from `~/.gitconfig`.

## Default Variables

The following variables are initialized by `ymp_init()`:

| Variable | Default | Description |
|---|---|---|
| `VERSION` | compiled version | Read-only ymp version |
| `plugindir` | compiled `PLUGINDIR` | Read-only plugin directory |
| `DESTDIR` | `/` | Target root filesystem prefix for package data and storage |
| `no-emerge` | `false` | When `true`, resolve binary packages instead of source packages |
| `build:cc` | `gcc` | C compiler passed to the ympbuild header |
| `build:cflags` | `-O2 -s` | C flags passed to the ympbuild header |
| `build:cxxflags` | `-O2 -s` | C++ flags passed to the ympbuild header |
| `build:ldflags` | empty | Linker flags passed to the ympbuild header |

Additional variables are created when the corresponding option is used.
Commonly used variables include:

| Variable | Used by | Description |
|---|---|---|
| `OPERATION` | operation manager | Name of the currently running operation; cleared afterwards |
| `EXIT_CODE` | `exec` | Exit code of the last command run by `exec` |
| `verbose` | logger | Enables informational log output |
| `debug` | logger | Enables debug log output |
| `output` | `build`, `template`, `debian` | Output directory |
| `install` | `build` | Install the built package after a successful build |
| `upgrade` | `install` | Upgrade installed packages before installing arguments |
| `sync-single` | `install` | Install packages one at a time and validate quarantine per package |
| `no-sysconf` | `sysconf`, `bootstrap` | Skip sysconf hook execution |
| `no-sandbox` | build | Disable the sandbox used while running ympbuild functions |
| `ignore-gpg` | `repo`, `verify_file` | Skip repository signature verification |
| `unsafe`, `allow-unsafe` | `package_extract`, quarantine | Allow packages marked `unsafe: true` |
| `name` | `repo`, `key`, `template` | Repository, key or template package name |
| `mirror` | `bootstrap`, `debian` | Repository or Debian mirror URI |
| `target` | `extract`, `fetch`, `debian` | Target directory |
| `build:use` | build | Space-separated use flags (see below) |
| `build:token` | build header | Value substituted for `@APIKEY@` |
| `repicent` | `repo --index` | GPG recipient used to sign the repository index |

Use flags are read from `build:use` during a build. For example,
`--build:use="foo bar"` enables the listed flags. If `build:use` is empty,
all flags declared in `uses` are enabled; including `extra` expands the
package's `uses_extra` flags.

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
  quarantine/            staged package data before validation/sync
  sysconf/               per-hook state directories
  restricted.list        restricted path list created by bootstrap
```

Repository source files contain repository URIs, one per line. A URI may
contain `$uri`, which is replaced with `ymp-index.yaml`, package paths and
other repository-relative paths. Package files are downloaded from the URI
stored in the index.

## Build Directories

The build directory defaults to `/tmp/ymp-build/`:

```text
/tmp/ymp-build/
  cache/<name>-<version>/    source cache for a package build
  <md5-of-ympbuild>/         isolated working directory for a build
    output/                  packaging root (DESTDIR/installdir)
    metadata.yaml            generated package metadata
    files                    generated file manifest
    links                    generated symlink manifest
    data.tar.gz              generated binary payload
    package.zip              generated .ymp archive
```

`ymp-cli clean` removes the package cache, repository index cache, the
`${DESTDIR}/tmp/ymp-build/` directory and resets the quarantine directory.
