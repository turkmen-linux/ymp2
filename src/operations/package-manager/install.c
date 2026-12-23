#include <config.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <data/dependency.h>
#include <data/quarantine.h>
#include <data/repository.h>
#include <utils/array.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/jobs.h>
#include <utils/process.h>
#include <utils/string.h>
#include <utils/yaml.h>

#include <utils/sysconf.h>

static int download_cb(Package *p, int num) {
    Repository *r = (Repository *) p->repo;
    if (!p->repo) {
        // package file or non-repository package
        return 0;
    }
    print(_("Downloading: %s\n"), p->name);
    debug("download %d %s\n", num, r->uri);
    if (!package_download(p, r->uri)) {
        print(_("Download failed for: %s\n"), p->name);
        char *msg = build_string(_("Download failed for: %s\n"), p->name);
        error_add(msg);
        free(msg);
        return 1;
    }
    if (!package_load_from_file(p, p->path)) {
        char *msg = build_string(_("Failed to load downloaded package: %s\n"), p->path);
        error_add(msg);
        free(msg);
        return 1;
    }
    return 0;
}

// Serialize extraction and quarantine updates because they write shared
// metadata/files trees, even when downloads run in parallel.
static pthread_mutex_t install_lock = PTHREAD_MUTEX_INITIALIZER;

static int install_cb(Package *p, int num) {
    debug("install %d", num);
    print(_("Installing: %s\n"), p->name);
    pthread_mutex_lock(&install_lock);
    if (!package_extract(p)) {
        // Always release the lock before returning on failure.
        pthread_mutex_unlock(&install_lock);
        print(_("Installation failed for: %s\n"), p->name);
        char *msg = build_string(_("Installation failed for: %s\n"), p->name);
        error_add(msg);
        free(msg);
        return 1;
    }
    if (get_bool("sync-single")) {
        bool valid = quarantine_validate();
        pthread_mutex_unlock(&install_lock);
        if (!valid) {
            error_add(_("Quarantine validation failed.\n"));
            return 1;
        }
        int phase_status = sysconf_run_phase("postinst", NULL);
        if (phase_status != 0) {
            return phase_status;
        }
        return 0;
    }
    pthread_mutex_unlock(&install_lock);
    return 0;
}

static int install_local_cb(Package *p, int num) {
    int status = install_cb(p, num);
    package_unref(p);
    return status;
}

static array *scheduled = NULL;

static bool install_schedule(char *name, jobs *download_jobs, jobs *install_jobs) {
    if (isfile(name)) {
        Package *p = package_new();
        if (!p || !package_load_from_file(p, name)) {
            if (p) {
                package_unref(p);
            }
            char *msg = build_string(_("Failed to load package file: %s\n"), name);
            error_add(msg);
            free(msg);
            return false;
        }
        bool ok = true;
        if (!get_bool("ignore-dependency")) {
            for (size_t i = 0; p->dependencies && p->dependencies[i]; i++) {
                Package dep = { 0 };
                dep.name = p->dependencies[i];
                if (package_is_installed(&dep)) {
                    continue;
                }
                if (!install_schedule(p->dependencies[i], download_jobs, install_jobs)) {
                    ok = false;
                    break;
                }
            }
        }
        if (!ok) {
            package_unref(p);
            return false;
        }
        jobs_add(install_jobs, (callback) install_local_cb, p, (void *) 1);
        return true;
    }
    // Resolve dependencies
    Package **res = resolve_dependency(name);
    if (res == NULL || res[0] == NULL) {
        if (res != NULL && get_bool("ignore-satisfied")) {
            return true;
        }
        return false;
    }
    // Define jobs
    for (size_t i = 0; res[i]; i++) {
        if (package_is_installed(res[i]) && !get_bool("reinstall")) {
            continue;
        }
        if (array_has(scheduled, res[i]->name)) {
            continue;
        }
        array_add(scheduled, res[i]->name);
        jobs_add(download_jobs, (callback) download_cb, res[i], (void *) (i + 1));
        jobs_add(install_jobs, (callback) install_cb, res[i], (void *) (i + 1));
    }
    return true;
}

