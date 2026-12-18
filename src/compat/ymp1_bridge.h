#ifndef _YMP1_BRIDGE_H
#define _YMP1_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void ymp1b_init(void);
void ymp1b_parse_args(char **args, int len);
char *ymp1b_get_value(const char *name);
void ymp1b_set_value(const char *name, const char *value, bool readonly);
char **ymp1b_get_variable_names(int *len);
int ymp1b_run_operation(const char *name, char **args);
bool ymp1b_has_error(void);
void ymp1b_error_add(const char *message);
void ymp1b_error(int status);
int ymp1b_run_script(const char *data);
void ymp1b_quarantine_reset(void);
bool ymp1b_quarantine_validate(void);
char *ymp1b_which(const char *cmd);
int ymp1b_run_args(char **args, bool silent);
char *ymp1b_getoutput(const char *command);
int ymp1b_single_instance(void);
void ymp1b_load_plugin(const char *path);
char *ymp1b_readfile(const char *path);
char *ymp1b_read_resource(const char *path);
char *ymp1b_replace(const char *data, const char *from, const char *to);
char *ymp1b_readfile_raw(const char *path);
char *ymp1b_readfile_cached(const char *path);
void ymp1b_file_cache_reset(void);
void ymp1b_writefile(const char *path, const char *data);
void ymp1b_log(int type, const char *message);

/* YAML helpers */
bool ymp1b_yaml_has_area(const char *data, const char *path);
char *ymp1b_yaml_get_area(const char *data, const char *path);
char *ymp1b_yaml_get_value(const char *data, const char *name);
char **ymp1b_yaml_get_array(const char *data, const char *name, int *count);
char **ymp1b_yaml_get_area_list(const char *data, const char *path, int *count);
char **ymp1b_yaml_get_area_names(const char *data, int *count);

/* Archive helpers */
int ymp1b_archive_is_archive(const char *path);
char **ymp1b_archive_list_files(const char *path, int *len);
char *ymp1b_archive_readfile(const char *path, const char *file_path);
int ymp1b_archive_extract_all(const char *path, const char *target);
int ymp1b_archive_extract(const char *path, const char *target, const char *file);
int ymp1b_archive_write(const char *out, const char *form, const char *filt,
                        char **files);

/* File, process and hash helpers */
char **ymp1b_listdir(const char *path, int *len);
char **ymp1b_find(const char *path, int *len);
bool ymp1b_remove_all(const char *path);
bool ymp1b_copy_file(const char *src, const char *dst);
bool ymp1b_move_file(const char *src, const char *dst);
char *ymp1b_sreadlink(const char *path);
char *ymp1b_calculate_hash(int type, const char *path);
int ymp1b_fetch(const char *url, const char *path);
char *ymp1b_trim(const char *data);
bool ymp1b_verify_file(const char *path);
bool ymp1b_gpg_export_file(const char *path);
bool ymp1b_gpg_sign_file(const char *path);
bool ymp1b_gpg_add_key(const char *path, const char *name);
bool ymp1b_verify_elf(const char *path);
void ymp1b_sign_elf(const char *path);
bool ymp1b_deb_extract(const char *file, const char *out);
bool ymp1b_deb_create(const char *path, const char *out);
bool ymp1b_debian_convert(const char *file);
bool ymp1b_debian_update_catalog(void);
char *ymp1b_find_debian_pkgname(const char *fname);
bool ymp1b_create_debian_metadata(const char *path);

/* Build helpers */
char *ymp1b_get_config(const char *section, const char *path);
char *ymp1b_build_dir(void);
bool ymp1b_build_check(const char *ctx);
char *ymp1b_build_get_value_paths(const char *ctx, const char *src_path,
                                  const char *build_path, const char *name);
char **ymp1b_build_get_array_paths(const char *ctx, const char *src_path,
                                   const char *build_path, const char *name,
                                   int *len);
bool ymp1b_build_has_function_paths(const char *ctx, const char *src_path,
                                    const char *build_path,
                                    const char *function);
