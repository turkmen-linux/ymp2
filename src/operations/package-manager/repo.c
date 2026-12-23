#include <config.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <data/package.h>
#include <data/repository.h>
#include <utils/archive.h>
#include <utils/color.h>
#include <utils/error.h>
#include <utils/fetcher.h>
#include <utils/file.h>
#include <utils/gpg.h>
#include <utils/hash.h>
#include <utils/jobs.h>
#include <utils/process.h>
#include <utils/string.h>
#include <utils/yaml.h>

static char *repo_uri_for(const char *base, const char *rel);

static bool repo_index_valid(const char *path) {
    char *data = readfile(path);
    if (!data) {
        return false;
    }
    char *area = yaml_get_area(data, "index");
    bool valid = area && strlen(area) > 0;
    free(area);
    free(data);
    return valid;
}

static int repo_update_op(const char *uri, const char *repo_name) {
    char *metadata = repo_uri_for(uri, "ymp-index.yaml");
    char *metadata_gpg = repo_uri_for(uri, "ymp-index.yaml.gpg");
    char *target = build_string("%s/%s/index/%s.yaml", get_value("DESTDIR"), STORAGE, repo_name);
    char *target_gpg = build_string("%s.gpg", target);
    char *keyring = build_string("%s/%s/gpg/%s.gpg", get_value("DESTDIR"), STORAGE, repo_name);
    char *tmp_target = build_string("%s.tmp.%d", target, (int) getpid());
    char *tmp_gpg = build_string("%s.gpg", tmp_target);
    debug("update: %s => %s\n", metadata, target);
    int status = 0;
    bool ignore = get_bool("ignore-gpg");

    if (!metadata || !metadata_gpg || !target || !target_gpg || !keyring ||
        !tmp_target || !tmp_gpg) {
        error_add(_("Failed to allocate repository update path.\n"));
        status = 1;
        goto repo_update_op_free;
    }
    if (!fetch(metadata, tmp_target)) {
        char *msg = build_string(_("Failed to fetch repository index: %s\n"), metadata);
        error_add(msg);
        free(msg);
        status = 1;
        goto repo_update_op_free;
    }
    if (!ignore) {
        if (!fetch(metadata_gpg, tmp_gpg)) {
            char *msg = build_string(_("Failed to fetch repository signature: %s\n"), metadata_gpg);
            error_add(msg);
            free(msg);
            status = 1;
            goto repo_update_op_free;
        }
        if (!verify_file(tmp_target, keyring)) {
            char *msg = build_string(_("GPG verification failed for repository: %s\n"), repo_name);
            error_add(msg);
            free(msg);
            status = 1;
            goto repo_update_op_free;
        }
    }
    if (!repo_index_valid(tmp_target)) {
        error_add(_("Invalid repository index: missing index area.\n"));
        status = 1;
        goto repo_update_op_free;
    }
    if (!move_file(tmp_target, target)) {
        char *msg = build_string(_("Failed to store repository index: %s\n"), target);
        error_add(msg);
        free(msg);
        status = 1;
        goto repo_update_op_free;
    }
    if (!ignore) {
        if (!move_file(tmp_gpg, target_gpg)) {
            char *msg = build_string(_("Failed to store repository signature: %s\n"), target_gpg);
            error_add(msg);
            free(msg);
            status = 1;
            goto repo_update_op_free;
        }
    } else {
        unlink(target_gpg);
    }
repo_update_op_free:
    if (tmp_target && isfile(tmp_target)) {
        unlink(tmp_target);
    }
    if (tmp_gpg && isfile(tmp_gpg)) {
        unlink(tmp_gpg);
    }
    free(target);
    free(target_gpg);
    free(tmp_target);
    free(tmp_gpg);
    free(metadata);
    free(metadata_gpg);
    free(keyring);
    return status;
}

