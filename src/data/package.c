#include <config.h>
#include <ctype.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <data/build.h>
#include <data/package.h>
#include <utils/archive.h>
#include <utils/error.h>
#include <utils/fetcher.h>
#include <utils/file.h>
#include <utils/hash.h>
#include <utils/string.h>
#include <utils/yaml.h>

visible Package *package_new() {
    Package *pkg = calloc(1, sizeof(Package));
    if (!pkg) {
        return NULL;
    }

    pkg->archive = archive_new();
    pkg->is_virtual = false;

    return pkg;
}

visible int package_version_compare(const char *a, const char *b) {
    const char *x = a ? a : "";
    const char *y = b ? b : "";
    while (*x && *y) {
        while (*x && !isalnum((unsigned char) *x)) {
            x++;
        }
        while (*y && !isalnum((unsigned char) *y)) {
            y++;
        }
        if (!*x || !*y) {
            break;
        }
        bool x_digit = isdigit((unsigned char) *x);
        bool y_digit = isdigit((unsigned char) *y);
        if (x_digit && y_digit) {
            const char *x_end = x;
            while (isdigit((unsigned char) *x_end)) {
                x_end++;
            }
            const char *y_end = y;
            while (isdigit((unsigned char) *y_end)) {
                y_end++;
            }
            const char *x_sig = x;
            while (x_sig < x_end && *x_sig == '0') {
                x_sig++;
            }
            const char *y_sig = y;
            while (y_sig < y_end && *y_sig == '0') {
                y_sig++;
            }
            size_t x_len = (size_t) (x_end - x_sig);
            size_t y_len = (size_t) (y_end - y_sig);
            if (x_len != y_len) {
                return x_len < y_len ? -1 : 1;
            }
            int cmp = strncmp(x_sig, y_sig, x_len);
            if (cmp != 0) {
                return cmp < 0 ? -1 : 1;
            }
            x = x_end;
            y = y_end;
        } else if (!x_digit && !y_digit) {
            const char *x_end = x;
            while (isalpha((unsigned char) *x_end)) {
                x_end++;
            }
            const char *y_end = y;
            while (isalpha((unsigned char) *y_end)) {
                y_end++;
            }
            size_t x_len = (size_t) (x_end - x);
            size_t y_len = (size_t) (y_end - y);
            size_t common = x_len < y_len ? x_len : y_len;
            int cmp = strncasecmp(x, y, common);
            if (cmp != 0) {
                return cmp < 0 ? -1 : 1;
            }
            if (x_len != y_len) {
                return x_len < y_len ? -1 : 1;
            }
            x = x_end;
            y = y_end;
        } else {
            return x_digit ? 1 : -1;
        }
    }
    if (!*x && !*y) {
        return 0;
    }
    if (!*x) {
        while (*y) {
            while (*y && !isalnum((unsigned char) *y)) {
                y++;
            }
            if (!*y) {
                break;
            }
            if (isalpha((unsigned char) *y)) {
                return 1;
            }
            while (*y == '0') {
                y++;
            }
            if (isdigit((unsigned char) *y)) {
                return -1;
            }
            while (isdigit((unsigned char) *y)) {
                y++;
            }
        }
        return 0;
    }
    while (*x) {
        while (*x && !isalnum((unsigned char) *x)) {
            x++;
        }
        if (!*x) {
            break;
        }
        if (isalpha((unsigned char) *x)) {
            return -1;
        }
        while (*x == '0') {
            x++;
        }
        if (isdigit((unsigned char) *x)) {
            return 1;
        }
        while (isdigit((unsigned char) *x)) {
            x++;
        }
    }
    return 0;
}

