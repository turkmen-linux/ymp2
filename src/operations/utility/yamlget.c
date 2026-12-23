#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <utils/error.h>
#include <utils/string.h>
#include <utils/yaml.h>

// Read a YAML file and print the area selected by the given path.
static int yamlget_main(char **args) {
    if (!args || !args[0] || !args[1]) {
        error_add(_("File and path are required.\n"));
        return 1;
    }
    char *data = readfile(args[0]);
    if (!data) {
        char *msg = build_string(_("Failed to read file: %s\n"), args[0]);
        error_add(msg);
        free(msg);
        return 1;
    }
    char *area = yaml_get_area(data, args[1]);
    if (area) {
        print("%s\n", area);
        free(area);
    }
    free(data);
    return 0;
}

// Register the "yamlget" operation.
void yamlget_init(OperationManager *manager) {
    Operation op;
    memset(&op, 0, sizeof(op));
    op.name = "yamlget";
    op.alias = "yaml";
    op.description = _("Parse yaml files");
    op.min_args = 2;
    op.help = help_new();
    help_add_string(op.help, _("[file] [path] : read yaml area"));
    op.call = (callback) yamlget_main;
    operation_register(manager, op);
}
