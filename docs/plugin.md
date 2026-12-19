# Plugin Development Guide

ymp2 plugins are shared objects (`.so` files) loaded at initialization with
`dlopen()`. Each plugin exports a `plugin_init(Ymp *ymp)` function that can
register one or more operations.

Plugin support requires all of the following at build time:

- `-Dbuild_plugins=true` — compiles plugin loading support (`PLUGIN_SUPPORT`)
- `-Dlibrary=true` — plugins link against `libymp`
- `-Dplugins=true` — builds the bundled plugins

The plugin directory is set with the Meson option `-Dplugindir=DIR`
(default `/lib/turkmen/plugins`). When `ymp_init()` runs, every filename
ending in `.so` in the compiled plugin directory is loaded. Plugins execute
in the ymp process, so only trusted binaries should be installed into the
plugin directory.

## Prerequisites

- `libymp` and its headers installed
- pkg-config
- A C compiler
- The `ymp.pc` pkg-config file (its Cflags define the `visible` visibility
  macro used by `plugin_init`)

## Writing a Plugin

Include the core headers:

```c
#include <stdio.h>
#include <string.h>

#include <core/ymp.h>
#include <core/operations.h>
#include <utils/error.h>
```

### Plugin Initialization

Export `plugin_init` with the `visible` macro:

```c
visible void plugin_init(Ymp *ymp) {
    /* register operations here */
}
```

The loader calls `plugin_init(ymp)` after `dlopen()`. If the symbol is not
present, the library is closed silently.

### Registering an Operation

Zero-initialize the `Operation` structure, fill its fields and register it
on `ymp->manager`:

```c
static int hello_fn(char **args) {
    for (size_t i = 0; args[i]; i++) {
        print("%s ", args[i]);
    }
    print("\n");
    return 0;
}

visible void plugin_init(Ymp *ymp) {
    Operation op = { 0 };
    op.name = "hello";
    op.alias = "selam:hi"; /* colon-separated aliases, or NULL */
    op.description = "Say hello";
    op.help = help_new();
    help_add_string(op.help, "MESSAGE... : message to print");
    help_add_parameter(op.help, "--excited", "append an exclamation mark");
    op.min_args = 0;
    op.call = (callback) hello_fn;

    operation_register(ymp->manager, op);
}
```

Field notes:

- `name` — operation name (non-NULL).
- `alias` — optional colon-separated alias list (`"a:b"`), or `NULL`.
- `description` — short text shown in `ymp-cli help`.
- `help` — optional `Help *` created with `help_new()`. Use
  `help_add_string()` for positional arguments and `help_add_parameter()`
  for `--option` descriptions.
- `min_args` — minimum argument count checked by the operation manager.
- `call` — callback cast with `(callback)`. At runtime it receives a
  NULL-terminated `char **` argument array.

Callbacks receive their arguments after generic `--name=value` options have
been removed by the argument parser. Options are available as ymp variables
through `ymp->variables` (`variable_get_value()`); omitted boolean options
have the value `"true"`. Return `0` on success and a positive status on
failure. A return value greater than zero causes the operation manager to
report the failure. Diagnostics should be queued with `error_add()`; error
message strings must end with `\n`.

The shipped `plugin/hello.c` demonstrates a minimal plugin; its operation is
only registered when the `hello` environment variable is set:

```shell
hello=1 ymp-cli hello
```

A plugin with variables and options can store `ymp->variables` in a static
variable during `plugin_init`:

```c
static VariableManager *vars;

static int example_fn(char **args) {
    (void) args;
    const char *message = variable_get_value(vars, "message");
    print("message: %s\n", message);
    return 0;
}

visible void plugin_init(Ymp *ymp) {
    vars = ymp->variables;

    Operation op = { 0 };
    op.name = "example";
    op.alias = NULL;
    op.description = "Example plugin operation";
    op.help = help_new();
    help_add_parameter(op.help, "--message", "message to print");
    op.min_args = 0;
    op.call = (callback) example_fn;
    operation_register(ymp->manager, op);
}
```

## Compiling and Installing

Compile as a position-independent shared object and link with libymp:

```shell
gcc -shared -fPIC hello.c -o libymp_hello.so \
    $(pkg-config --cflags --libs ymp)
```

`pkg-config --cflags` supplies `-Dvisible=...` so that `plugin_init` is
exported from the shared object.

Install the `.so` into the plugin directory used by your ymp build. For
example, with the default plugin directory:

```shell
sudo install -Dm755 libymp_hello.so /lib/turkmen/plugins/libymp_hello.so
```

If ymp was configured with `-Dplugindir=$PWD/build`, that directory is the
one scanned at startup. `ymp-cli get plugindir` prints the configured value
as `plugindir = <path>`; use the path portion for installation. Alternatively
inspect the build configuration:

```shell
meson configure build | grep plugindir
```

After installing the library, the operation is available in the next ymp
process:

```shell
ymp-cli example --message="hello from plugin"
ymp-cli help example
```

## Bundled Plugins

The repository's `plugin/` directory builds these shared libraries when
plugins are enabled:

- `brainfuck` (`bf`) — Brainfuck interpreter/compiler
- `code-runner` (`cdrn`) — job file runner for local build/test commands
- `compress` (`prs`) — create zip/tar/cpio/ar archives
- `debian` (`deb`) — Debian package conversion and catalog helpers
- `extract` (`x`) — archive extraction
- `fetch` (`dl`, `download`, `wget`) — concurrent file downloader
- `hello` — minimal example plugin
- `httpd` — simple HTTP server
- `sandbox` — namespace sandbox command runner

See [operations.md](operations.md) for their options and arguments.
