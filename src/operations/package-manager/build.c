#include <config.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <data/build.h>
#include <data/dependency.h>
#include <data/repository.h>
#include <utils/array.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/process.h>
#include <utils/string.h>

static char *git_clone(const char *git_url) {
    char *destdir = get_value("DESTDIR");
    char *git = which("git");
    char *ret = build_string("%s/%s/.cache/%s", destdir, get_value("BUILD_DIR"),
                             basename((char *) git_url));
    char *parent = strdup(ret);
    create_dir(dirname(parent));
    free(parent);
    char *args[] = { git, "clone", "--depth=1", (char *) git_url, ret, NULL };
    int rc = run_args(args);
    free(git);
    if (rc == 0) {
        return ret;
    }
    free(ret);
    return NULL;
}

static void free_string_list(char **list) {
    if (!list) {
        return;
    }
    for (size_t i = 0; list[i]; i++) {
        free(list[i]);
    }
    free(list);
}

static bool dependency_installed(const char *name) {
    if (!name || strlen(name) == 0 || name[0] == '@') {
        return true;
    }
    char *meta = build_string("%s/%s/metadata/%s.yaml", get_value("DESTDIR"), STORAGE, name);
    bool installed = isfile(meta);
    free(meta);
    return installed;
}

static bool dependency_in_repository(Repository **repos, const char *name, bool is_source) {
    if (!repos) {
        return false;
    }
    for (size_t i = 0; repos[i]; i++) {
        if (repository_get(repos[i], name, is_source)) {
            return true;
        }
    }
    return false;
}

static int check_dependency_list(char **deps, Repository ***repos, bool is_source) {
    for (size_t i = 0; deps && deps[i]; i++) {
        if (strlen(deps[i]) == 0 || dependency_installed(deps[i])) {
            continue;
        }
        if (!*repos) {
            *repos = resolve_begin();
        }
        if (dependency_in_repository(*repos, deps[i], is_source)) {
            char *msg = build_string(_("Packages is not installed: %s\n"), deps[i]);
            error_add(msg);
            free(msg);
            return 1;
        }
        char *msg = build_string(_("Package is not installable: %s\n"), deps[i]);
        error_add(msg);
        free(msg);
        return 2;
    }
    return 0;
}

static int check_build_dependencies(const char *path) {
    if (get_bool("ignore-dependency")) {
        warning(_("Dependency check disabled\n"));
        return 0;
    }
    char *ympfile = build_string("%s/ympbuild", path);
    char *ctx = ympfile ? readfile(ympfile) : NULL;
    free(ympfile);
    if (!ctx) {
        return 0;
    }
    ympbuild ymp = { 0 };
    ymp.ctx = ctx;
    bool is_source = !get_bool("no-emerge");
    Repository **repos = NULL;
    int status = 0;

    char **deps = ympbuild_get_array(&ymp, "makedepends");
    status = check_dependency_list(deps, &repos, is_source);
    free_string_list(deps);

    if (status == 0) {
        deps = ympbuild_get_array(&ymp, "depends");
        status = check_dependency_list(deps, &repos, is_source);
        free_string_list(deps);
    }

    if (status == 0) {
        array *flags = array_new();
        // package.use.<name> takes precedence over global build:use for builds.
        char *package_name = ympbuild_get_value(&ymp, "name");
        char *package_use = (package_name && package_name[0] != '\0')
                                ? ymp_get_config_value("package.use", package_name)
                                : NULL;
        free(package_name);
        char *uses = (package_use && package_use[0] != '\0')
                         ? package_use
                         : strdup(get_value("build:use"));
        if (uses && uses[0] == '\0' && getenv("USE")) {
            free(uses);
            uses = strdup(getenv("USE"));
        }
        if (uses && strlen(uses) > 0) {
            char **parts = split(uses, " ");
            if (parts) {
                array_adds(flags, parts);
                free_string_list(parts);
            }
        } else {
            array_add(flags, "all");
        }
        if (array_has(flags, "all")) {
            array_remove(flags, "all");
            char **all = ympbuild_get_array(&ymp, "uses");
            if (all) {
                array_adds(flags, all);
                free_string_list(all);
            }
        }
        if (array_has(flags, "extra")) {
            array_remove(flags, "extra");
            char **extra = ympbuild_get_array(&ymp, "uses_extra");
            if (extra) {
                array_adds(flags, extra);
                free_string_list(extra);
            }
        }
        size_t count = 0;
        char **flag_list = array_get(flags, &count);
        for (size_t i = 0; i < count && status == 0; i++) {
            if (!flag_list[i] || strlen(flag_list[i]) == 0) {
                continue;
            }
            char *key = build_string("%s_depends", flag_list[i]);
            deps = key ? ympbuild_get_array(&ymp, key) : NULL;
            free(key);
            status = check_dependency_list(deps, &repos, is_source);
            free_string_list(deps);
        }
        free_string_list(flag_list);
        array_unref(flags);
        free(uses);
    }

    if (repos) {
        resolve_end(repos);
    }
    free(ctx);
    return status;
}