visible void package_unref(Package *pkg) {
    if (pkg->archive) {
        archive_unref(pkg->archive);
    }
    if (pkg->name) {
        free((char *) pkg->name);
    }
    if (pkg->version) {
        free((char *) pkg->version);
    }
    if (pkg->metadata) {
        free((char *) pkg->metadata);
    }
    if (pkg->files) {
        free((char *) pkg->files);
    }
    if (pkg->links) {
        free((char *) pkg->links);
    }
    if (pkg->path) {
        free((char *) pkg->path);
    }
    if (pkg->dependencies) {
        for (size_t i = 0; pkg->dependencies[i]; i++) {
            free(pkg->dependencies[i]);
        }
        free(pkg->dependencies);
    }
    if (pkg->groups) {
        for (size_t i = 0; pkg->groups[i]; i++) {
            free(pkg->groups[i]);
        }
        free(pkg->groups);
    }
    free(pkg);
}

static void package_clear_loaded(Package *pkg) {
    free((char *) pkg->metadata);
    pkg->metadata = NULL;
    free((char *) pkg->files);
    pkg->files = NULL;
    free((char *) pkg->links);
    pkg->links = NULL;
    free((char *) pkg->name);
    pkg->name = NULL;
    free((char *) pkg->version);
    pkg->version = NULL;
    if (pkg->dependencies) {
        for (size_t i = 0; pkg->dependencies[i]; i++) {
            free(pkg->dependencies[i]);
        }
        free(pkg->dependencies);
        pkg->dependencies = NULL;
    }
    if (pkg->groups) {
        for (size_t i = 0; pkg->groups[i]; i++) {
            free(pkg->groups[i]);
        }
        free(pkg->groups);
        pkg->groups = NULL;
    }
}

visible bool package_load_from_file(Package *pkg, const char *path) {
    if (!pkg) {
        return false;
    }
    package_clear_loaded(pkg);
    debug("Package load from file: %s\n", path);
    // Check if the specified path is a valid file
    if (!isfile(path)) {
        char *error_msg = build_string("Failed to load package archive %s\n", path ? path : "");
        error_add(error_msg);
        free(error_msg);
        return false;  // Exit if the file does not exist
    }

    // 1. Load the archive from the specified file path
    if (!archive_load(pkg->archive, path)) {
        char *error_msg = build_string("Failed to load package archive %s\n", path ? path : "");
        error_add(error_msg);
        free(error_msg);
        return false;
    }

    // Read the metadata from the archive
    pkg->metadata = archive_readfile(pkg->archive, "metadata.yaml");
    if (pkg->metadata == NULL) {
        error_add("Failed to load metadata\n");
        return false;  // Exit if metadata loading fails
    }

    // 2. Extract relevant metadata areas
    // Check if the metadata contains an area named "ymp"
    char *tmp_metadata = NULL;
    if (yaml_has_area(pkg->metadata, "ymp")) {
        tmp_metadata = yaml_get_area(pkg->metadata, "ymp");  // Get the "ymp" area
        free((char *) pkg->metadata);
        pkg->metadata = tmp_metadata;
    }

    // Check if the metadata contains a "source" area
    if (yaml_has_area(pkg->metadata, "source")) {
        pkg->is_source = true;                                  // Mark package as a source package
        tmp_metadata = yaml_get_area(pkg->metadata, "source");  // Get the "source" area
        free((char *) pkg->metadata);
        pkg->metadata = tmp_metadata;
    } else if (yaml_has_area(pkg->metadata, "package")) {
        pkg->is_source = false;                                  // Mark package as a regular package
        tmp_metadata = yaml_get_area(pkg->metadata, "package");  // Get the "package" area
        free((char *) pkg->metadata);
        pkg->metadata = tmp_metadata;
    } else {
        error_add("Metadata is invalid\n");  // Handle invalid metadata
        return false;
    }
    return package_load_from_metadata(pkg, pkg->metadata, pkg->is_source);
}

