#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/operations.h>
#include <core/ymp.h>
#include <utils/debian.h>
#include <utils/file.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static VariableManager *vars;
static Ymp *ymp_instance;

// CLI boolean options are stored as "true"/"false" variables.
static bool flag_enabled(const char *name) {
    char *value = variable_get_value(vars, name);
    return value && strcmp(value, "true") == 0;
}

// Prefer --target, then --output, and finally fall back to the current
// directory. Returns either the variable value or the supplied cwd buffer.
static const char *get_target_dir(char *buffer, size_t size) {
    char *target = variable_get_value(vars, "target");
    if (!target || strlen(target) == 0) {
        target = variable_get_value(vars, "output");
    }
    if (!target || strlen(target) == 0) {
        if (getcwd(buffer, size) == NULL) {
            perror("getcwd() error");
            return NULL;
        }
        return buffer;
    }
    return target;
}

static int deb_fn(char **args) {
    char target_buf[PATH_MAX];
    const char *target = get_target_dir(target_buf, sizeof(target_buf));
    if (!target) {
        return 1;
    }
    int status = 0;

    // Each flag is independent and processes all positional arguments.
    if (flag_enabled("extract")) {
        for (size_t i = 0; args[i]; i++) {
            if (!deb_extract(args[i], target)) {
                status = 1;
            }
        }
    }
    if (flag_enabled("create")) {
        for (size_t i = 0; args[i]; i++) {
            if (!deb_create(args[i], target)) {
                status = 1;
            }
        }
    }
    if (flag_enabled("update-catalog")) {
        if (!debian_update_catalog()) {
            status = 1;
        }
    }
    if (flag_enabled("get-pkgname")) {
        for (size_t i = 0; args[i]; i++) {
            char *name = find_debian_pkgname_from_catalog(args[i]);
            print("%s\n", name ? name : "");
            free(name);
        }
    }
    // --install implies --convert; converted packages are installed below.
    if (flag_enabled("install")) {
        variable_set_value(vars, "convert", "true");
    }
    if (flag_enabled("convert")) {
        for (size_t i = 0; args[i]; i++) {
            char *package = debian_convert_package(args[i]);
            if (!package) {
                status = 1;
                continue;
            }
            if (flag_enabled("install")) {
                // Install the converted package without emerge/build support,
                // optionally allowing unsafe packages when requested.
                variable_set_value(vars, "no-emerge", "true");
                if (flag_enabled("unsafe")) {
                    variable_set_value(vars, "allow-unsafe", "true");
                }
                char *iargs[] = { package, NULL };
                if (operation_main(ymp_instance->manager, "install", iargs) != 0) {
                    status = 1;
                }
            }
            free(package);
        }
    }
    return status;
}

// Register the "debian" operation and its CLI options.
visible void plugin_init(Ymp *ymp) {
    vars = ymp->variables;
    ymp_instance = ymp;
    Operation op;
    memset(&op, 0, sizeof(op));
    op.name = "debian";
    op.description = _("Debian package operations.");
    op.alias = "deb";
    op.help = help_new();
    help_add_parameter(op.help, "--extract", _("extract debian package"));
    help_add_parameter(op.help, "--create", _("create debian package"));
    help_add_parameter(op.help, "--convert", _("convert debian package to ymp package"));
    help_add_parameter(op.help, "--install", _("install debian package (Dangerous)"));
    help_add_parameter(op.help, "--update-catalog", _("update debian catalog from debian repository"));
    help_add_parameter(op.help, "--get-pkgname", _("get source package name from catalog"));
    help_add_parameter(op.help, "--mirror", _("debian mirror url"));
    help_add_parameter(op.help, "--target", _("output/target directory"));
    help_add_parameter(op.help, "--output", _("output directory"));
    op.min_args = 0;
    op.call = (callback) deb_fn;
    operation_register(ymp->manager, op);
}