static int repo_update() {
    char *repo_path = build_string("%s/%s/sources.list.d", get_value("DESTDIR"), STORAGE);
    char **repos = listdir(repo_path);
    int status = 0;
    for (size_t r = 0; repos[r]; r++) {
        char *repo_file_path = build_string("%s/%s/sources.list.d/%s", get_value("DESTDIR"), STORAGE, repos[r]);
        if (repos[r][0] == '.' || !isfile(repo_file_path)) {
            free(repos[r]);
            free(repo_file_path);
            continue;
        }
        char *repo_data = readfile(repo_file_path);
        if (repo_data == NULL) {
            char *msg = build_string(_("Failed to read repository file: %s\n"), repo_file_path);
            error_add(msg);
            free(msg);
            free(repo_file_path);
            free(repos[r]);
            continue;
        }
        char *repo_ctx = trim(repo_data);
        char **repo_urls = split(repo_ctx, "\n");
        for (size_t i = 0; repo_urls[i]; i++) {
            if (strlen(repo_urls[i]) > 0) {
                status += repo_update_op(repo_urls[i], repos[r]);
            }
            free(repo_urls[i]);
        }
        // free memory
        free(repo_urls);
        free(repo_file_path);
        free(repo_ctx);
        free(repos[r]);
    }
    // free memory
    free(repo_path);
    free(repos);
    return status;
}

static int repo_add(const char *uri) {
    int status = 0;
    // fetch repo name
    char *name = str_replace(get_value("name"), "/", "-");
    // create sources.list.d if does not exists
    char *sources_path = build_string("%s/%s/sources.list.d/", get_value("DESTDIR"), STORAGE);
    create_dir(sources_path);
    // build file path
    char *repo_path = build_string("%s/%s", sources_path, name);
    FILE *f = fopen(repo_path, "w");
    if (f == NULL) {
        char *msg = build_string(_("Failed to open repository file for writing: %s\n"), repo_path);
        error_add(msg);
        free(msg);
        status = 1;
        goto repo_add_free;
    }
    fprintf(f, "%s\n", uri);
    // free memory
    fclose(f);
repo_add_free:
    free(repo_path);
    free(sources_path);
    free(name);
    return status;
}

typedef struct {
    char *metadata;
    char *sha256;
    char *md5;
    uint64_t size;
    char *uri;
} PkgIndex;

static int repo_index_op(char *file, PkgIndex *i) {
    int status = 0;
    Archive *a = archive_new();
    // Handle archive allocation failure the same as a load failure.
    if (!a || !archive_load(a, file)) {
        if (a) {
            archive_unref(a);
        }
        return 1;
    }
    char *metadata = archive_readfile(a, "metadata.yaml");
    if (!metadata) {
        char *msg = build_string(_("Failed to read package metadata: %s\n"), file);
        error_add(msg);
        free(msg);
        status = 1;
        goto repo_index_op_free;
    }
    if (strncmp(metadata, "ymp:\n", 5) != 0) {
        char *msg = build_string(_("Invalid package metadata: %s\n"), file);
        error_add(msg);
        free(msg);
        free(metadata);
        status = 1;
        goto repo_index_op_free;
    }
    info(_("%s: %s\n"), "Index", file);
    i->md5 = calculate_md5(file);
    i->sha256 = calculate_sha256(file);
    i->metadata = metadata + 5;
    i->size = filesize(file);
repo_index_op_free:
    archive_unref(a);
    return status;
}

static void move_packages(const char *path) {
    char **files = find(path);
    for (size_t i = 0; files[i]; i++) {
        if (!endswith(files[i], ".ymp")) {
            free(files[i]);
            continue;
        }
        debug("%s\n", files[i]);
        // load package
        Package *pkg = package_new();
        bool status = package_load_from_file(pkg, files[i]);
        if (!status) {
            package_unref(pkg);
            free(files[i]);
            continue;
        }
        // build target filename
        char c = pkg->name ? pkg->name[0] : '\0';
        char *arch = NULL;
        if (pkg->is_source) {
            arch = strdup("source");
        } else {
            arch = yaml_get_value(pkg->metadata, "arch");
        }
        // Name and architecture are embedded in a destination path, so reject
        // values containing path separators or special directory entries.
        if (c == '\0' || c == '/' || (arch &&
            (strchr(arch, '/') != NULL || iseq(arch, ".") || iseq(arch, "..")))) {
            error_add(_("Invalid package name or architecture in repository index.\n"));
            free(arch);
            package_unref(pkg);
            free(files[i]);
            continue;
        }
        char *target = build_string("%s/%c/%s/%s_%s_%d_%s.ymp", path, c, pkg->name, pkg->name, pkg->version, pkg->release, arch ? arch : "unknown");
        // create target directory and move file
        char *dir_copy = strdup(target);
        create_dir(dirname(dir_copy));
        free(dir_copy);
        move_file(files[i], target);
        // free memory
        free(target);
        free(arch);
        package_unref(pkg);
        free(files[i]);
    }
    free(files);
}