static int build_one(char *arg, const char *target, const char *git_path) {
    char *build_arg = git_path ? (char *) git_path : arg;
    int dependency_status = check_build_dependencies(build_arg);
    if (dependency_status != 0) {
        return dependency_status;
    }
    char *cache = build_source_from_path(build_arg);
    if (!cache) {
        char *msg = build_string(_("Failed to create source from path: %s\n"), build_arg);
        error_add(msg);
        free(msg);
        return 1;
    }

    if (!get_bool("no-source")) {
        char *spkg = create_package(cache);
        if (!spkg) {
            error_add(_("Failed to create source package.\n"));
            free(cache);
            return 1;
        }
        char *sname = ympbuild_source_filename(build_arg);
        char *target_sfile = sname ? build_string("%s/%s", target, sname) : NULL;
        if (!target_sfile) {
            error_add(_("Failed to determine source package filename.\n"));
            free(spkg);
            free(sname);
            free(cache);
            return 1;
        }
        create_dir(target);
        if (!move_file(spkg, target_sfile)) {
            char *msg = build_string(_("Failed to move source package to: %s\n"), target_sfile);
            error_add(msg);
            free(msg);
            free(spkg);
            free(sname);
            free(target_sfile);
            free(cache);
            return 1;
        }
        free(spkg);
        free(sname);
        free(target_sfile);
    }

    if (get_bool("no-binary")) {
        free(cache);
        return 0;
    }

    debug("Build cache %s\n", cache);
    if (!isdir(cache)) {
        char *msg = build_string(_("Build directory is invalid: %s\n"), cache);
        error_add(msg);
        free(msg);
        free(cache);
        return 1;
    }
    char *fbuild = build_binary_from_path(cache);
    if (fbuild == NULL) {
        error_add(_("Failed to build binary package.\n"));
        free(cache);
        return 1;
    }
    char *pkg = create_package(fbuild);
    debug("Output package %s %s\n", pkg, arg);
    char *pname = ympbuild_package_filename(build_arg);
    char *target_pfile = pname ? build_string("%s/%s", target, pname) : NULL;
    create_dir(target);
    int result = 0;
    if (!pkg || !target_pfile) {
        error_add(_("Failed to create binary package.\n"));
        result = 1;
    } else if (!move_file(pkg, target_pfile)) {
        char *msg = build_string(_("Failed to move package to: %s\n"), target_pfile);
        error_add(msg);
        free(msg);
        result = 1;
    }
    free(fbuild);
    free(pkg);
    free(pname);
    free(cache);
    if (get_bool("install") && target_pfile && result == 0) {
        char *iargs[] = { target_pfile, NULL };
        int status = operation_main(global->manager, "install", iargs);
        if (status != 0) {
            free(target_pfile);
            return status;
        }
    }
    free(target_pfile);
    return result;
}

static int build(void **args) {
    for (size_t i = 0; args[i]; i++) {
        char *orig_arg = args[i];
        char *target = get_value("output");
        if (strlen(target) == 0) {
            target = orig_arg;
        }
        char *git_path = NULL;
        if (startswith(orig_arg, "git://") || endswith(orig_arg, ".git")) {
            git_path = git_clone(orig_arg);
            if (!git_path) {
                warning(_("Failed to fetch git repository\n"));
                error_add(_("Failed to fetch git repository.\n"));
                return 1;
            }
        }
        int result = build_one(orig_arg, target, git_path);
        free(git_path);
        if (result != 0) {
            return result;
        }
    }
    return 0;
}

void build_init(OperationManager *manager) {
    Operation op;
    op.name = "build";
    op.description = _("Build package");
    op.alias = "bi:make";
    op.help = help_new();
    help_add_parameter(op.help, "--no-source", _("do not generate source package"));
    help_add_parameter(op.help, "--no-binary", _("do not generate binary package"));
    help_add_parameter(op.help, "--no-build", _("do not run build functions"));
    help_add_parameter(op.help, "--unsafe", _("do not check filesystem safety"));
    help_add_parameter(op.help, "--no-package", _("do not run test and package functions"));
    help_add_parameter(op.help, "--ignore-dependency", _("disable dependency check"));
    help_add_parameter(op.help, "--no-emerge", _("use binary packages"));
    help_add_parameter(op.help, "--builddir", _("build directory"));
    help_add_parameter(op.help, "--compress", _("compress format"));
    help_add_parameter(op.help, "--install", _("install after build"));
    help_add_parameter(op.help, "--output", _("output directory for built packages"));
    help_add_string(op.help, _("FILE... : ympbuild files or directories to build"));
    op.call = (callback) build;
    op.min_args = 1;
    operation_register(manager, op);
}
