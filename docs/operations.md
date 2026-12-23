# Operations Reference

The command-line executable is `ymp-cli`. The general form is:

```shell
ymp-cli [GLOBAL OPTIONS] OPERATION [OPERATION OPTIONS] [ARGS...]
```

If the first argument is an existing file, it is executed as an ympsh script
instead of being treated as an operation name:

```shell
ymp-cli script.ympsh
ymp-cli shell script.ympsh
```

Global options are any `--name=value` or `--name` options described in
[configuration.md](configuration.md). A `--` token stops option parsing;
remaining arguments are passed to the operation unchanged (and in ympsh
scripts, variable and command expansion is disabled for the rest of the
line). `--help` shows the operation help and aliases are colon-separated
names accepted in place of the operation name.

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
| `remove` | `rm:del:unmerge` | 0 | Remove packages and their reverse dependencies |
| `repo` | `repository` | 0 | Add, remove, update, mirror or index repositories |
| `search` | `sr:find` | 1 | Search packages or installed files |
| `template` | `t` | 0 | Create a new ympbuild file from a template |

### `bootstrap`

```shell
sudo ymp-cli bootstrap --mirror="https://repo.example/\$uri" --destdir=/mnt/root
```

Requires root. The mirror must be provided, and `DESTDIR` must be set to a
non-root directory that does not already contain `etc/os-release`.

Bootstrap creates `dev`, `sys`, `proc`, `run`, `tmp` (mode `0777`) and the
storage subdirectories under `DESTDIR`. It does not mount virtual
filesystems on those directories. It then copies `/etc/resolv.conf`, writes
the repository URI to `sources.list.d/main`, creates an empty
`sources.list`, and writes `/data/user` to `restricted.list`. It fetches the
repository public key from `ymp-index.yaml.asc` (resolved relative to the
mirror) into `${DESTDIR}/tmp/main.asc` and imports it as the `main` keyring,
then runs `repo --update`.

Bootstrap disables sysconf hooks while it installs the base packages
`busybox`, `base-files` and `glibc`, verifies that their installed metadata
exists, and runs `/sbin/ldconfig` inside the target root with `chroot` when
that executable is present. Any extra package arguments are installed
afterward. Finally, unless `--no-sysconf` was given, the `sysconf` operation
is run once in the target root. If an earlier step fails, the original
`no-sysconf` setting is restored and sysconf is not run.

Options:

- `--mirror=URI` — repository mirror URI (required). A `$uri` placeholder is
  substituted with repository-relative paths; otherwise paths are appended
  to the URI.
- `--destdir=DIR` — target root filesystem (required, not `/`).
- `--no-emerge` — use binary packages.
- `--no-sysconf` — skip sysconf hook execution.
- `--ignore-sysconf` — alias for `--no-sysconf`.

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

Before building, dependencies listed in `makedepends`, `depends` and the
selected use flags' `<flag>_depends` arrays are checked against installed
metadata and repository indexes. A missing dependency from a configured
repository fails with a "not installed" error; one that is not available in
any repository fails with a "not installable" error. Use `--ignore-dependency`
to disable this check.

Options:

- `--install` — install the built binary package after building.
- `--output=DIR` — directory for generated `.ymp` packages.
- `--build:use="FLAG..."` — space-separated use flags; `all`/empty enables
  all `uses`, and `extra` expands `uses_extra`.
- `--no-source` — do not create or write the source package.
- `--no-binary` — stop after creating the source package.
- `--no-build` — skip the `prepare`, `setup` and `build` functions.
- `--no-package` — skip the `test` and `package` functions.
- `--unsafe` — skip packaging filesystem safety checks and allow unsafe
  packages when installing/building.
- `--ignore-dependency` — disable the build dependency check.
- `--no-emerge` — check dependencies against binary repository packages.
- `--builddir=DIR` / `--build:directory=DIR` — override the build directory
  (`BUILD_DIR`; a trailing `/` is added when missing).
- `--compress=FORMAT` — payload compression for binary packages: `gzip`
  (default), `xz` or `none` (`gz` is accepted as an alias for `gzip`).
- `--no-sandbox` — do not run build functions inside the build sandbox.

See [ympbuild.md](ympbuild.md) for the ympbuild format.