static int repo_index(const char *path) {
    const char *name = get_value("name");
    if (strlen(name) < 1) {
        error_add(_("Repository name is undefined. Use --name=xxx\n"));
        return 1;
    }
    const char *repicent = get_value("repicent");
    if (!repicent || strlen(repicent) < 1) {
        error_add(_("Failed to set GPG representative.\n"));
        return 1;
    }
    if (!isdir(path)) {
        char *msg = build_string(_("Package directory not found: %s\n"), path);
        error_add(msg);
        free(msg);
        return 1;
    }
    if (get_bool("move")) {
        move_packages(path);
    }
    int status = 0;
    char **files = find(path);
    if (!files) {
        error_add(_("Failed to scan package directory.\n"));
        return 1;
    }
    jobs *j = jobs_new();
    if (!j) {
        for (size_t i = 0; files[i]; i++) {
            free(files[i]);
        }
        free(files);
        error_add(_("Failed to create job manager.\n"));
        return 1;
    }
    size_t len = 0;
    for (len = 0; files[len]; len++) {
    }
    PkgIndex *out = calloc(len + 1, sizeof(PkgIndex));
    if (!out) {
        jobs_unref(j);
        for (size_t i = 0; files[i]; i++) {
            free(files[i]);
        }
        free(files);
        error_add(_("Failed to allocate index entries.\n"));
        return 1;
    }
    // scan all files
    size_t cur = 0;
    for (size_t i = 0; files[i]; i++) {
        // filter non-ymp files
        if (!endswith(files[i], ".ymp")) {
            continue;
        }
        out[cur].uri = files[i] + strlen(path);
        jobs_add(j, (callback) repo_index_op, files[i], &out[cur]);
        cur++;
    }
    jobs_run(j);
    if (j->failed) {
        error_add(_("Failed to index one or more packages.\n"));
        status = 1;
        goto repo_index_free;
    }
    // write index to file
    char index_path[PATH_MAX];
    snprintf(index_path, sizeof(index_path), "%s/ymp-index.yaml", path);
    FILE *f = fopen(index_path, "w");
    if (!f) {
        char *msg = build_string(_("Failed to open repository index for writing: %s\n"), index_path);
        perror("Failed to open file:");
        error_add(msg);
        free(msg);
        status = 1;
        goto repo_index_free;
    }
    fprintf(f, "index:\n");
    fprintf(f, "  name: %s\n", name);
    fprintf(f, "  date: %ld\n", (long) (get_epoch() / 1000000));
    for (size_t i = 0; i < cur; i++) {
        if (out[i].metadata) {
            fprintf(f, "%s", out[i].metadata);
            fprintf(f, "    md5sum: %s\n", out[i].md5);
            fprintf(f, "    sha256sum: %s\n", out[i].sha256);
            fprintf(f, "    size: %ld\n", (long) out[i].size);
            fprintf(f, "    uri: %s\n", out[i].uri);
        }
    }
    fclose(f);
    f = NULL;
    set_gpg_repicent((char *) repicent);
    if (!gpg_sign_file(index_path)) {
        char *msg = build_string(_("Failed to sign repository index: %s\n"), index_path);
        error_add(msg);
        free(msg);
        status = 1;
    }
repo_index_free:
    if (f) {
        fclose(f);
    }
    jobs_unref(j);
    // cleanup memory
    for (size_t i = 0; i < cur; i++) {
        if (out[i].metadata) {
            free(out[i].metadata - 5);
            free(out[i].sha256);
            free(out[i].md5);
        }
    }
    free(out);
    for (size_t i = 0; files[i]; i++) {
        free(files[i]);
    }
    free(files);
    return status;
}

