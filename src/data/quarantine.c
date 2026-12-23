#include <config.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <data/quarantine.h>
#include <sys/stat.h>
#include <utils/error.h>
#include <utils/file.h>
#include <utils/hash.h>
#include <utils/jobs.h>
#include <utils/string.h>
#include <utils/yaml.h>

// Validate package-relative file paths, rejecting absolute paths and any ".."
// traversal component.
static bool quarantine_path_is_safe(const char *path) {
    if (!path || path[0] == '\0' || path[0] == '/') {
        return false;
    }
    const char *p = path;
    while (*p) {
        while (*p == '/') {
            p++;
        }
        const char *start = p;
        while (*p && *p != '/') {
            p++;
        }
        size_t len = (size_t) (p - start);
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            return false;
        }
    }
    return true;
}

// Ensure a relative symlink target does not resolve above the package root.
static bool quarantine_symlink_target_is_safe(const char *link_path, const char *target) {
    if (!target || target[0] == '/') {
        return false;
    }
    int depth = -1;
    for (const char *p = link_path; *p;) {
        while (*p == '/') {
            p++;
        }
        if (!*p) {
            break;
        }
        while (*p && *p != '/') {
            p++;
        }
        depth++;
    }
    if (depth < 0) {
        depth = 0;
    }
    for (const char *p = target; *p;) {
        while (*p == '/') {
            p++;
        }
        if (!*p) {
            break;
        }
        const char *start = p;
        while (*p && *p != '/') {
            p++;
        }
        size_t len = (size_t) (p - start);
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (--depth < 0) {
                return false;
            }
        } else if (!(len == 1 && start[0] == '.')) {
            depth++;
        }
    }
    return true;
}

// Function to validate metadata
static int quarantine_validate_metadata(const char *name) {
    print(_("Validating metadata for: %s\n"), name);
    // Get the destination directory from global variables
    char *destdir = variable_get_value(global->variables, "DESTDIR");

    // Initialize status to indicate success or failure
    int status = 0;

    char *metadata_path = build_string("%s/%s/quarantine/metadata/%s.yaml", destdir, STORAGE, name);
    char *metadata = readfile(metadata_path);
    char *data = metadata ? yaml_get_area(metadata, "ymp") : NULL;
    if (!data) {
        warning(_("Invalid metadata for: %s\n"), metadata_path);
        status = 1;
        free(metadata_path);
        free(metadata);
        return status;
    }
    char *area_data = NULL;
    // read package / source area
    if (yaml_has_area(data, "package")) {
        area_data = yaml_get_area(data, "package");
    } else if (yaml_has_area(data, "source")) {
        area_data = yaml_get_area(data, "source");
    } else {
        warning(_("Unsupported package format: %s\n"), metadata_path);
        status = 1;
        free(data);
        free(metadata_path);
        free(metadata);
        return status;
    }
    // check package is unsafe
    char *unsafe = area_data ? yaml_get_value(area_data, "unsafe") : NULL;
    if (unsafe && strcmp(unsafe, "true") == 0) {
        if (strcmp(get_value("allow-unsafe"), "true") != 0 &&
            strcmp(get_value("unsafe"), "true") != 0) {
            warning(_("Package %s is marked as unsafe.\n"), name);
            error_add(_("Package is marked as unsafe.\n"));
            status = 1;
        }
    }
    free(unsafe);
    // cleanup memory
    free(area_data);
    free(data);
    free(metadata);
    free(metadata_path);
    return status;
}

