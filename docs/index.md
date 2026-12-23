# Ymp Source Code Documentation

## Introduction

ymp2 is a C implementation of the ymp package manager. The code base is
split into a reusable `libymp` library, a command-line front end, package
management operations and dynamically loaded plugins.

The command-line executable installed by Meson is `ymp-cli`, with `ymp` and
`ympsh` entry-point symlinks. It can also run an ympsh script passed as its
first argument, and `ympsh` with no arguments starts the interactive shell.

## Project Structure

- **src/core**: Core components:
  - `cli.c` — command-line entry point and script execution
  - `ymp.c` — `Ymp` context, operation queue and plugin loading
  - `operations.c` — operation registry and execution
  - `interpreter.c` — command-line parsing and ympsh script interpreter
  - `variable.c` — runtime variable store
  - `logger.c` — logging and output helpers

- **src/data**: Package management data model:
  - `package.c` — package loading, downloading and extraction
  - `repository.c` — repository index loading and URI resolution
  - `dependency.c` — dependency, reverse-dependency and group resolution
  - `quarantine.c` — staged package validation and synchronization
  - `build.c` — ympbuild processing, source fetching and package creation

- **src/operations**:
  - **package-manager**: `bootstrap`, `build`, `clean`, `info`, `install`,
    `key`, `list`, `remove`, `repo`, `search`, `template`
  - **utility**: `dialog`, `exec`, `file`,
    `help`, `kill`, `print`, `revdep-rebuild`, `set`/`get`/`eq`, `shell`,
    `sysconf`, `yamlget`

- **src/utils**: Reusable helpers for archives, hashing, fetching, files,
  strings, YAML, GPG, Debian packages, sandboxing, jobs, processes and
  terminal interaction.

- **src/start**: Assembly start files for supported architectures
  (aarch64, arm, i686, x86_64).

- **include**: Public headers installed with `libymp` (`core`, `data`,
  `utils`) and the Vala binding `ymp.vapi`.

- **plugin**: Dynamically loaded operations: `brainfuck`, `code-runner`,
  `compress`, `debian`, `extract`, `fetch`, `hello`, `httpd` and `sandbox`.

- **data**: Runtime resources embedded into the binaries or installed with
  the package, including `ympbuild-header.sh`, `debian-names.yaml`, helper
  scripts (`ympstrap`, `gcc-ymp`, `g++-ymp`, `git-ymp`), the bash completion
  file, MIME/desktop files and `ymp.pc.in`.

- **po**: gettext translation sources (`ymp.pot` and `tr.po`).

- **docs**: Markdown documentation and Doxygen configuration.

- **examples**: Example programs for the library, plugins and utilities.

## Components

- **YMP CLI (`ymp-cli`)**: Parses command-line arguments, applies generic
  `--variable=value` options and dispatches an operation or runs a script.
- **libymp**: Shared library exposing `Ymp`, operations, variables, package
  and utility APIs for C, C++ and Vala programs.
- **Operation Manager**: Registers operations and aliases, checks minimum
  argument counts, sets the `OPERATION` variable and reports errors.
- **Interpreter (ympsh)**: Executes ympsh scripts with variable expansion,
  conditionals, loops, labels and `read`/`exit`. Scripts are run through
  `ymp-cli shell FILE...` or `ymp-cli FILE`.
- **Plugin Loader**: Scans the configured plugin directory for `.so` files
  and calls each plugin's `plugin_init(Ymp *)` when `PLUGIN_SUPPORT` is
  enabled.
- **Storage**: Installed package data, repository indexes, caches, keys and
  quarantine state live under `${DESTDIR}${STORAGE}`. The default `STORAGE`
  is `/var/lib/ymp/`.
- **Build directory**: Builds use `BUILD_DIR` (`/tmp/ymp-build/` by
  default), with source caches under `cache/` and per-build directories
  named by the MD5 of the `ympbuild` file.

## Documentation Map

- [operations.md](operations.md) — command-line conventions, operations and
  plugin operations
- [configuration.md](configuration.md) — variables, storage layout and
  environment
- [ympbuild.md](ympbuild.md) — ympbuild file syntax and build behavior
- [ympfile.md](ympfile.md) — `.ymp` package and repository index formats
- [ympshell.md](ympshell.md) — ympsh script syntax
- [sysconf.md](sysconf.md) — sysconf hook mechanism
- [libymp.md](libymp.md) — compiling programs against libymp
- [plugin.md](plugin.md) — writing and installing plugins

## Generating API Documentation

When Doxygen is available and Meson is configured with `-Ddocs=true`, the
`doxygen` target generates HTML and man pages from the Markdown guides in
`docs/` and the public headers in `include/` into the build directory:

```shell
meson setup build -Ddocs=true
ninja -C build docs/doxygen.stamp
```

The HTML output is written to `build/docs/html/` (with `index.html` as the
main page).

### Automated GitHub Pages deployment

The `.github/workflows/docs.yml` workflow installs Doxygen and Graphviz,
builds the documentation with Meson and deploys `build/docs/html/` to GitHub
Pages automatically on pushes to `master`/`main` that touch documentation or
public headers. It can also be run manually from the GitHub Actions tab
(`workflow_dispatch`).

For GitHub Pages to accept deployments, enable **Settings → Pages → Build
and deployment → Source: GitHub Actions** in the repository settings.

See the Meson options in the top-level [Readme.md](../Readme.md) for
library, plugin, translation and example build options.
