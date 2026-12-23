#include <stdio.h>
#include <stdlib.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <data/build.h>

// Build a package source/binary tree from the given ympbuild path.
int main(int argc, char *argv[]) {
    // Check if the user provided a path as an argument
    (void) ymp_init();
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <path>\n", argv[0]);
        return 0;
    }

    // Enable verbose debug logging while running the build.
    logger_set_status(DEBUG, true);

    const char *path = argv[1];

    // Call the build_from_path function
    if (build_from_path(path)) {
        printf("Build environment successfully created from path: %s\n", path);
    } else {
        fprintf(stderr, "Failed to create build environment from path: %s\n", path);
        return 1;
    }

    return 0;
}