// Function to validate files in the quarantine directory
static int quarantine_validate_files(const char *name) {
    print(_("Validating files for: %s\n"), name);
    // Get the destination directory from global variables
    char *destdir = variable_get_value(global->variables, "DESTDIR");

    // Initialize status to indicate success or failure
    int status = 0;

    // Build the path to the files in quarantine
    char *files_path = build_string("%s/%s/quarantine/files/%s", destdir, STORAGE, name);
    char *rootfs_path = build_string("%s/%s/quarantine/rootfs/", destdir, STORAGE);

    // Check if the files_path is a valid file
    if (!isfile(files_path)) {
        warning(_("Package files not found\n"));
        free(files_path);
        free(rootfs_path);
        return 0;
    }

    // Open the files for reading
    FILE *files = fopen(files_path, "r");
    if (!files) {
        warning(_("Failed to open package files\n"));
        free(files_path);
        free(rootfs_path);
        return 0;
    }
    char line[PATH_MAX + 41];                          // Buffer for reading lines (max file name length is PATH_MAX)
    char actual_file[PATH_MAX + strlen(rootfs_path)];  // Buffer for actual file path (max file name length is PATH_MAX)

    // Read each line from the files
    while (fgets(line, sizeof(line), files)) {
        // Trim newline characters from the end of the line
        size_t line_len = strlen(line);
        while (line_len > 0 && line[line_len - 1] == '\n') {
            line[--line_len] = '\0';
        }

        // Check if the line is valid (length should be greater than 40) and
        // the recorded path cannot escape the package root.
        if (strlen(line) <= 40 || !quarantine_path_is_safe(line + 41)) {
            status = 1;
            goto free_quarantine_validate_files;
        }

        // Build the actual file path in quarantine root filesystem
        snprintf(actual_file, sizeof(actual_file), "%s%s", rootfs_path, line + 41);

        debug("Validate file: %s\n", actual_file + strlen(rootfs_path));

        if (strlen(actual_file) == 0) {
            continue;
        }

        // Check if the actual file exists
        if (!isfile(actual_file)) {
            warning(_("File not found: %s\n"), actual_file);
            status = 1;
        } else {
            // Calculate the SHA1 hash of the actual file
            char *actual_sha1 = calculate_sha1(actual_file);
            if (!actual_sha1) {
                status = 1;
            } else if (strncmp(actual_sha1, line, 40) != 0) {
                status = 1;
            }
            free(actual_sha1);
        }

        // If any status indicates failure, jump to cleanup
        if (status) {
            goto free_quarantine_validate_files;
        }
    }

free_quarantine_validate_files:
    // Cleanup: free allocated memory and close the file
    free(files_path);
    free(rootfs_path);
    fclose(files);
    return status;
}

static int quarantine_validate_links(const char *name) {
    print(_("Validating links for: %s\n"), name);
    // Get the destination directory from global variables
    char *destdir = variable_get_value(global->variables, "DESTDIR");

    // Initialize status to indicate success or failure
    int status = 0;

    // Build the path to the files in quarantine
    char *links_path = build_string("%s/%s/quarantine/links/%s", destdir, STORAGE, name);
    char *rootfs_path = build_string("%s/%s/quarantine/rootfs/", destdir, STORAGE);

    // Check if the files_path is a valid file
    if (!isfile(links_path)) {
        warning(_("Package links not found\n"));
        free(links_path);
        free(rootfs_path);
        return 0;
    }

    // Open the files for reading
    FILE *links = fopen(links_path, "r");
    char line[PATH_MAX];                               // Buffer for reading lines (max file name length is PATH_MAX)
    char actual_link[PATH_MAX + strlen(rootfs_path)];  // Buffer for actual file path (max file name length is PATH_MAX)
    char link_target[PATH_MAX];                        // Buffer for actual file path (max file name length is PATH_MAX)
    if (!links) {
        warning(_("Failed to open package links\n"));
        free(links_path);
        free(rootfs_path);
        return 0;
    }

    // Read each line from the files
    while (fgets(line, sizeof(line), links)) {
        // Trim newline characters from the end of the line
        size_t line_len = strlen(line);
        while (line_len > 0 && line[line_len - 1] == '\n') {
            line[--line_len] = '\0';
        }
        // calcuate offset of link - path seperator
        size_t offset = 0;
        while (line[offset] && line[offset] != ' ') {
            offset++;
        }
        if (line[offset] == '\0') {
            continue;
        }
        // Split the link path from its target before validating the path so
        // ".." components in relative targets do not reject valid links.
        line[offset] = '\0';
        // Reject link entries with unsafe source paths before reading the target.
        if (!quarantine_path_is_safe(line)) {
            status = 1;
            goto free_quarantine_validate_links;
        }
        memset(actual_link, 0, sizeof(actual_link));
        memset(link_target, 0, sizeof(link_target));
        // Build actual_link
        snprintf(actual_link, sizeof(actual_link), "%s%s", rootfs_path, line);
        ssize_t rc = readlink(actual_link, link_target, sizeof(link_target) - 1);
        if (rc < 0) {
            warning(_("Error reading symlink: %s\n"), actual_link);
            perror("readlink");
            status = 1;
            goto free_quarantine_validate_links;
        }
        if ((size_t) rc >= sizeof(link_target)) {
            status = 1;
            goto free_quarantine_validate_links;
        }
        link_target[rc] = '\0';
        debug("Validate link: %s => %s %s\n", line, link_target, line + offset + 1);
        // check links are same
        if (strcmp(link_target, line + offset + 1) != 0) {
            warning(_("Link check failed: %s\n"), actual_link);
            status = 1;
            goto free_quarantine_validate_links;
        }
        // check link does not escape the package root
        if (line[offset + 1] == '/' ||
            !quarantine_symlink_target_is_safe(line, line + offset + 1)) {
            status = 1;
            warning(_("Unsafe symlink target found: %s\n"), actual_link);
            goto free_quarantine_validate_links;
        }
    }
free_quarantine_validate_links:
    // Cleanup: free allocated memory and close the file
    free(links_path);
    free(rootfs_path);
    fclose(links);
    return status;
}

