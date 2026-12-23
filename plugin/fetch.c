#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/operations.h>
#include <core/ymp.h>
#include <utils/error.h>
#include <utils/fetcher.h>
#include <utils/file.h>
#include <utils/gui.h>
#include <utils/jobs.h>
#include <utils/string.h>

static VariableManager *vars;

// Progress callback forwarded from the fetcher to the corresponding GUI bar.
static void fetch_progress_cb(const char *url, size_t downloaded, size_t total, void *userdata) {
    (void) url;
    char *id = (char *) userdata;

    gui_progress_update(id, downloaded, total);
}

typedef struct {
    const char *url;
    char *target_file;
    char *id;
} download_job_t;

// Worker callback: register a progress bar, download one file, then release
// the per-job state.
static int download_job_cb(void *ctx, void *args) {
    (void) args;
    download_job_t *dl = (download_job_t *) ctx;

    char title[PATH_MAX];
    const char *base = strrchr(dl->url, '/');
    base = base ? base + 1 : dl->url;
    snprintf(title, PATH_MAX, "%s : %s", _("Download"), base);
    gui_progress_add(dl->id, title, base, 0);

    bool ok = fetch_with_progress(dl->url, dl->target_file, fetch_progress_cb, dl->id);
    gui_progress_remove(dl->id);
    free(dl->target_file);
    free(dl->id);
    free(dl);
    return ok ? 0 : 1;
}

// Download one URL to stdout when no --target is given (ymp1 compatibility),
// otherwise download all URLs in parallel into the target directory.
static int fetch_fn(void **args) {
    const char *target = variable_get_value(vars, "target");
    char **links = (char **) args;

    // ymp1-compatible stdout mode: a single URL without --target is fetched to
    // a temporary file and printed instead of being saved in the cwd.
    bool target_set = target && target[0] != '\0';
    if (links[0] && !links[1] && !target_set) {
        char temp[] = "/tmp/ymp-fetch-XXXXXX";
        int fd = mkstemp(temp);
        if (fd < 0) {
            perror("mkstemp");
            return 1;
        }
        close(fd);
        bool ok = fetch_with_progress(links[0], temp, NULL, NULL);
        if (!ok) {
            unlink(temp);
            return 1;
        }
        char *data = readfile(temp);
        unlink(temp);
        if (!data) {
            return 1;
        }
        fputs(data, stdout);
        fflush(stdout);
        free(data);
        return 0;
    }

    char curdir[PATH_MAX];
    if (!target_set) {
        if (getcwd(curdir, sizeof(curdir)) == NULL) {
            perror("getcwd() error");
            return 1;
        }
        target = curdir;
    }

    // Parallel batch mode: initialize the GUI and schedule one job per URL.
    gui_init();

    jobs *j = jobs_new();
    if (!j) {
        gui_end();
        return 1;
    }

    for (size_t i = 0; links[i]; i++) {
        download_job_t *dl = calloc(1, sizeof(download_job_t));
        if (!dl) {
            perror("calloc");
            break;
        }
        dl->url = links[i];

        const char *base = strrchr(links[i], '/');
        base = base ? base + 1 : links[i];
        // Reject basenames that would escape or ambiguously name the target.
        if (!base || base[0] == '\0' || strcmp(base, ".") == 0 ||
            strcmp(base, "..") == 0) {
            error_add(_("Invalid download target name.\n"));
            free(dl);
            break;
        }

        // Build the destination on the heap to avoid large stack buffers.
        dl->target_file = build_string("%s/%s", target, base);
        char id[32];
        snprintf(id, sizeof(id), "fetch_%zu", i);
        dl->id = strdup(id);
        if (!dl->target_file || !dl->id) {
            free(dl->target_file);
            free(dl->id);
            free(dl);
            break;
        }

        jobs_add(j, (callback) download_job_cb, dl, NULL);
    }

    // Wait for all downloads and map any worker failure to exit status 1.
    jobs_run(j);
    int status = j->failed ? 1 : 0;
    jobs_unref(j);

    gui_end();
    return status;
}

// Register the "fetch" operation and its CLI options.
visible void plugin_init(Ymp *ymp) {
    vars = ymp->variables;
    Operation op;
    op.name = "fetch";
    op.alias = "dl:download:wget";
    op.description = _("file downloader");
    op.help = help_new();
    help_add_parameter(op.help, "--target", _("Target directory"));
    help_add_parameter(op.help, "--ignore-ssl", _("disable ssl verification"));
    op.min_args = 1;
    op.call = (callback) fetch_fn;
    operation_register(ymp->manager, op);
}