static int repo_del() {
    int status = 0;
    if (strlen(get_value("name")) == 0) {
        error_add(_("Repository name is not defined. Use --name=xxx\n"));
        return 1;
    }
    char *name = str_replace(get_value("name"), "/", "-");
    char *repo_path = build_string("%s/%s/sources.list.d/%s", get_value("DESTDIR"), STORAGE, name);
    if (!isfile(repo_path)) {
        char *msg = build_string(_("Repository not found: %s\n"), name);
        error_add(msg);
        free(msg);
        status = 1;
        goto repo_del_free;
    }
    unlink(repo_path);
repo_del_free:
    free(repo_path);
    free(name);
    return status;
}

static char *repo_uri_for(const char *base, const char *rel) {
    if (!base) {
        return strdup(rel ? rel : "");
    }
    if (strstr(base, "$uri")) {
        return str_replace(base, "$uri", rel ? rel : "");
    }
    const char *suffix = rel ? rel : "";
    while (*suffix == '/') {
        suffix++;
    }
    size_t base_len = strlen(base);
    size_t suffix_len = strlen(suffix);
    char *ret = calloc(base_len + suffix_len + 2, 1);
    if (!ret) {
        return NULL;
    }
    memcpy(ret, base, base_len);
    if (base_len > 0 && base[base_len - 1] != '/') {
        ret[base_len++] = '/';
    }
    memcpy(ret + base_len, suffix, suffix_len);
    return ret;
}

static int repo_list() {
    char *destdir = get_value("DESTDIR");
    char *sources = build_string("%s/%s/sources.list.d", destdir, STORAGE);
    char **entries = listdir(sources);
    for (size_t i = 0; entries && entries[i]; i++) {
        if (entries[i][0] == '.') {
            free(entries[i]);
            continue;
        }
        char *path = build_string("%s/%s", sources, entries[i]);
        if (isdir(path)) {
            free(path);
            free(entries[i]);
            continue;
        }
        print("%s:\n", entries[i]);
        char *data = readfile(path);
        if (data) {
            char **lines = split(data, "\n");
            for (size_t l = 0; lines && lines[l]; l++) {
                char *line = strip(lines[l]);
                if (line && strlen(line) > 0) {
                    print(" - %s\n", line);
                }
                free(line);
                free(lines[l]);
            }
            free(lines);
            free(data);
        }
        free(path);
        free(entries[i]);
    }
    free(entries);
    free(sources);
    char *root_sources = build_string("%s/%s/sources.list", destdir, STORAGE);
    if (isfile(root_sources)) {
        print("sources.list:\n");
        char *data = readfile(root_sources);
        if (data) {
            char **lines = split(data, "\n");
            for (size_t l = 0; lines && lines[l]; l++) {
                char *line = strip(lines[l]);
                if (line && strlen(line) > 0) {
                    print(" - %s\n", line);
                }
                free(line);
                free(lines[l]);
            }
            free(lines);
            free(data);
        }
    }
    free(root_sources);
    return 0;
}

// Validate a repository-relative package URI; leading slashes are ignored but
// empty paths and any ".." component are rejected.
static bool repo_rel_path_is_safe(const char *rel) {
    if (!rel) {
        return false;
    }
    while (*rel == '/') {
        rel++;
    }
    if (*rel == '\0') {
        return false;
    }
    const char *p = rel;
    while (*p) {
        while (*p == '/') {
            p++;
        }
        const char *start = p;
        while (*p && *p != '/') {
            p++;
        }
        if (p - start == 2 && start[0] == '.' && start[1] == '.') {
            return false;
        }
    }
    return true;
}

// Verify a downloaded package against the strongest hash present in its
// metadata. Packages without a recorded hash are accepted for compatibility.
static bool repo_verify_package_file(Package *pkg, const char *path) {
    char *hash = yaml_get_value(pkg->metadata, "sha256sum");
    if (!hash || hash[0] == '\0') {
        free(hash);
        hash = yaml_get_value(pkg->metadata, "sha256");
    }
    if (hash && hash[0] != '\0') {
        char *actual = calculate_sha256(path);
        bool ok = actual && iseq(actual, hash);
        free(actual);
        free(hash);
        return ok;
    }
    free(hash);
    hash = yaml_get_value(pkg->metadata, "md5sum");
    if (!hash || hash[0] == '\0') {
        free(hash);
        hash = yaml_get_value(pkg->metadata, "md5");
    }
    if (hash && hash[0] != '\0') {
        char *actual = calculate_md5(path);
        bool ok = actual && iseq(actual, hash);
        free(actual);
        free(hash);
        return ok;
    }
    free(hash);
    return true;
}

