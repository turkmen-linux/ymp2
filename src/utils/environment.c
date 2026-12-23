#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include <utils/environment.h>

extern char **environ;
static char **environ_save;

// Clear the process environment while preserving PATH (or installing a
// sensible default) so child commands such as compilers can still be found.
visible void clear_env() {
    const char *old_path = getenv("PATH");
    char *path = old_path ? strdup(old_path) : NULL;
    clearenv();
    setenv("PATH", path ? path : "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", 1);
    free(path);
}

// Snapshot the current environment into owned strings. Replaces any previous
// snapshot so repeated save_env() calls do not leak memory.
visible void save_env() {
    if (environ_save) {
        for (size_t i = 0; environ_save[i]; i++) {
            free(environ_save[i]);
        }
        free(environ_save);
        environ_save = NULL;
    }
    int len = 0;
    while (environ[len]) {
        len++;
    }
    char **ret = calloc((len + 1), sizeof(char *));
    if (!ret) {
        return;
    }
    len = 0;
    while (environ[len]) {
        ret[len] = strdup(environ[len]);
        len++;
    }
    ret[len] = NULL;
    environ_save = ret;
}

// Restore the saved environment array and hand ownership back to environ.
visible void restore_env() {
    if (environ_save) {
        environ = environ_save;
        environ_save = NULL;
    }
}
