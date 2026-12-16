# Operations Reference

The command-line executable is `ymp-cli`. The general form is:

```shell
ymp-cli [GLOBAL OPTIONS] OPERATION [OPERATION OPTIONS] [ARGS...]
```

If the first argument is an existing file, it is executed as an ympsh
script instead of being treated as an operation name:

```shell
ymp-cli script.ympsh
ymp-cli shell script.ympsh
```

Global options are any `--name=value` or `--name` options described in
[configuration.md](configuration.md). `--help` shows the operation help and
aliases are colon-separated names accepted in place of the operation name.

## Built-in Package Manager Operations

| Operation | Aliases | Minimum args | Summary |
|---|---|---|---|
| `bootstrap` | `bst` | 0 | Create a new root filesystem |
| `build` | `bi:make` | 1 | Build package(s) from ympbuild directory or git URL |
| `clean` | `cc` | 0 | Remove caches and reset quarantine |
| `info` | `i` | 1 | Show package information |
| `install` | `it:add:merge` | 0 | Install packages or local `.ymp` files |
| `key` | `k` | 0 | Manage repository GPG keys |
| `list` | `ls` | 0 | List available or installed packages |
| `remove` | `rm:del:unmerge` | 1 | Remove packages and their reverse dependencies |
| `repo` | — | 0 | Add, remove, update or index repositories |
| `search` | `sr:find` | 1 | Search packages or installed files |
| `template` | `t` | 0 | Create a new ympbuild file from a template |

### `bootstrap`

```shell
sudo ymp-cli bootstrap --mirror="https://repo.example/\$uri" --destdir=/mnt/root
```

Requires root. The mirror must be provided, and `DESTDIR` must be set to a
non-root directory that does not already contain `etc/os-release`.

Bootstrap creates `dev`, `sys`, `proc`, `run`, `tmp` and the storage
subdirectories under `DESTDIR`, copies `/etc/resolv.conf`, writes the
repository URI to `sources.list.d/main`, creates `restricted.list`, imports
the repository key from `ymp-index.yaml.asc` into the `main` keyring, runs
`repo --update`, installs the base packages `busybox`, `base-files` and
`glibc`, runs their `sysconf.d` hooks in the new root, installs any
additional package arguments and finally runs the `sysconf` operation.

Options:

- `--mirror=URI` — repository mirror URI (required).
- `--destdir=DIR` — target root filesystem (required, not `/`).
- `--no-emerge` — use binary packages.
- `--no-sysconf` — skip sysconf hook execution.

### `build`

```shell
ymp-cli build --output=./out ./my-package
ymp-cli build --install --output=./out git://example.org/my-package.git
```

Builds one or more package directories containing an `ympbuild` file. An
argument starting with `git://` or ending with `.git` is cloned into the
build cache first. The source package and binary package are written to the
output directory, which defaults to the argument path when `--output` is
omitted (always pass `--output` when building from a git URL).

Options:

- `--install` — install the built binary package after building.
- `--output=DIR` — directory for generated `.ymp` packages.
- `--build:use="FLAG..."` — space-separated use flags.
- `--no-sandbox` — do not run build functions inside the build sandbox.
- `--unsafe` — allow packages marked unsafe during install.

See [ympbuild.md](ympbuild.md) for the ympbuild format.

### `clean`

Removes the package cache, repository index cache, build directory and
resets the quarantine directories. It takes no arguments.

### `info`

Shows metadata for the given package names from repositories and, if not
found there, from installed packages:

```text
package:
  name: example
  version: 1.0
  release: 1
  description: ...
  installed: false
  dependencies:
    - ...
  groups:
    - ...
```

### `install`

```shell
ymp-cli install package-name another-package
ymp-cli install ./example_1.0_1_x86_64.ymp
ymp-cli install --upgrade package-name
```

Arguments may be package names resolved from repository indexes or paths to
local `.ymp` package files. By default source packages are resolved and
built; use `--no-emerge` to select binary packages.

Options:

- `--upgrade` — resolve and install upgrades for installed packages first.
- `--no-emerge` — use binary packages instead of source packages.
- `--sync-single` — run packages one at a time and validate quarantine after
  each package.

After installation, quarantine is validated and synchronized, and
`ldconfig` is run when `DESTDIR` is `/` and the process is root. Local
package dependencies are also resolved recursively.

