# ympsh Scripts

ymp2 includes a small script interpreter for ympsh files. Scripts are
executed with the `shell` operation or by passing a script file as the first
argument to `ymp-cli`:

```shell
ymp-cli shell script.ympsh
ymp-cli script.ympsh
```

`shell` accepts one or more files and stops when a script returns a non-zero
status.

## Syntax Basics

- Each non-empty line is a command.
- Lines whose first non-whitespace character is `#` are comments.
- Commands are operation names followed by arguments. Operations are the
  same ones available from the CLI (`set`, `get`, `print`/`echo`, `eq`,
  `exec`, `install`, etc.).
- `print`/`echo` expands and prints its arguments.
- Single quotes keep text literal; double quotes allow variable and command
  expansion. Backslash escapes the next character outside single quotes.
- Variable references `$NAME` and `${NAME}` expand to ymp variable values.
- Command substitution `$(command)` and `` `command` `` capture command
  output with trailing newlines removed.
- A `--` token followed by whitespace or end-of-line disables variable and
  command expansion for the rest of that line.
- Generic `--name=value` and `--name` options work inside scripts through the
  same parser used by the CLI.

## Example

```text
#!/usr/bin/env ympsh
# Set and expand a variable
set name World
print Hello $name

# Conditions use operation exit statuses
set num 12
if eq $num 12
    print num is 12
endif

if eq $num 12 and eq 1 1
    print both conditions true
endif

if eq $num 0 or eq 1 1
    print or condition true
endif

if not eq 0 1
    print not false
endif

# Read a line from standard input
read input
print You typed: $input

# Run an external command
exec echo "running from exec operation"
```

## Variables and Operations

- `set KEY VALUE` sets a ymp runtime variable.
- `get [KEY...]` prints variable values.
- `print MESSAGE...` (alias `echo`) prints text.
- `eq A B` succeeds when the two strings are equal.
- `exec COMMAND [ARGS...]` runs an external command and sets `EXIT_CODE`.
- `read [VAR]` reads a line from standard input and optionally stores it in
  `VAR`.
- `exit [CODE]` exits the script with the given status (default `0`).

## Control Flow

The interpreter recognizes:

- `if <operations and conditions>` ... `endif`
- Nested `if`/`endif` blocks
- `while <condition>` ... `endwhile`
- `label NAME` ... `ret`
- `goto NAME`
- `and`, `or`, `not` condition combinators

A condition is an operation call; success (status 0) means true. For
example, `if eq $x 1` calls `eq` with the expanded value and `1`.

## CLI Script Detection

`ymp-cli` checks whether its first argument is an existing regular file. If
so, it reads that file and passes it to `run_script()`. The script's return
status becomes the process exit status.
