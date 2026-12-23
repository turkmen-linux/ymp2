# Using libymp

`libymp` is the shared library behind `ymp-cli`. The Meson `library`
option (enabled by default) builds and installs `libymp`, installs the
public headers from `include/`, installs the Vala binding under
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
for shared-library API declarations and links with `-lymp`.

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

- `int sysconf_run(char **args)` and
  `int sysconf_run_phase(const char *phase, char **args)` in
  `include/utils/sysconf.h` — run executable hooks from
  `${DESTDIR}/etc/sysconf.d/` with the current `OPERATION` value or with a
  package lifecycle phase such as `preinst`, `postinst`, `prerm` or
  `postrm`. Both honor `no-sysconf` / `ignore-sysconf` and the root check.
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
