# Using libymp

`libymp` is the shared library behind `ymp-cli`. The Meson `library`
option (enabled by default) builds and installs `libymp`, installs the
public headers from `include/` (including the legacy ymp1-compatible
headers under `${includedir}/ymp/`), installs the Vala binding under
`${prefix}/share/vala/vapi/`, and generates the `ymp.pc` pkg-config file.

## Prerequisites

- `libymp` and its development headers installed
- A C (or C++) compiler and pkg-config
- Link-time dependencies: libarchive, libcurl, OpenSSL and ncurses (the
  pkg-config file records the ymp link flags; the system libraries must be
  installed)

## Compiling a Program

Include the main header and link with pkg-config:

```c
#include <core/ymp.h>

int main(void) {
    Ymp *ymp = ymp_init();
    if (ymp == NULL) {
        return 1;
    }

    char *args[] = { "Hello from libymp!", NULL };
    ymp_add(ymp, "print", args);

    int status = ymp_run(ymp);
    ymp_unref(ymp);
    return status;
}
```

```shell
gcc -o example example.c $(pkg-config --cflags --libs ymp)
./example
```

To compile against a build tree without installing, point pkg-config at the
generated build data directory (for example
`PKG_CONFIG_PATH=build/data pkg-config --cflags --libs ymp`).

The pkg-config file defines `-Dvisible=__attribute__((visibility("default")))`
for shared-library API declarations and links with `-lymp`. Its include
flags contain both `-I${includedir}` and `-I${includedir}/ymp`, so programs
can use either the native headers (`<core/ymp.h>`) or the ymp1-compatible
headers (`<ymp/ymp.h>` or `<ymp.h>`) with the same pkg-config invocation.

## API Overview

- `Ymp *ymp_init(void)` — initializes the global context, operation manager,
  variables, built-in operations and (when enabled) plugins. Returns `NULL`
  on allocation failure.
- `void ymp_add(Ymp *ymp, const char *name, void *args)` — appends an
  operation to the queue. `args` must point to a NULL-terminated `char **`
  array that remains valid until `ymp_run()` completes.
- `int ymp_run(Ymp *ymp)` — executes queued operations in order and returns
  the last status; execution stops early on a positive status.
- `void ymp_unref(Ymp *ymp)` — frees the context, its variables, operations
  and queue.

The `Ymp` structure exposes `manager` (`OperationManager *`) and `variables`
(`VariableManager *`) for direct use.

`include/core/variable.h` provides the variable manager API:
`variable_manager_new()`, `variable_manager_unref()`,
`variable_set_value()`, `variable_set_value_read_only()`,
`variable_get_value()` and `variable_get_names()`. The operation API is in
`include/core/operations.h`; see [plugin.md](plugin.md) for registering new
operations.

Error handling helpers are declared in `include/utils/error.h`
(`error_add()`, `error()`, `has_error()`), and `core/ymp.h` also provides
`try`/`catch`/`throw` macros around the global `exception` context.

Additional public utility APIs include:

- `int run_args_silent(char *args[])` in `include/utils/process.h` —
  behaves like `run_args()`, but redirects the child's standard output and
  standard error to `/dev/null`.
- `bool fetch_optional(const char *url, const char *path)` in
  `include/utils/fetcher.h` — downloads an optional resource without
  printing or queuing errors; returns `false` when the resource is
  unavailable. `fetch(A, B)` expands to `fetch_with_progress(A, B, NULL,
  NULL)` and `fetch_if_available(A, B)` is a macro alias for
  `fetch_optional(A, B)`.

Headers are organized under `core/`, `data/` and `utils/`. Examples for the
library, package/build data structures and utility helpers are in
`examples/`.

## Legacy ymp1 Source Compatibility

Source-level compatibility with ymp1 is installed under
`${includedir}/ymp/`:

- `ymp/ymp.h` — ymp1 object declarations and API compatibility layer
- `ymp/value.h`, `ymp/array.h`, `ymp/error.h`, `ymp/logger.h`,
  `ymp/jobs.h`, `ymp/archive_extract.h` — ymp1 utility headers
- `ymp/compat_types.h` — GLib and fallback type support

Existing ymp1 C sources can include `<ymp/ymp.h>` (or `<ymp.h>` via the
pkg-config include path). The headers provide macro mappings for the old
unprefixed names (`ymp_init`, `get_value`, `package_new`, `array_add`,
`readfile`, `yamlfile_load`, `builder_build_single`, and so on) to exported
`ymp1_*` wrapper symbols in `libymp.so`. These wrappers are exported from
the hidden-visibility library explicitly and implement ymp1 semantics for
configuration, repositories, packages, ympbuild/builder operations, YAML
reading, arrays, jobs, archive extraction, process/file/hash helpers and
related utility APIs.

This is a source-compatibility layer, not a binary ABI replacement: ymp1
and ymp2 have colliding incompatible signatures for several names, so
existing ymp1 programs must be recompiled against the installed headers and
`pkg-config` flags. Native ymp2 API headers remain `<core/...>`,
`<data/...>` and `<utils/...>`.

The legacy headers use system GLib when both `<glib.h>` and
`<glib-object.h>` are available (`__has_include` detection). If GLib is not
installed, `ymp/compat_types.h` supplies minimal fallback typedefs and
GObject-style macros, so `libymp` and the compatibility headers do not
require GLib as a build or link dependency. The legacy builder follows the
upstream ymp1 ympbuild/YAML/index behavior and normalizes the build
directory as the join of `DESTDIR` and `BUILD_DIR`; see
[ympbuild.md](ympbuild.md#legacy-ymp1-builder-compatibility) for the
supported build semantics.

## C++, Vala and Examples

C++ programs include ymp headers inside `extern "C"`:

```cpp
#include <core/ymp.h>

int main() {
    Ymp *ymp = ymp_init();
    char *args[] = { (char *) "hello world", nullptr };
    ymp_add(ymp, "print", args);
    int status = ymp_run(ymp);
    ymp_unref(ymp);
    return status;
}
```

A Vala binding is provided as `include/ymp.vapi` and installed to
`${prefix}/share/vala/vapi/ymp.vapi` (`Ymp.init()`, `ymp.add(name, args)`,
`ymp.run()`, `ymp.unref()`). The Meson `misc-langs` option builds the C++
and Vala examples when those toolchains are available.

## API Documentation

When Doxygen is installed and `-Ddocs=true` is configured, the `doxygen`
Meson target generates HTML and man documentation from the headers in
`include/` and the Markdown files in `docs/`.