// Function to sync quarantine validated files
visible int quarantine_sync(const char *name) {
    print(_("Syncing quarantine for: %s\n"), name);
    int status = 0;
    // Get the destination directory from global variables
    char *destdir = variable_get_value(global->variables, "DESTDIR");
    char *rootfs_path = build_string("%s/%s/quarantine/rootfs/", destdir, STORAGE);

    // Build the path to the files and links in quarantine
    char *metadata_path = build_string("%s/%s/quarantine/metadata/%s.yaml", destdir, STORAGE, name);
    char *files_path = build_string("%s/%s/quarantine/files/%s", destdir, STORAGE, name);
    char *links_path = build_string("%s/%s/quarantine/links/%s", destdir, STORAGE, name);

    // Open the files for reading
    FILE *links = fopen(links_path, "r");
    FILE *files = fopen(files_path, "r");
    char line[PATH_MAX];                          // Buffer for reading lines (max file name length is PATH_MAX)
    char source[PATH_MAX + strlen(rootfs_path)];  // Buffer for source path (max file name length is PATH_MAX)
    char target[PATH_MAX + strlen(rootfs_path)];  // Buffer for target path (max file name length is PATH_MAX)

    char tmp[PATH_MAX + strlen(rootfs_path)];  // Temporary buffer

    if (!links || !files) {
        if (files)
            fclose(files);
        if (links)
            fclose(links);
        status = 0;
        goto free_quarantine_sync;
    }

    // Read each line from the files
    while (fgets(line, sizeof(line), files)) {
        // Trim newline characters from the end of the line
        size_t line_len = strlen(line);
        while (line_len > 0 && line[line_len - 1] == '\n') {
            line[--line_len] = '\0';
        }
        // Skip malformed manifest entries and unsafe paths during sync.
        if (strlen(line) <= 40 || !quarantine_path_is_safe(line + 41)) {
            continue;
        }
        line[40] = '/';
        // Build source & target path
        snprintf(source, sizeof(source), "%s%s", rootfs_path, line + 40);
        snprintf(target, sizeof(target), "%s%s", destdir, line + 40);
        debug("file: %s -> %s\n", source, target);
        // create parent directory if not exists
        snprintf(tmp, sizeof(tmp), "%s", target);
        char *parent = dirname(tmp);
        create_dir(parent);
        // move file
        int stat = !move_file(source, target);
        if (geteuid() == 0 && chown(target, 0, 0)) {
            stat += 1;
        }
        if (stat != 0) {
            warning(_("Failed to sync: %s => %s\n"), source, target);
            status = stat;
            continue;
        }
    }

    // Read each line from the links
    while (fgets(line, sizeof(line), links)) {
        // Trim newline characters from the end of the line
        size_t line_len = strlen(line);
        while (line_len > 0 && line[line_len - 1] == '\n') {
            line[--line_len] = '\0';
        }
        // calcuate offset of link - path seperator
        size_t offset = 0;
        while (line[offset] && line[offset] != ' ') {
            offset++;
        }
        if (line[offset] == '\0') {
            continue;
        }
        line[offset] = '\0';
        // Never recreate links with unsafe paths or targets on the filesystem.
        if (!quarantine_path_is_safe(line) ||
            !quarantine_symlink_target_is_safe(line, line + offset + 1)) {
            continue;
        }
        snprintf(target, sizeof(target), "%s/%s", destdir, line);
        debug("file: %s -> %s\n", line + offset + 1, target);
        // create parent directory if not exists
        snprintf(tmp, sizeof(tmp), "%s", target);
        char *parent = dirname(tmp);
        create_dir(parent);
        // create symlink
        if (issymlink(target)) {
            unlink(target);
        }
        int stat = symlink(line + offset + 1, target);
        if (stat != 0) {
            warning(_("Failed to sync: %s => %s\n"), target, line + offset + 1);
            status = stat;
            continue;
        }
    }

    // Move files
    snprintf(target, sizeof(target), "%s/%s/files/%s", destdir, STORAGE, name);
    int stat = !move_file(files_path, target);
    if (stat) {
        warning(_("Failed to sync: %s\n"), files_path);
        status += stat;
    }

    // Move files
    snprintf(target, sizeof(target), "%s/%s/links/%s", destdir, STORAGE, name);
    stat = !move_file(links_path, target);
    if (stat) {
        warning(_("Failed to sync: %s\n"), links_path);
        status += stat;
    }

    // Move files
    snprintf(target, sizeof(target), "%s/%s/metadata/%s.yaml", destdir, STORAGE, name);
    stat = !move_file(metadata_path, target);
    if (stat) {
        warning(_("Failed to sync metadata\n"));
        status += stat;
    }

    // Cleanup: free memory
    if (files)
        fclose(files);
    if (links)
        fclose(links);
free_quarantine_sync:
    free(rootfs_path);
    free(files_path);
    free(links_path);
    free(metadata_path);
    return status;
}