static int repo_mirror(const char *uri) {
    if (!uri || strlen(uri) == 0) {
        error_add(_("Mirror URI is not defined.\n"));
        return 1;
    }
    const char *target = get_value("target");
    if (!target || strlen(target) == 0) {
        target = ".";
    }
    create_dir(target);
    char *index_url = repo_uri_for(uri, "ymp-index.yaml");
    char *index_path = build_string("%s/ymp-index.yaml", target);
    char *sig_url = NULL;
    char *sig_path = NULL;
    char *data = NULL;
    Repository *repo = NULL;
    int status = 0;
    if (!fetch(index_url, index_path)) {
        char *msg = build_string(_("Failed to fetch repository index: %s\n"), index_url);
        error_add(msg);
        free(msg);
        status = 1;
        goto mirror_free;
    }
    sig_url = repo_uri_for(uri, "ymp-index.yaml.gpg");
    sig_path = build_string("%s/ymp-index.yaml.gpg", target);
    if (!fetch_optional(sig_url, sig_path)) {
        unlink(sig_path);
    }
    // If a keyring is configured for this repository, require the downloaded
    // index to have a valid detached signature.
    if (!get_bool("ignore-gpg")) {
        const char *repo_name = get_value("name");
        if (!repo_name || repo_name[0] == '\0') {
            repo_name = "main";
        }
        char *keyring = build_string("%s/%s/gpg/%s.gpg", get_value("DESTDIR"), STORAGE, repo_name);
        if (keyring && isfile(keyring)) {
            if (!isfile(sig_path) || !verify_file(index_path, keyring)) {
                error_add(_("GPG verification failed for mirrored repository.\n"));
                free(keyring);
                status = 1;
                goto mirror_free;
            }
        }
        free(keyring);
    }
    data = readfile(index_path);
    if (!data) {
        error_add(_("Failed to read mirrored repository index.\n"));
        status = 1;
        goto mirror_free;
    }
    char *index_area = yaml_get_area(data, "index");
    if (!index_area || strlen(index_area) == 0) {
        error_add(_("Invalid repository index: missing index area.\n"));
        status = 1;
        free(index_area);
        goto mirror_free;
    }
    free(index_area);
    repo = repository_new();
    if (!repo) {
        error_add(_("Failed to allocate repository.\n"));
        status = 1;
        goto mirror_free;
    }
    repository_load_from_data(repo, data);
    bool mirror_binary = !get_bool("no-package");
    bool mirror_source = !get_bool("no-source");
    for (size_t i = 0; i < repo->package_count; i++) {
        Package *pkg = repo->packages[i];
        if (!pkg || (pkg->is_source ? !mirror_source : !mirror_binary)) {
            continue;
        }
        char *rel = yaml_get_value(pkg->metadata, "uri");
        // Reject URIs that would place downloaded files outside the mirror.
        if (!rel || strlen(rel) == 0 || !repo_rel_path_is_safe(rel)) {
            if (rel && strlen(rel) > 0) {
                error_add(_("Invalid package URI in repository index.\n"));
                status = 1;
            }
            free(rel);
            continue;
        }
        char *remote = repo_uri_for(uri, rel);
        char *local = build_string("%s/%s", target, rel[0] == '/' ? rel + 1 : rel);
        info(_("Mirroring: %s\n"), rel);
        if (!fetch(remote, local)) {
            char *msg = build_string(_("Failed to mirror package: %s\n"), remote);
            error_add(msg);
            free(msg);
            status = 1;
        } else if (!repo_verify_package_file(pkg, local)) {
            // Delete corrupt downloads so they are not served as valid mirror data.
            char *msg = build_string(_("Package hash mismatch: %s\n"), rel);
            error_add(msg);
            free(msg);
            unlink(local);
            status = 1;
        }
        free(remote);
        free(local);
        free(rel);
    }
    repository_unref(repo);
mirror_free:
    free(data);
    free(sig_url);
    free(sig_path);
    free(index_url);
    free(index_path);
    return status;
}