visible bool package_load_from_metadata(Package *pkg, const char *metadata, bool is_source) {
    if (!pkg) {
        error_add("Invalid package\n");
        return false;
    }
    pkg->is_source = is_source;
    pkg->metadata = metadata;
    if (!pkg->is_source && !pkg->is_virtual) {
        // 3. Read the list of files from the archive
        pkg->files = archive_readfile(pkg->archive, "files");
        if (pkg->files == NULL) {
            error_add("Failed to load file list\n");  // Handle failure to load file list
            return false;                             // Exit if file list loading fails
        }

        // Read the list of symlinks from the archive
        pkg->links = archive_readfile(pkg->archive, "links");
        if (pkg->links == NULL) {
            error_add("Failed to load link list\n");  // Handle failure to load link list
            return false;                             // Exit if link list loading fails
        }
    }

    // Read the package information from the archive
    pkg->name = yaml_get_value(pkg->metadata, "name");
    pkg->version = yaml_get_value(pkg->metadata, "version");
    pkg->release = 1;
    char *rel = yaml_get_value(pkg->metadata, "release");
    if (rel == NULL) {
        pkg->release = 0;
    } else if (strlen(rel) > 0) {
        pkg->release = atoi(rel);
    }
    free(rel);
    int dep_count = 0;
    int grp_count = 0;
    pkg->dependencies = yaml_get_array(pkg->metadata, "depends", &dep_count);
    pkg->groups = yaml_get_array(pkg->metadata, "group", &grp_count);
    debug("package:%s - %s - %d - %d\n", pkg->name, pkg->version, dep_count, grp_count);
    return true;
}

visible bool package_download(Package *p, const char *repo_uri) {
    if (!p || !p->metadata || !repo_uri) {
        error_add("Invalid package download request\n");
        return false;
    }
    // Generate download URI
    debug("Download from repo: %s %s\n", repo_uri, p->name);
    char *uri_val = yaml_get_value(p->metadata, "uri");
    char *uri = str_replace(repo_uri, "$uri", uri_val ? uri_val : "");
    free(uri_val);
    if (!uri) {
        error_add("Failed to construct package download URI\n");
        return false;
    }
    // Download file into cache
    char *destdir = get_value("DESTDIR");
    char *pkgname = build_string("%s-%s-%d", p->name, p->version, p->release);
    const char *base = strrchr(uri, '/');
    base = base ? base + 1 : uri;
    free((char *) p->path);
    p->path = build_string("%s/%s/packages/%s", destdir, STORAGE, base);
    // Fetch package
    bool status = fetch(uri, p->path);
    if (!status) {
        char *msg = build_string("Failed to fetch package: %s\n", uri);
        error_add(msg);
        free(msg);
    } else {
        // Verify package checksum against repository index metadata.
        char *md5 = yaml_get_value(p->metadata, "md5sum");
        if (!md5 || strlen(md5) == 0) {
            free(md5);
            md5 = yaml_get_value(p->metadata, "md5");
        }
        if (md5 && strlen(md5) > 0) {
            char *actual = calculate_md5(p->path);
            if (!actual || !iseq(actual, md5)) {
                char *msg = build_string(_("Package md5sum mismatch: %s\n"), p->name ? p->name : uri);
                error_add(msg);
                free(msg);
                status = false;
            }
            free(actual);
        }
        free(md5);
        if (status) {
            char *sha256 = yaml_get_value(p->metadata, "sha256sum");
            if (!sha256 || strlen(sha256) == 0) {
                free(sha256);
                sha256 = yaml_get_value(p->metadata, "sha256");
            }
            if (sha256 && strlen(sha256) > 0) {
                char *actual = calculate_sha256(p->path);
                if (!actual || !iseq(actual, sha256)) {
                    char *msg = build_string(_("Package sha256sum mismatch: %s\n"), p->name ? p->name : uri);
                    error_add(msg);
                    free(msg);
                    status = false;
                }
                free(actual);
            }
            free(sha256);
        }
        if (!status) {
            unlink(p->path);
        }
    }
    // Cleanup
    free(pkgname);
    free(uri);
    // Return status
    return status;
}