### `key`

Manages imported repository signing keys stored under
`${DESTDIR}${STORAGE}/gpg/`:

```shell
ymp-cli key --add --name main repository-key.asc
ymp-cli key --remove main
ymp-cli key --list
```

Options:

- `--add` — import an ASCII-armored `.asc` key (requires `--name` and a
  key file argument).
- `--remove` — remove keys by name (one or more arguments).
- `--list` — print key names.
- `--name=NAME` — key name used by `--add`.

### `list`

```shell
ymp-cli list --available
ymp-cli list --installed
```

- `--available` — list packages from configured repository indexes.
- `--installed` — list installed packages from metadata.

### `remove`

Removes the named packages and any installed packages that depend on them
(reverse dependency resolution). Files, symlinks and metadata listed for
each package are deleted.

### `repo`

Manages repository source files and indexes:

```shell
ymp-cli repo --add "https://example.org/repo/\$uri" --name main
ymp-cli repo --update
ymp-cli repo --remove --name main
ymp-cli repo --index ./packages --name main --repicent user@example.org
```

Options and actions:

- `--add URI --name NAME` — write a repository source file. `--name` is
  required.
- `--remove --name NAME` — remove the repository source file.
- `--update` — for every file in `sources.list.d`, fetch `ymp-index.yaml`
  and `ymp-index.yaml.gpg` from each URI, verify the signature using
  `gpg/<source-file-name>.gpg` unless `--ignore-gpg`, and cache the index
  in `index/<source-file-name>.yaml`.
- `--index PATH --name NAME --repicent RECIPIENT` — scan `.ymp` files under
  `PATH`, write `ymp-index.yaml` with metadata, `md5`, `sha256`, `size` and
  `uri`, then sign the index with GPG. `--repicent` is required and the
  external `gpg` command must be available.
- `--move` — with `--index`, reorganize package files into
  `<first-char>/<name>/` before indexing.
- `--ignore-gpg` — skip index signature verification during updates.

Repository source files are stored in `${DESTDIR}${STORAGE}/sources.list.d/`.
Each line may contain a URI; `$uri` is substituted with the repository
resource name.

### `search`

```shell
ymp-cli search pattern
ymp-cli search --package pattern
ymp-cli search --source pattern
ymp-cli search --file /usr/bin/example
```

Searches repository package names and descriptions for each argument
(substring match). `--package` limits results to binary packages and
`--source` limits results to source packages. With `--file`, installed file
manifests are searched instead.

### `template`

Creates an `ympbuild` file in the current directory or `--output` directory:

```shell
ymp-cli template --name example --version 1.0 --output ./example
```

Options:

- `--name=NAME` — package name (required).
- `--version=VERSION` — package version (default `1.0`).
- `--homepage=URL` — upstream URL (default `https://example.org`).
- `--description=TEXT` — package description.
- `--depends="DEP..."` — runtime dependencies.
- `--makedepends="DEP..."` — build dependencies.
- `--email=EMAIL` — maintainer email (falls back to `~/.gitconfig`).
- `--maintainer=NAME` — maintainer name (falls back to `~/.gitconfig`).
- `--license=LICENSE` — license name (default `GPLv3`).
- `--source=...` — source entry.
- `--build-type=TYPE` — template skeleton: `autotool` (default),
  `cmake`, `meson` or a no-op skeleton for other values.
- `--output=DIR` — output directory.
- `--ask` — display the generated template and confirm using a yes/no dialog.

The generated file includes `setup`, `build` and `package` functions and
uses the compiled architecture for `arch`.

## Built-in Utility Operations

| Operation | Aliases | Summary |
|---|---|---|
| `help` | `h` | Show operations or help for named operations |
| `print` | `echo` | Print messages |
| `set` | — | Set a ymp variable |
| `get` | — | Print one or all variables |
| `eq` | — | Compare two strings |
| `:` | — | Do nothing (always succeeds) |
| `exec` | `exec:run` | Run a command from `PATH` |
| `shell` | `sh` | Run one or more ympsh scripts |
| `sysconf` | `sc` | Run `/etc/sysconf.d` hooks |
| `dialog` | `ask` | Show a terminal message or yes/no dialog |
| `revdep-rebuild` | `rbd:cr` | Check for missing shared libraries |

### `help`