static int repo_add_with_gpg(const char *uri, const char *name) {
    char *key_url = repo_uri_for(uri, "ymp-index.yaml.asc");
    char *safe_name = str_replace(name, "/", "-");
    char *destdir = get_value("DESTDIR");
    char *key_path = build_string("%s/tmp/ymp-%s.asc",
                                  iseq(destdir, "/") ? "" : destdir, safe_name);
    char *parent = strdup(key_path);
    create_dir(dirname(parent));
    free(parent);
    bool status = fetch_optional(key_url, key_path) && gpg_add_key(key_path, safe_name);
    if (!status) {
        char *msg = build_string(_("Failed to add repository GPG key: %s\n"), safe_name);
        error_add(msg);
        free(msg);
    }
    unlink(key_path);
    free(key_path);
    free(safe_name);
    free(key_url);
    return status ? 0 : 1;
}

static int repo_main(void **args) {
    char **vargs = (char **) args;
    const char *mirror_value = get_value("mirror");
    if (get_bool("update")) {
        return repo_update();
    } else if (get_bool("add")) {
        if (!vargs || !vargs[0]) {
            error_add(_("Repository URI is not specified.\n"));
            return 1;
        }
        if (strlen(get_value("name")) == 0) {
            error_add(_("Repository name is not defined. Use --name=xxx\n"));
            return 1;
        }
        int status = repo_add(vargs[0]);
        if (status == 0 && get_bool("with-gpg")) {
            status = repo_add_with_gpg(vargs[0], get_value("name"));
        }
        return status;
    } else if (get_bool("remove")) {
        return repo_del();
    } else if (get_bool("list")) {
        return repo_list();
    } else if (get_bool("mirror") ||
               (mirror_value && strlen(mirror_value) > 0 &&
                !iseq(mirror_value, "false"))) {
        const char *uri = (vargs && vargs[0]) ? vargs[0] : NULL;
        if (!uri && mirror_value && !iseq(mirror_value, "true")) {
            uri = mirror_value;
        }
        int status = repo_mirror(uri);
        if (status == 0 && get_bool("index")) {
            const char *target = get_value("target");
            const char *name = get_value("name");
            if (target && strlen(target) > 0 && name && strlen(name) > 0 &&
                strlen(get_value("repicent")) > 0) {
                status = repo_index(target);
            }
        }
        return status;
    } else if (get_bool("index")) {
        if (!vargs || !vargs[0]) {
            error_add(_("Package path is not specified.\n"));
            return 1;
        }
        return repo_index(vargs[0]);
    }
    return 0;
}

void repo_init(OperationManager *manager) {
    Operation op;
    op.name = "repo";
    op.alias = "repository";
    op.description = _("Repository operations");
    op.min_args = 0;
    op.help = help_new();
    help_add_parameter(op.help, "--update", _("update repository indexes"));
    help_add_parameter(op.help, "--add", _("add a repository URI (requires --name)"));
    help_add_parameter(op.help, "--remove", _("remove a repository (requires --name)"));
    help_add_parameter(op.help, "--list", _("list repository files"));
    help_add_parameter(op.help, "--mirror", _("mirror repository"));
    help_add_parameter(op.help, "--index", _("create repository index from PATH"));
    help_add_parameter(op.help, "--with-gpg", _("fetch and add repository gpg key"));
    help_add_parameter(op.help, "--no-package", _("do not mirror binary packages"));
    help_add_parameter(op.help, "--no-source", _("do not mirror source packages"));
    help_add_parameter(op.help, "--name", _("repository name"));
    help_add_parameter(op.help, "--move", _("reorganize package files while indexing"));
    help_add_parameter(op.help, "--repicent", _("gpg recipient for signing the index"));
    help_add_parameter(op.help, "--target", _("target mirror directory"));
    help_add_string(op.help, _("URI : repository URI for --add or --mirror"));
    help_add_string(op.help, _("PATH : package directory for --index"));
    op.call = (callback) repo_main;
    operation_register(manager, op);
}