static int install_main(char **args) {
    int status = 0;
    scheduled = array_new();
    // The schedule must exist before any package is added to it.
    if (!scheduled) {
        error_add(_("Failed to allocate installation schedule.\n"));
        return 1;
    }

    // Only load repositories when a package name, upgrade or empty request
    // needs them. Installing local package files alone must work without a
    // configured repository and without recording an empty-repository error.
    bool has_local = false;
    bool need_repos = (args == NULL || args[0] == NULL) || get_bool("upgrade");
    for (size_t r = 0; args && args[r]; r++) {
        if (isfile(args[r])) {
            has_local = true;
        } else {
            need_repos = true;
        }
    }
    Repository **repos = need_repos ? resolve_begin() : NULL;
    if (repos == NULL && !has_local) {
        error_add(_("No repositories configured and no local package specified.\n"));
        array_unref(scheduled);
        scheduled = NULL;
        return 2;
    }
    jobs *download_jobs = jobs_new();
    jobs *install_jobs = jobs_new();
    // Clean up the resolver and partially created job managers on failure.
    if (!download_jobs || !install_jobs) {
        array_unref(scheduled);
        scheduled = NULL;
        resolve_end(repos);
        jobs_unref(download_jobs);
        jobs_unref(install_jobs);
        error_add(_("Failed to allocate installation jobs.\n"));
        return 1;
    }
    // Run package lifecycle hooks (OPERATION=preinst) before installing.
    int preinst_status = sysconf_run_phase("preinst", args);
    if (preinst_status != 0) {
        array_unref(scheduled);
        scheduled = NULL;
        resolve_end(repos);
        jobs_unref(download_jobs);
        jobs_unref(install_jobs);
        return preinst_status;
    }
    // single thread install if sync single or source package installation
    if (get_bool("sync-single") || !get_bool("no-emerge")) {
        install_jobs->parallel = 1;
    }

    // Base packages upgrade first unless dependencies are ignored.
    if (repos != NULL && !get_bool("ignore-dependency")) {
        install_schedule("@sys.base", download_jobs, install_jobs);
    }

    // Upgrade installed packages first
    if (repos != NULL && get_bool("upgrade")) {
        char **need_upgrade = resolve_upgrade(repos);
        if (need_upgrade) {
            for (size_t u = 0; need_upgrade[u]; u++) {
                if (!install_schedule(need_upgrade[u], download_jobs, install_jobs)) {
                    status = 1;
                }
            }
            // Clean up
            for (size_t i = 0; need_upgrade[i]; i++) {
                free(need_upgrade[i]);
            }
            free(need_upgrade);
        }
    }

    // Resolve requested packages
    for (size_t r = 0; args && args[r]; r++) {
        if (!install_schedule(args[r], download_jobs, install_jobs)) {
            status = 1;
        }
    }
    if (status != 0) {
        goto install_main_free;
    }

    // Download packages
    jobs_run(download_jobs);
    if (download_jobs->failed) {
        status = 1;
        goto install_main_free;
    }
    if (get_bool("download-only")) {
        goto install_main_free;
    }

    jobs_run(install_jobs);
    if (install_jobs->failed) {
        status = 1;
        goto install_main_free;
    }

    // Quarantine validate and sync
    if (!quarantine_validate()) {
        error_add(_("Quarantine validation failed.\n"));
        status = 1;
    }
    const char *ldconfig[] = { "/sbin/ldconfig", NULL };
    if (status == 0 && strcmp(get_value("DESTDIR"), "/") == 0 && geteuid() == 0) {
        status = run_args((char **) ldconfig);
        if (status != 0) {
            error_add(_("Failed to run ldconfig.\n"));
        }
    }
    if (status == 0 && !get_bool("download-only")) {
        int postinst_status = sysconf_run_phase("postinst", args);
        if (postinst_status != 0) {
            status = postinst_status;
        }
    }

install_main_free:

    // Cleanup resolver and job managers
    array_unref(scheduled);
    resolve_end(repos);
    jobs_unref(download_jobs);
    jobs_unref(install_jobs);
    return status;
}

void install_init(OperationManager *manager) {
    Operation op;
    op.name = "install";
    op.alias = "it:add:merge";
    op.description = _("Install package");
    op.min_args = 0;
    op.call = (callback) install_main;
    op.help = help_new();
    help_add_parameter(op.help, "--ignore-dependency", _("disable dependency check"));
    help_add_parameter(op.help, "--ignore-satisfied", _("ignore not satisfied packages"));
    help_add_parameter(op.help, "--reinstall", _("reinstall if already installed"));
    help_add_parameter(op.help, "--no-emerge", _("use binary package"));
    help_add_parameter(op.help, "--sync-single", _("sync quarantine after every package installation"));
    help_add_parameter(op.help, "--download-only", _("download packages without installation"));
    help_add_parameter(op.help, "--ignore-quarantine", _("disable quarantine validation"));
    help_add_parameter(op.help, "--upgrade", _("upgrade installed packages"));
    help_add_parameter(op.help, "--ignore-sysconf", _("disable sysconf triggers"));
    help_add_string(op.help, _("PACKAGE... : packages to install"));
    operation_register(manager, op);
}