`ymp-cli help` lists all registered operations. `ymp-cli help build install`
prints help for the named operations. `ymp-cli OPERATION --help` also shows
the operation's help text.

### `print`, `set`, `get`, `eq`, `:`

- `print MESSAGE...` (`echo`) prints arguments separated by spaces.
- `set KEY VALUE` assigns a runtime variable.
- `get [KEY...]` prints `KEY = value`; with no arguments all variables are
  listed in sorted order.
- `eq STR1 STR2` returns success when the strings are equal and failure
  otherwise.
- `:` does nothing and succeeds; useful as a placeholder in scripts.

### `exec`

Runs `COMMAND [ARGS...]`, resolving the command with `PATH`, and stores its
exit code in the `EXIT_CODE` variable. The command's status is returned as
the operation status.

### `shell`

`ymp-cli shell FILE...` runs each ympsh script file in order and stops on
the first failing script. See [ympshell.md](ympshell.md) for script syntax.

### `sysconf`

Runs executable files in `${DESTDIR}/etc/sysconf.d/`. It does nothing if
the user is not root or `--no-sysconf` is set. For a non-root `DESTDIR`,
hooks are run inside `chroot DESTDIR`. See [sysconf.md](sysconf.md).

### `dialog`

Requires two arguments, `TITLE TEXT`:

- `--yes-no` — show a yes/no dialog; returns 0 for yes and 1 for no.
- `--message` — show an informational message.

### `revdep-rebuild`

Scans ELF binaries under `/usr/bin`, `/usr/lib`, `/bin` and `/lib` using
`readelf -d` and warns about required shared libraries that cannot be found
in the standard library directories. `--pkgconfig` instead checks `.pc`
files with `pkgconf`.

## Plugin Operations

Plugins are built into shared libraries under the configured plugin
directory when `-Dplugins=true`, `-Dlibrary=true` and `-Dbuild_plugins=true`
are enabled. If a plugin is not installed or plugin support is disabled,
its operation will not be listed.

### `extract`

Aliases: `x`.

```shell
ymp-cli extract --target=./out archive.tar.gz
```

Extracts all files from the given archive(s) into `--target` (default `./`).

### `fetch`

Aliases: `dl`, `download`, `wget`.

```shell
ymp-cli fetch --target=./downloads https://example.org/file.tar.gz
```

Downloads one or more URLs in parallel using libcurl with a progress display.
The target file name is the last path component of the URL. `--target`
defaults to the current directory.

### `debian`

Alias: `deb`.

```shell
ymp-cli debian --extract --target=./work package.deb
ymp-cli debian --create --output=./out package-dir
ymp-cli debian --convert --output=./out package.deb
ymp-cli debian --update-catalog --mirror=...
ymp-cli debian --get-pkgname source-name
ymp-cli debian --install package.deb
```

Options:

- `--extract` — extract Debian package data and control metadata.
- `--create` — create a `.deb` from a directory.
- `--convert` — convert a `.deb` into an `.ymp` package.
- `--install` — convert and install; marked dangerous.
- `--update-catalog` — update the Debian package-name catalog.
- `--get-pkgname` — look up the Debian source package name from the catalog.
- `--mirror=URI` — Debian mirror URI.
- `--target=DIR` / `--output=DIR` — output directory.

### `sandbox`

```shell
ymp-cli sandbox --hostname=build --bind="/src:/src" --network COMMAND [ARGS...]
```

Runs a command inside an isolated namespace sandbox. Options:

- `--hostname=NAME` — sandbox hostname.
- `--bind="SRC:TARGET ..."` — space-separated bind mounts.
- `--network` — share the host network namespace.

### `httpd`

Starts a simple blocking HTTP file server. Options:

- `--address=IP` — listen address (default `127.0.0.1`).
- `--port=PORT` — TCP port (default `8000`).
- `--source=DIR` — served directory (default `/`).

It serves files and directory listings over HTTP.

### `brainfuck`

Alias: `bf`.

```shell
ymp-cli brainfuck program.bf
ymp-cli brainfuck --compile program.bf
```

Interprets a Brainfuck source file, or with `--compile` generates and
compiles C with `gcc` to `/tmp/bf.elf`.

### `hello`

Sample plugin. Its operation is only registered when the `hello`
environment variable is set:

```shell
hello=1 ymp-cli hello
```