// Function to import built package into quarantine
static bool package_import_from_build(Package *pkg, const char *path) {
    // Get the destination directory from global variables
    char *destdir = variable_get_value(global->variables, "DESTDIR");

    // Copy Rootfs files
    char *rootfs = build_string("%s/%s/quarantine/rootfs", destdir, STORAGE);
    char *output = build_string("%s/output/", path);
    if (!rootfs || !output) {
        free(rootfs);
        free(output);
        return false;
    }
    if (!copy_directory(output, rootfs)) {
        free(rootfs);
        free(output);
        return false;
    }
// Copy metadata, files, links
#define copy_free(A, B)         \
    {                           \
        char *a = A;            \
        char *b = B;            \
        if (!copy_file(a, b)) { \
            free(a);            \
            free(b);            \
            free(rootfs);       \
            free(output);       \
            return false;       \
        };                      \
        free(a);                \
        free(b);                \
    }
    copy_free(build_string("%s/metadata.yaml", path), build_string("%s/../metadata/%s.yaml", rootfs, pkg->name));
    copy_free(build_string("%s/files", path), build_string("%s/../files/%s", rootfs, pkg->name));
    copy_free(build_string("%s/links", path), build_string("%s/../links/%s", rootfs, pkg->name));
    free(rootfs);
    free(output);
    return true;
}