### `clean`

Removes the package cache, repository index cache, build directory and
resets the quarantine directories. It then runs sysconf hooks with
`OPERATION=clean` unless `--ignore-sysconf` (or `--no-sysconf`) is set. It
takes no arguments.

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

Options:

- `--deps` — print the dependency closure for each package name,
  space-separated, resolving installed packages first and repositories for
  the rest.
- `--revdeps` — print the reverse-dependency closure from installed
  package metadata.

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
- `--ignore-dependency` — do not resolve dependency lists.
- `--ignore-satisfied` — ignore package names that cannot be resolved.
- `--reinstall` — reinstall packages that are already installed.
- `--download-only` — resolve and download packages, but do not install them
  or validate quarantine.
- `--ignore-quarantine` — skip quarantine validation after installation and
  during per-package sync (a warning is printed); packages are still
  synchronized into `${DESTDIR}`.
- `--ignore-sysconf` — skip sysconf hook execution (`preinst` and
  `postinst` phases).

When repositories are configured and `--ignore-dependency` is not set, the
virtual `@sys.base` group is scheduled before requested packages. Before
installation, sysconf hooks are run with `OPERATION=preinst`; after a
successful installation (unless `--download-only` was given), they are run
with `OPERATION=postinst`. After installation, quarantine is validated and
synchronized, and `ldconfig` is run when `DESTDIR` is `/` and the process is
root. Local package dependencies are also resolved recursively unless
`--ignore-dependency` is set.

### `key`

Manages imported repository signing keys stored under
`${DESTDIR}${STORAGE}/gpg/`:

```shell
ymp-cli key --add --name main repository-key.asc
ymp-cli key --add --name main https://example.org/repository-key.asc
ymp-cli key --remove main
ymp-cli key --list
```

Options:

- `--add` — import an ASCII-armored `.asc` key from a local file or an
  `http://`, `https://` or `file://` URL (requires `--name` and a key
  argument). URLs are downloaded to a temporary file under `${DESTDIR}/tmp`.
- `--remove` — remove keys by name (one or more arguments).
- `--list` — print key names.
- `--name=NAME` — key name used by `--add`.

### `list`

```shell
ymp-cli list --available
ymp-cli list --installed
ymp-cli list --source
ymp-cli list --repository
ymp-cli list --digraph package-name
```

- `--available` — list packages from configured repository indexes,
  deduplicated by name. Installed entries are marked `i` and available
  repository entries are marked `r`.
- `--installed` — list installed packages from metadata.
- `--source` — list available source packages (`repo:source name description`).
- `--repository` — list repository source files with their URI and binary
  and source package counts.
- `--digraph [PACKAGE...]` — print a Graphviz DOT dependency graph for the
  named packages (or an empty graph without arguments), resolving installed
  packages first and repositories for remaining nodes.
- `--quiet` — suppress all list output.

### `remove`

Removes the named packages and any installed packages that depend on them
(reverse dependency resolution). Sysconf hooks are run with
`OPERATION=prerm` before removal and `OPERATION=postrm` afterward. Files,
symlinks and metadata listed for each package are deleted, empty parent
directories are pruned, and `${DESTDIR}${STORAGE}/sysconf/<package>` state
directories are removed with the metadata.

Options:

- `--ignore-dependency` — only remove the named packages, without resolving
  reverse dependents.
- `--without-files` — keep installed files and symlinks, removing only
  database records.
- `--without-metadata` — keep file, link and metadata records while removing
  payload files.
- `--ignore-sysconf` — skip sysconf hook execution (`prerm` and `postrm`
  phases).
- `--unsafe` — also target all installed packages marked `unsafe: true`; it
  can be used with no package arguments.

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
  required; `/` in the name is replaced with `-`. `--with-gpg` fetches the
  optional `ymp-index.yaml.asc` key relative to the URI and imports it into
  the repository keyring; failure to add it is an error.
- `--remove --name NAME` — remove the repository source file; a missing
  repository is an error.
- `--list` — print repository source files and their URIs, plus non-empty
  lines from `sources.list`.