static void calculate_leftovers(array *arr, const char *name) {
    char *destdir = variable_get_value(global->variables, "DESTDIR");
    array *list = array_new();
    char *files = build_string("%s/%s/files/%s", destdir, STORAGE, name);
    char *links = build_string("%s/%s/links/%s", destdir, STORAGE, name);
    char *files_new = build_string("%s/%s/quarantine/files/%s", destdir, STORAGE, name);
    char *links_new = build_string("%s/%s/quarantine/links/%s", destdir, STORAGE, name);

    char line[PATH_MAX + 41];
    // read files
    FILE *ffiles = fopen(files, "r");
    if (ffiles) {
        while (fgets(line, sizeof(line), ffiles)) {
            array_add(list, line + 41);
        }
        fclose(ffiles);
    }
    // read links
    FILE *flinks = fopen(links, "r");
    if (flinks) {
        while (fgets(line, sizeof(line), flinks)) {
            size_t offset = 0;
            for (offset = 0; line[offset] && line[offset] != ' '; offset++)
                ;
            line[offset] = '\n';
            array_add(list, line);
        }
        fclose(flinks);
    }
    // read new files
    FILE *ffiles_new = fopen(files_new, "r");
    if (ffiles_new) {
        while (fgets(line, sizeof(line), ffiles_new)) {
            array_remove(list, line + 41);
        }
        fclose(ffiles_new);
    }
    // read links
    FILE *flinks_new = fopen(links_new, "r");
    if (flinks_new) {
        while (fgets(line, sizeof(line), flinks_new)) {
            size_t offset = 0;
            for (offset = 0; line[offset] && line[offset] != ' '; offset++)
                ;
            line[offset] = '\n';
            array_remove(list, line);
        }
        fclose(flinks_new);
    }
    // add leftovers
    size_t len = 0;
    char **items = array_get(list, &len);
    if (items) {
        array_adds(arr, items);
        for (size_t i = 0; i < len; i++) {
            free(items[i]);
        }
        free(items);
    }
    // free memory
    free(files);
    free(links);
    free(files_new);
    free(links_new);
    array_unref(list);
}