// Function to extract a package
visible bool package_extract(Package *pkg) {
    // Check if the package pointer is NULL
    if (!pkg) {
        warning(_("Invalid package.\n"));
        return false;  // Return false if the package is invalid
    }

    // Check if the package archive is NULL
    if (pkg->archive == NULL) {
        warning(_("Invalid package archive.\n"));
        return false;  // Return false if the archive is invalid
    }
    info(_("Extracting package: %s\n"), pkg->name);

    char *unsafe = yaml_get_value(pkg->metadata, "unsafe");
    bool is_unsafe = unsafe && strcmp(unsafe, "true") == 0;
    free(unsafe);
    if (is_unsafe) {
        warning(_("Package %s is marked as unsafe.\n"), pkg->name);
        if (strcmp(get_value("unsafe"), "true") != 0) {
            char *msg = build_string("Package is marked as unsafe: %s\n", pkg->name ? pkg->name : "");
            error_add(msg);
            free(msg);
            return false;
        }
    }

    // Get the destination directory from global variables
    char *destdir = variable_get_value(global->variables, "DESTDIR");

    // Build the root filesystem path for quarantine
    char *rootfs = build_string("%s/%s/quarantine/rootfs", destdir, STORAGE);
    char *metadata_dir = build_string("%s/../metadata", rootfs);
    char *files_dir = build_string("%s/../files", rootfs);
    char *links_dir = build_string("%s/../links", rootfs);

    // If package is source, build instead of extract
    if (pkg->is_source) {
        // Extract source package to the cache
        char *cache = build_string("%s/cache/%s-%s", get_value("BUILD_DIR"), pkg->name, pkg->version);
        if (!cache) {
            free(rootfs);
            free(metadata_dir);
            free(files_dir);
            free(links_dir);
            return false;
        }
        if (isdir(cache)) {
            remove_all(cache);
        }
        create_dir(cache);
        archive_set_target(pkg->archive, cache);
        archive_extract_all(pkg->archive);
        // Build source package
        char *build = build_binary_from_path(cache);
        free(cache);
        if (build) {
            create_dir(rootfs);
            create_dir(metadata_dir);
            create_dir(files_dir);
            create_dir(links_dir);
            bool ok = package_import_from_build(pkg, build);
            free((void *) build);
            free(rootfs);
            free(metadata_dir);
            free(files_dir);
            free(links_dir);
            return ok;
        } else {
            // build error or invalid package
            free(rootfs);
            free(metadata_dir);
            free(files_dir);
            free(links_dir);
            return false;
        }
    }

    // Build a temporary directory path for extraction
    char *tmpdir = build_string("%s/../tmp/%s", rootfs, pkg->name);
    if (isdir(tmpdir)) {
        remove_all(tmpdir);
    }

    // Create necessary directories for the extraction process
    create_dir(rootfs);
    create_dir(metadata_dir);
    create_dir(files_dir);
    create_dir(links_dir);
    create_dir(tmpdir);

    // Set the target for the archive extraction to the temporary directory
    archive_set_target(pkg->archive, tmpdir);

    // Extract all contents of the package archive
    archive_extract_all(pkg->archive);

    size_t i = 0;                    // Initialize index for file listing
    char **files = listdir(tmpdir);  // List files in the temporary directory
    if (!files) {
        free(tmpdir);
        free(rootfs);
        free(metadata_dir);
        free(files_dir);
        free(links_dir);
        return false;
    }

    // Loop through the files in the temporary directory
    bool found_data = false;
    while (files[i]) {
        // Build the full path for the data file
        char *file = build_string("%s/%s", tmpdir, files[i]);
        // Skip if the current item is not a file
        if (!isfile(file)) {
            free(file);
            i++;
            continue;
        }

        debug("package content: %s\n", files[i]);
        // Check if the file name starts with "data."
        if (startswith(files[i], "data.")) {
            // Calculate the SHA1 hash of the data file
            char *hash = calculate_sha1(file);

            // Get the expected hash from the package metadata
            char *yaml_hash = yaml_get_value(pkg->metadata, "archive-hash");

            // Compare the calculated hash with the expected hash
            if (!hash || !yaml_hash || !iseq(hash, yaml_hash)) {
                warning(_("Package archive hash mismatch: Expected '%s', Received '%s'\n"), yaml_hash ? yaml_hash : "", hash ? hash : "");
                char *msg = build_string("Package archive hash mismatch: expected '%s', received '%s'\n", yaml_hash ? yaml_hash : "", hash ? hash : "");
                error_add(msg);
                free(msg);
                free(hash);
                free(yaml_hash);
                free(file);
                for (size_t k = 0; files[k]; k++) {
                    free(files[k]);
                }
                free(files);
                free(tmpdir);
                free(rootfs);
                free(metadata_dir);
                free(files_dir);
                free(links_dir);
                return false;  // Return false if hashes do not match
            }
            debug("Package archive hash: %s\n", hash);

            // Create a new archive object for the data file
            Archive *data = archive_new();
            if (!data || !archive_load(data, file)) {  // Load the data file into the archive
                char *msg = build_string("Failed to load package data archive: %s\n", file);
                error_add(msg);
                free(msg);
                if (data) {
                    archive_unref(data);
                }
                free(hash);
                free(yaml_hash);
                free(file);
                for (size_t k = 0; files[k]; k++) {
                    free(files[k]);
                }
                free(files);
                free(tmpdir);
                free(rootfs);
                free(metadata_dir);
                free(files_dir);
                free(links_dir);
                return false;
            }

            // Set the target for the data extraction to the root filesystem
            archive_set_target(data, rootfs);
            archive_extract_all(data);  // Extract all contents of the data archive

            free(hash);
            free(yaml_hash);
            archive_unref(data);
            found_data = true;
            free(file);
            break;  // Exit the loop after processing the data file
        }
        free(file);
        i++;  // Move to the next file
    }

    if (!found_data) {
        char *msg = build_string(_("Package data archive not found: %s\n"), tmpdir);
        warning("%s", msg);
        error_add(msg);
        free(msg);
        for (size_t k = 0; files[k]; k++) {
            free(files[k]);
        }
        free(files);
        free(tmpdir);
        free(rootfs);
        free(metadata_dir);
        free(files_dir);
        free(links_dir);
        return false;
    }

    for (size_t k = 0; files[k]; k++) {
        free(files[k]);
    }
    free(files);  // Free the list of files

// Rename and move the metadata, files, and links to their respective directories
#define rename_free(A, B) \
    {                     \
        char *a = A;      \
        char *b = B;      \
        move_file(a, b);  \
        free(a);          \
        free(b);          \
    }
    rename_free(build_string("%s/metadata.yaml", tmpdir), build_string("%s/../metadata/%s.yaml", rootfs, pkg->name));
    rename_free(build_string("%s/files", tmpdir), build_string("%s/../files/%s", rootfs, pkg->name));
    rename_free(build_string("%s/links", tmpdir), build_string("%s/../links/%s", rootfs, pkg->name));

    // Cleanup
    free(tmpdir);
    free(rootfs);
    free(metadata_dir);
    free(files_dir);
    free(links_dir);

    return true;  // Return true if extraction was successful
}

