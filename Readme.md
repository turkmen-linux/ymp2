# Yerli ve Milli Package manager

![ymp logo](data/assets/application-x-ymp.svg)

ymp is a package manager for Turkish, written in C. It provides package
installation, repository management, package building, bootstrap, a small
script interpreter (ympsh) and a plugin system.

## Features

- Repository index management and signed index verification
- Package search, listing and information commands
- Dependency and reverse-dependency resolution
- Package installation, removal, quarantine validation and cache cleanup
- Building source and binary packages from `ympbuild` files
- Root filesystem creation with `bootstrap`
- GPG key management
- ympsh script execution
- Dynamic plugin support (`extract`, `fetch`, `debian`, `sandbox`, `httpd`,
  `brainfuck` and `hello`)
- Turkish translation support

See `docs/` for operation, configuration, build and plugin documentation.

## Dependencies

Required to build:

- C compiler (GCC or Clang)
- Meson and Ninja
- pkg-config
- libarchive development files
- libcurl development files
- OpenSSL development files
- ncurses development files

Optional tools:

- gettext (`-Dgettext=true`, enabled by default) for translations
- Vala (`-Dmisc-langs=true`) to build the Vala example
- Doxygen (`-Ddocs=true`) to generate the C API documentation
- `gpg` for repository signing and signature verification
- `git` for building packages from git repositories

## Building

```shell
meson setup build
ninja -C build
```

The resulting binaries are `build/ymp-cli` and, when the library option is
enabled, `build/libymp.so`. To install:

```shell
sudo ninja -C build install
```

The installed command-line executable is named `ymp-cli`.

### Meson options

| Option | Type | Default | Description |
|---|---|---|---|
| `startfiles` | boolean | `true` | Use the architecture start files |
| `library` | boolean | `true` | Build `libymp` and `ymp-cli`; disable for a single static-style binary |
| `plugins` | boolean | `true` | Build the plugin shared libraries |
| `gettext` | boolean | `true` | Enable gettext translations |
| `misc-langs` | boolean | `true` | Build Vala and C++ examples |
| `musl` | boolean | `false` | Use musl-oriented link flags |
| `docs` | boolean | `true` | Configure the documentation target |
| `examples` | boolean | `true` | Build the example programs |
| `build_plugins` | boolean | `true` | Compile plugin loading support into ymp |
| `plugindir` | string | `/lib/turkmen/plugins` | Plugin installation and loading directory |

For example:

```shell
meson setup build -Dgettext=false -Dexamples=false
ninja -C build
```

## Usage

```shell
./build/ymp-cli help
./build/ymp-cli help build
./build/ymp-cli list --installed
./build/ymp-cli search --file bash
./build/ymp-cli install package-name
./build/ymp-cli remove package-name
```

Repository and key examples:

```shell
./build/ymp-cli repo --add "https://example.org/repo/\$uri" --name main
./build/ymp-cli repo --update
./build/ymp-cli key --add --name main key.asc
```

Build a package from a directory containing an `ympbuild` file:

```shell
./build/ymp-cli build --output=./out ./my-package
```

Create a root filesystem with bootstrap (requires root):

```shell
sudo ./build/ymp-cli bootstrap --mirror="https://example.org/repo/\$uri" --destdir=/mnt/target
```

Run an ympsh script:

```shell
./build/ymp-cli shell script.ympsh
```

All options of the form `--name=value` are stored as ymp variables. See
`docs/operations.md` and `docs/configuration.md` for details.

## Documentation

- [docs/index.md](docs/index.md) — documentation overview and project layout
- [docs/operations.md](docs/operations.md) — command and operation reference
- [docs/configuration.md](docs/configuration.md) — runtime variables and storage layout
- [docs/ympbuild.md](docs/ympbuild.md) — writing ympbuild files
- [docs/ympfile.md](docs/ympfile.md) — package and repository file formats
- [docs/ympshell.md](docs/ympshell.md) — ympsh script syntax
- [docs/sysconf.md](docs/sysconf.md) — sysconf hooks
- [docs/libymp.md](docs/libymp.md) — using libymp from C
- [docs/plugin.md](docs/plugin.md) — developing plugins

Generated Doxygen HTML documentation for the public headers and Markdown
guides is published to GitHub Pages by the `Documentation` workflow
(`.github/workflows/docs.yml`) on pushes to `master`/`main` and can also be
triggered manually. Locally, build it with:

```shell
meson setup build -Ddocs=true
ninja -C build docs/doxygen.stamp
```

## License

See [LICENSE.md](LICENSE.md).