// Function to validate all quarantine metadata files
visible bool quarantine_validate() {
    debug("validate event\n");
    // Get the destination directory from global variables
    char *destdir = variable_get_value(global->variables, "DESTDIR");

    // Build the path to the metadata directory
    char *metadata = build_string("%s/%s/quarantine/metadata", destdir, STORAGE);

    // Find all metadata files in the directory
    char **metadatas = find(metadata);
    if (!metadatas) {
        free(metadata);
        return true;
    }

    bool status = false;
    if (get_bool("ignore-quarantine")) {
        warning(_("Quarantine validation disabled.\n"));
        for (size_t i = 0; metadatas[i]; i++) {
            if (endswith(metadatas[i], ".yaml")) {
                metadatas[i][strlen(metadatas[i]) - 5] = '\0';
            }
        }
    } else {
        // Create a new job queue
        jobs *j = jobs_new();
        // Treat job-manager allocation failure as a validation failure.
        if (!j) {
            error_add(_("Failed to allocate quarantine validation jobs.\n"));
            status = true;
        } else {
            // Iterate through each metadata file
            for (size_t i = 0; metadatas[i]; i++) {
                // Check if the file has a .yaml extension
                if (endswith(metadatas[i], ".yaml")) {
                    // Remove the .yaml extension for processing
                    metadatas[i][strlen(metadatas[i]) - 5] = '\0';
                    // Add a job to validate the corresponding files
                    jobs_add(j, (callback) quarantine_validate_metadata, basename(metadatas[i]), NULL);
                    jobs_add(j, (callback) quarantine_validate_files, basename(metadatas[i]), NULL);
                    jobs_add(j, (callback) quarantine_validate_links, basename(metadatas[i]), NULL);
                }
            }

            // Run the jobs and check for failures
            jobs_run(j);
            status = j->failed;  // Capture the failure status
            jobs_unref(j);       // Unreference the job queue
        }
    }

    // create leftover array
    array *leftover = array_new();
    // Release the metadata list before returning if allocation failed.
    if (!leftover) {
        for (size_t i = 0; metadatas[i]; i++) {
            free(metadatas[i]);
        }
        free(metadatas);
        free(metadata);
        return false;
    }

    // Sync if validation sucessfully
    if (!status) {
        jobs *j = jobs_new();
        // Fail the sync phase cleanly if its job manager cannot be created.
        if (!j) {
            error_add(_("Failed to allocate quarantine sync jobs.\n"));
            status = true;
        } else {
            j->fail_stop = false;  // dont stop when one fails
            // Iterate through each metadata file
            for (size_t i = 0; metadatas[i]; i++) {
                calculate_leftovers(leftover, basename(metadatas[i]));
                jobs_add(j, (callback) quarantine_sync, basename(metadatas[i]), NULL);
            }
            // Run the jobs and check for failures
            jobs_run(j);
            status = j->failed;  // Capture the failure status
            jobs_unref(j);       // Unreference the job queue
        }
    }

    // remove leftovers
    size_t len;
    char **left = array_get(leftover, &len);
    char target[PATH_MAX];
    for (size_t i = 0; i < len; i++) {
        left[i][strcspn(left[i], "\n")] = '\0';
        snprintf(target, sizeof(target), "%s/%s", destdir, left[i]);
        unlink(target);
        free(left[i]);
    }
    free(left);
    array_unref(leftover);

    // Reset after sync
    if (strcmp(variable_get_value(global->variables, "no-reset"), "true") != 0) {
        quarantine_reset();
    }

    // Cleanup: free allocated memory for metadata file names
    for (size_t i = 0; metadatas[i]; i++) {
        free(metadatas[i]);
    }
    free(metadata);
    free(metadatas);
    return !status;
}

visible void quarantine_reset() {
    debug("reset event\n");
    // Build quarantine directory
    char *destdir = variable_get_value(global->variables, "DESTDIR");
    char *path = build_string("%s/%s/quarantine/", destdir, STORAGE);
    // remove if exists
    if (isdir(path)) {
        remove_all(path);
    }
    // recreate again
    create_dir(path);
    // cleanup
    free(path);
}