visible bool package_load_from_installed(Package *pkg, const char *name) {
    // build strings
    char *destdir = variable_get_value(global->variables, "DESTDIR");
    char *meta = build_string("%s/%s/metadata/%s.yaml", destdir, STORAGE, name);
    // check metadata exists
    bool is_package = isfile(meta);
    if (!is_package) {
        goto free_package_load_from_installed;
    }
    // set virtual package
    pkg->is_virtual = true;
    // read metadata
    char *manifest = readfile(meta);
    if (!manifest) {
        is_package = false;
        goto free_package_load_from_installed;
    }
    char *ymp_data = yaml_get_area(manifest, "ymp");
    if (!ymp_data) {
        free(manifest);
        is_package = false;
        goto free_package_load_from_installed;
    }
    pkg->metadata = ymp_data;
    // Check if the metadata contains a "source" area
    if (yaml_has_area(pkg->metadata, "source")) {
        pkg->is_source = true;                                    // Mark package as a source package
        char *tmp_meta = yaml_get_area(pkg->metadata, "source");  // Get the "source" area
        free((char *) pkg->metadata);
        pkg->metadata = tmp_meta;
    } else if (yaml_has_area(pkg->metadata, "package")) {
        pkg->is_source = false;                                    // Mark package as a regular package
        char *tmp_meta = yaml_get_area(pkg->metadata, "package");  // Get the "package" area
        free((char *) pkg->metadata);
        pkg->metadata = tmp_meta;
    } else {
        error_add("Metadata is invalid\n");  // Handle invalid metadata
    }
    // load virtual installed package
    package_load_from_metadata(pkg, pkg->metadata, pkg->is_source);
    free(manifest);
free_package_load_from_installed:
    free(meta);
    return is_package;
}

visible bool package_is_installed(Package *pkg) {
    char *destdir = variable_get_value(global->variables, "DESTDIR");
    char *meta = build_string("%s/%s/metadata/%s.yaml", destdir, STORAGE, pkg->name);
    bool is_package = isfile(meta);
    if (is_package) {
        // check update available
        Package *pi = package_new();
        if (!pi) {
            free(meta);
            return false;
        }
        pi->is_virtual = true;
        char *manifest = readfile(meta);
        if (!manifest) {
            package_unref(pi);
            free(meta);
            return false;
        }
        char *ymp_data = yaml_get_area(manifest, "ymp");
        if (!ymp_data) {
            package_unref(pi);
            free(manifest);
            free(meta);
            return false;
        }
        char *data = NULL;
        if (yaml_has_area(ymp_data, "package")) {
            data = yaml_get_area(ymp_data, "package");
        } else if (yaml_has_area(ymp_data, "source")) {
            data = yaml_get_area(ymp_data, "source");
        } else {
            warning(_("Metadata is invalid for package: %s\n"), pkg->name);
            package_unref(pi);
            free(ymp_data);
            free(manifest);
            free(meta);
            return false;
        }
        if (!data) {
            package_unref(pi);
            free(ymp_data);
            free(manifest);
            free(meta);
            return false;
        }
        package_load_from_metadata(pi, data, false);  // load virtual installed package
        debug("%s %s %d == %s %d\n", pkg->name,
              pi->version ? pi->version : "", pi->release,
              pkg->version ? pkg->version : "", pkg->release);
        if (!pkg->version || strlen(pkg->version) == 0) {
            /* Synthetic package with only a name: report installed if present. */
            is_package = true;
        } else {
            is_package = (pi->version && strcmp(pi->version, pkg->version) == 0 &&
                          pi->release == pkg->release);
        }
        // cleanup
        package_unref(pi);
        free(ymp_data);
        free(manifest);
    }
    free(meta);
    return is_package;
}