- `--update` — for every non-hidden regular file in `sources.list.d`, fetch
  `ymp-index.yaml` and `ymp-index.yaml.gpg` from each URI, verify the
  signature using `gpg/<source-file-name>.gpg` unless `--ignore-gpg`, check
  that the index contains an `index:` area, and atomically cache the index
  in `index/<source-file-name>.yaml` (and signature in `.yaml.gpg`). Temporary
  downloads are removed on failure. With `--ignore-gpg` the cached `.gpg`
  file is removed.
- `--index PATH --name NAME --repicent RECIPIENT` — scan `.ymp` files under
  `PATH`, write `ymp-index.yaml` with metadata, `md5sum`, `sha256sum`, `size`
  and `uri`, then sign the index with GPG to produce
  `ymp-index.yaml.gpg`. `--name`, `--repicent` and an existing directory are
  required, and the external `gpg` command must be available.
- `--move` — with `--index`, reorganize package files into
  `<first-char>/<name>/<name>_<version>_<release>_<arch>.ymp` before indexing.
- `--mirror URI` / `--mirror=URI` — fetch the index into `--target=DIR`
  (default `.`), fetch its optional signature, validate the index, and mirror
  package files using each package's `uri`. `--no-package` and `--no-source`
  skip binary or source packages. If `--index` is also set together with
  `--target`, `--name` and `--repicent`, the mirrored target is re-indexed.
- `--ignore-gpg` — skip index signature verification during updates.

Repository source files are stored in `${DESTDIR}${STORAGE}/sources.list.d/`.
Each source file may contain multiple URIs, one per line. If a URI contains
`$uri`, that placeholder is replaced with the repository-relative resource
name; otherwise the relative path is appended with a `/` separator.

### `search`

```shell
ymp-cli search pattern
ymp-cli search --package pattern
ymp-cli search --source pattern
ymp-cli search --file /usr/bin/example
```

Searches repository package names and descriptions for each argument
(substring match). Results are formatted as `repo::bin|src::name: desc`.
`--package` limits results to binary packages and `--source` limits results
to source packages. With `--file`, installed file manifests are searched
and matches print `<package> <path>`; with `--installed`, installed package
metadata is searched and matches print `<name>\t<description>`.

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
| `shell` | `sh` | Run ympsh scripts or an interactive shell |
| `sysconf` | `sc` | Run `/etc/sysconf.d` hooks |
| `dialog` | `ask` | Show a terminal message or yes/no dialog |
| `revdep-rebuild` | `rbd:cr` | Check for missing shared libraries |
| `file` | `f` | Copy, move, remove files or extract archives |
| `compress` | `prs` | Create an archive from files or directories |
| `yamlget` | `yaml` | Read a YAML area from a file |
| `kill` | `gg:ğ` | Terminate other ymp processes |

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

`print`, `get` and `help` produce no output when `--quiet` is set.

### `exec`

Runs `COMMAND [ARGS...]`, resolving the command with `PATH`, and stores its
exit code in the `EXIT_CODE` variable. The command's status is returned as
the operation status. `--silent` discards the child's standard output and
standard error.

### `shell`

`ymp-cli shell FILE...` runs each ympsh script file in order and stops on
the first failing script; a missing or unreadable file is an error. With no
arguments, `shell` starts the interactive ympsh shell. On a terminal it
prints a `Ymp >> ` prompt and collects multi-line `if`/`while` blocks until
the matching terminator. See [ympshell.md](ympshell.md) for script syntax.

### `sysconf`

Runs executable files in `${DESTDIR}/etc/sysconf.d/`. It does nothing if
the user is not root or `--no-sysconf` / `--ignore-sysconf` is set. For a
non-root `DESTDIR`, hooks are run inside `chroot DESTDIR`. See
[sysconf.md](sysconf.md).

### `dialog`

Requires two arguments, `TITLE TEXT`:

- `--yes-no` — show a yes/no dialog; returns 0 for yes and 1 for no.
- `--message` — show an informational message.

### `revdep-rebuild`

Scans ELF binaries under `/usr/bin`, `/usr/lib`, `/bin` and `/lib` using
`readelf -d` and warns about required shared libraries that cannot be found
in the standard library directories. `--pkgconfig` instead checks `.pc`
files with `pkgconf`.

### `file`

Aliases: `f`.