int ymp1b_build_run_function_paths(const char *ctx, const char *src_path,
                                   const char *build_path,
                                   const char *function);
char *ymp1b_build_metadata_paths(const char *ctx, const char *src_path,
                                 const char *build_path);
char **ymp1b_build_use_flags(const char *ctx, const char *src_path,
                             const char *build_path, int *len);
char *ymp1b_build_buildpath(const char *src_path);
bool ymp1b_builder_fetch_sources(const char *ctx, const char *src_path,
                                 const char *build_path);
bool ymp1b_builder_extract_sources(const char *ctx, const char *build_path);
bool ymp1b_builder_process_binaries_paths(const char *ctx, const char *src_path,
                                          const char *build_path);
bool ymp1b_builder_generate_files(const char *build_path);
bool ymp1b_builder_create_metadata_paths(const char *ctx, const char *src_path,
                                         const char *build_path,
                                         char **package_name);
char *ymp1b_builder_create_source_archive(const char *ctx,
                                         const char *src_path,
                                         const char *build_path,
                                         char **package_name);
char *ymp1b_builder_create_binary_package(const char *build_path);
void ymp1b_legacy_no_src_reset(void);
int ymp1b_builder_check_dependencies(const char *ctx, const char *src_path,
                                     const char *build_path, char **args,
                                     int args_len);

/* Package / repository helpers */
char *ymp1b_storage_file(const char *subdir, const char *name);
char **ymp1b_list_storage(const char *subdir, int *len);
int ymp1b_repo_load(void **repo, const char *name, char **address);
void *ymp1b_repo_new(void);
void ymp1b_repo_free(void *repo);
char *ymp1b_repo_get_package(void *repo, const char *name, bool source);
char **ymp1b_repo_list_packages(void *repo, bool source, int *len);
bool ymp1b_repo_has_package(void *repo, const char *name, bool source);
void *ymp1b_repo_pair_new(void);
void ymp1b_repo_pair_add(void *pair, void *repo);
void ymp1b_repo_pair_free(void *pair);
void *ymp1b_repo_pair_get(void *pair, size_t index);
size_t ymp1b_repo_pair_len(void *pair);
char *ymp1b_repo_uri(void *repo);
char *ymp1b_repo_name(void *repo);
char *ymp1b_find_repo_metadata(const char *name, bool source, bool *found);
char *ymp1b_find_installed_metadata(const char *name, bool *found);
char **ymp1b_list_installed(int *len);
bool ymp1b_package_download(const char *metadata, const char *repo_uri);
bool ymp1b_package_extract(const char *path);
bool ymp1b_package_is_unsafe(const char *metadata);
char *ymp1b_package_uri(const char *metadata);
char *ymp1b_repo_metadata_by_repo_uri(const char *metadata, const char *repo_uri);
char *ymp1b_find_repo_metadata_ex(const char *name, bool source, char **repo_uri, bool *found);
void *ymp1b_load_repo_pair(void);
void *ymp1b_repo_pair_take(void *pair, size_t index);
char **ymp1b_list_available(bool source, int *len);
char **ymp1b_get_upgradable(int *len);
char **ymp1b_resolve_packages(char **names, int names_len, bool reverse, int *len);
char **ymp1b_get_repo_addresses(int *len);
char *ymp1b_create_index_data(const char *fpath);
char *ymp1b_package_archive_metadata(const char *path, char **files, char **links, bool *is_source);
char *ymp1b_package_installed_metadata(const char *name, char **files, char **links, bool *is_source);
bool ymp1b_package_is_installed_name(const char *name);
char *ymp1b_package_download_ex(const char *metadata, const char *repo_uri);
char *ymp1b_build_package_filename(const char *path);
char *ymp1b_build_source_filename(const char *path);
bool ymp1b_ympbuild_check_file(const char *path);
char *ymp1b_build_source_from_path(const char *path);
char *ymp1b_build_binary_from_path(const char *path);
char *ymp1b_create_package(const char *path);

#endif
