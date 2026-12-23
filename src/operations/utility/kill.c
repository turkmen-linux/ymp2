#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/file.h>
#include <utils/string.h>

// Match process names that belong to ymp frontends.
static bool is_ymp_process(const char *name) {
    return name && (iseq(name, "ymp") || iseq(name, "ymp-cli") ||
                    iseq(name, "ympsh"));
}

// Scan /proc and send SIGTERM to other ymp processes, skipping PID 1, this
// process, and its parent.
static int kill_main(char **args) {
    (void) args;
    char **entries = listdir("/proc");
    if (!entries) {
        return 0;
    }
    pid_t self = getpid();
    pid_t parent = getppid();
    for (size_t i = 0; entries[i]; i++) {
        char *end = NULL;
        long pid = strtol(entries[i], &end, 10);
        // Skip non-numeric /proc entries and protected PIDs.
        if (!end || *end != '\0' || pid <= 1 ||
            pid == (long) self || pid == (long) parent) {
            free(entries[i]);
            continue;
        }
        char *comm_path = build_string("/proc/%ld/comm", pid);
        FILE *comm_file = comm_path ? fopen(comm_path, "r") : NULL;
        if (comm_file) {
            char comm[256];
            if (fgets(comm, sizeof(comm), comm_file)) {
                char *name = strip(comm);
                if (is_ymp_process(name)) {
                    debug("Killing ymp process: %ld (%s)\n", pid, name);
                    kill((pid_t) pid, SIGTERM);
                }
                free(name);
            }
            fclose(comm_file);
        }
        free(comm_path);
        free(entries[i]);
    }
    free(entries);
    return 0;
}

// Register the "kill" operation.
void kill_init(OperationManager *manager) {
    Operation op;
    memset(&op, 0, sizeof(op));
    op.name = "kill";
    op.alias = "gg:ğ";
    op.description = _("Kill all other ymp process.");
    op.min_args = 0;
    op.help = help_new();
    op.call = (callback) kill_main;
    operation_register(manager, op);
}
