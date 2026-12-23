# Ymp Package Format

An `.ymp` package is an archive created with libarchive (ZIP container).
There are two kinds of packages:

- **Binary package**: `<name>_<version>_<release>_<arch>.ymp`
- **Source package**: `<name>_<version>_<release>_source.ymp`

Both contain a `metadata.yaml` file. Binary packages also contain a file
manifest, a symlink manifest and the payload archive. Source packages contain
the `ympbuild` file and source files instead of `data.tar.gz`.

## Binary Package Layout

```text
example_1.0_1_x86_64.ymp
  metadata.yaml
  files
  links
  data.tar.gz
```

- `metadata.yaml` — package information (see below).
- `files` — regular file list with SHA-1 hashes.
- `links` — symlink list and targets.
- `data.tar.gz` — tar+gzip payload rooted at the filesystem root (`/`).
  With `--compress=xz` the payload is `data.tar.xz`; with `--compress=none`
  it is an uncompressed `data.tar`.

When installing, the package archive is extracted into a temporary area,
the payload (`data.tar*`) is verified against `archive-hash`, and its
content is extracted into the quarantine root filesystem. The `files`,
`links` and `metadata.yaml` files are moved to the installed package
storage.

## Source Package Layout

```text
example_1.0_1_source.ymp
  metadata.yaml
  ympbuild
  example-1.0.tar.gz
  ...
```

A source package contains the `ympbuild` file, its cached source files and
`metadata.yaml`. When a source package is installed, it is extracted into the
source cache and built with `build_binary_from_path()`; the resulting binary
payload is then imported into quarantine.

## `metadata.yaml`

The top-level key is `ymp`, followed by either a `package` or a `source`
section.

### Binary package metadata

```yaml
ymp:
  package:
    name: example
    version: 1.0
    description: example package
    release: 1
    arch: x86_64
    depends:
      - foo
      - bar
    group:
      - app.misc
    archive-hash: 4b81087c9aa8c4e631ca3a51d2c5c749f6077183
```

Fields:

- `name`, `version`, `release`, `description` — package identity.
- `arch` — architecture string recorded from `uname -m` by the build.
- `depends` — runtime dependency list. An entry may list alternatives
  separated by `|` (for example `python3.14|python3.13`); alternatives are
  evaluated left to right, preferring an already installed package first and
  then the first alternative available in the configured repositories.
- `group` — package group list (read by package loading and dependency
  resolution).
- `unsafe: true` — marks a package that requires `--unsafe` during
  extraction and `--allow-unsafe` during quarantine validation.
- `archive-hash` — SHA-1 hash of the payload archive, checked during
  extraction.
- `archive-size` — payload size (optional).

### Source package metadata

```yaml
ymp:
  source:
    name: example
    version: 1.0
    description: example package
    release: 1
    depends:
      - foo
    makedepends:
      - gcc
    arch:
      - x86_64
    provides:
      - example-api
    replaces:
      - old-example
    source:
      - https://example.org/example-1.0.tar.gz
    use-flags:
      - foo
    foo-depends:
      - libfoo
```

`use-flags` lists both `uses` and `uses_extra` flags; each `<flag>-depends`
section lists dependencies associated with that flag.

## `files` Manifest

Each line describes a regular file. It starts with a 40-character SHA-1 hex
digest, followed by a space and the path relative to the target root,
without a leading slash:

```text
3760de851dfe0e88af01362680c8354252c59026 usr/bin/example
b7f123b49345e9274f3f894b2e8aed7ed0716ca0 usr/lib64/libexample.so.1
```

The hashes are generated from the files in the packaging `output` directory.
The manifest is used by quarantine validation and by `remove` to locate
installed files.

## `links` Manifest

Each line describes a symbolic link as `<link-path> <target>` where the link
path is relative to the target root:

```text
usr/lib64/libexample.so.1 libexample.so.1.2
usr/bin/example ../libexec/example
```

The target is stored as returned by `readlink()`. Quarantine validation and
`remove` use this list to check and remove symlinks.

## Repository Index (`ymp-index.yaml`)

A repository is a directory containing `.ymp` packages and an index file
`ymp-index.yaml`. The index is created by `ymp-cli repo --index`:

```yaml
index:
  name: main
  date: 1700000000
  package:
    name: example
    version: 1.0
    description: example package
    release: 1
    arch: x86_64
    depends:
      - foo
    md5sum: ...
    sha256sum: ...
    size: 123456
    uri: /e/example/example_1.0_1_x86_64.ymp
  source:
    name: example
    version: 1.0
    description: example package
    release: 1
    md5sum: ...
    sha256sum: ...
    size: 123456
    uri: /e/example/example_1.0_1_source.ymp
```

- `index.name` is stored by `repo --index`; when loading a cached repository
  index, it is used to locate the repository source file under
  `${DESTDIR}${STORAGE}/sources.list.d/`; if it is missing, `main` is used
  as a fallback.
- `index.date` is the generation timestamp.
- Each `package`/`source` section contains package metadata plus `uri`,
  `md5sum`, `sha256sum` and `size`. The
  `uri` is joined to the repository URI by replacing `$uri` in the
  repository source URI with that value, or appending the relative path
  when the source URI has no `$uri` placeholder.
- During `repo --index`, the index is signed with GPG, producing
  `ymp-index.yaml.gpg`. Repository updates fetch both files, verify the
  signature with `${DESTDIR}${STORAGE}/gpg/<source-file-name>.gpg` and cache
  the result as `${DESTDIR}${STORAGE}/index/<source-file-name>.yaml`.
  Updates reject an index that lacks an `index:` area.