```shell
ymp-cli file --copy source.txt target-dir/
ymp-cli file --move "a b" target-dir/
ymp-cli file --remove path...
ymp-cli file --extract --target=out archive.tar.gz
```

- `--copy`, `--move`, `--remove` — file/directory operations. For copy and
  move, the last argument is the destination; with multiple sources the
  destination must be a directory. Destination file names are derived from
  the source basename, directed into the destination when it is a directory.
  Missing source paths are skipped. Directory copies are recursive, and
  moves fall back to copy-and-delete on cross-filesystem errors.
- `--extract` — extract one or more archives into `--target=DIR`
  (default `./`).
- With no action flag, the operation prints its help.

### `compress`

Aliases: `prs`.

```shell
ymp-cli compress --type=tar --algorithm=gzip out.tar.gz dir file.txt
ymp-cli compress --type=zip archive.zip directory
```

The first argument is the output archive path and all remaining arguments
are entries to add. Directories are added recursively with sorted child
entries. Available `--type` values are `zip` (default), `tar`, `p7zip`
(aliases `7z`, `7zip`), `cpio` and `ar`. Available `--algorithm` values are
`none` (default), `gzip`/`gz` and `xz`. A missing input entry or unsupported
format is an error.

### `yamlget`

Aliases: `yaml`.

```shell
ymp-cli yamlget data.yaml top
```

Reads the named top-level YAML key from a file and prints its indented block.
Missing arguments or an unreadable input file fail; an absent key prints
nothing.

### `kill`

Aliases: `gg`, `ğ`.

Scans `/proc` and sends `SIGTERM` to other processes named `ymp`, `ymp-cli`
or `ympsh`, skipping PID 1, the current process and its parent.

## Installed Commands and Helper Scripts

The Meson install also provides command entry points and helper scripts:

- `ymp` and `ympsh` symlinks to `ymp-cli`. Invoking `ympsh` with no arguments
  starts the interactive ympsh shell.
- `ympstrap TARGET [PACKAGES...]` — bootstrap script for creating a target
  root filesystem and installing base packages, runtime dependencies and
  requested packages. `REPO` defaults to the Turkman binary repository mirror.
- `gcc-ymp` and `g++-ymp` — compiler wrappers using the installed
  `start-$(uname -m).o` and `-nostdlib -lc -fno-plt`; `-c`, `-static` and
  `-nostdlib` invocations pass straight through to the real compiler.
- `git-ymp DIFF-REF [ymp build options]` — builds `ympbuild` files changed
  in `git diff DIFF-REF`.
- Bash completion for `ymp`, `ymp-cli` and `ympsh`, plus the archive extract
  desktop entry and the Vala binding (see [libymp.md](libymp.md)).

## Plugin Operations

Plugins are built into shared libraries under the configured plugin
directory when `-Dplugins=true`, `-Dlibrary=true` and `-Dbuild_plugins=true`
are enabled. If a plugin is not installed or plugin support is disabled,
its operation will not be listed.

### `code-runner`

Aliases: `cdrn`.

Installed by the bundled `code-runner` plugin; when plugin support is disabled
or the shared object is not present, this operation and its alias are not
registered.

```shell
ymp-cli code-runner --create job.yaml
ymp-cli code-runner job.yaml [job.yaml...]
```

Runs code-runner job files. A job file has top-level `name`, `on-fail`,
`steps` and `jobs` fields; each job has `uses` (currently `local`), optional
`environs`, and `run` commands (inline list, YAML list, single command or
`|`/`>` block). For example:

```yaml
name: example
on-fail: cleanup
steps:
  - build
jobs:
  build:
    uses: local
    environs:
      - prefix=/usr
    run:
      - echo "installing to $prefix"
  cleanup:
    uses: local
    run:
      - echo "build failed"
```

Steps run in order in a clean child environment containing only a standard
`PATH` plus the job's `environs`, executing each command with `/bin/bash -c`.
On a failing step, the job named by `on-fail` is run and an error is reported;
processing stops with the failing status. `--create FILE` writes a starter job
file; `--plugindir=DIR` is accepted for compatibility and warns if the directory
does not exist. Non-`local` job plugins are rejected as unsupported.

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
