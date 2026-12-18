#ifndef __YMP_H__
#define __YMP_H__

#include <ymp/compat_types.h>
#include <ymp/array.h>
#include <ymp/value.h>
#include <ymp/logger.h>
#include <ymp/error.h>
#include <ymp/jobs.h>
#include <ymp/archive_extract.h>

#ifndef VALA_EXTERN
#define VALA_EXTERN extern
#endif
#ifndef ymp
#define ymp "ymp"
#endif

typedef struct _repository repository;
typedef struct _repositoryClass repositoryClass;
typedef struct _repositoryPrivate repositoryPrivate;
typedef struct _package package;
typedef struct _packageClass packageClass;
typedef struct _packagePrivate packagePrivate;
typedef struct _ympbuild ympbuild;
typedef struct _ympbuildClass ympbuildClass;
typedef struct _ympbuildPrivate ympbuildPrivate;
typedef struct _code_runner_plugin code_runner_plugin;
typedef struct _code_runner_pluginClass code_runner_pluginClass;
typedef struct _code_runner_pluginPrivate code_runner_pluginPrivate;
typedef struct _code_runner code_runner;
typedef struct _code_runnerClass code_runnerClass;
typedef struct _code_runnerPrivate code_runnerPrivate;
typedef struct _yamlfile yamlfile;
typedef struct _yamlfileClass yamlfileClass;
typedef struct _yamlfilePrivate yamlfilePrivate;
typedef struct _build_target build_target;
typedef struct _build_targetClass build_targetClass;
typedef struct _build_targetPrivate build_targetPrivate;
typedef struct _builder builder;
typedef struct _builderClass builderClass;
typedef struct _builderPrivate builderPrivate;

struct _repository {
    GTypeInstance parent_instance;
    volatile int ref_count;
    gchar *name;
    gchar *address;
    repositoryPrivate *priv;
};
struct _repositoryClass {
    GTypeClass parent_class;
    void (*finalize)(repository *self);
};
struct _package {
    GTypeInstance parent_instance;
    volatile int ref_count;
    gchar *name;
    gchar *version;
    gchar **dependencies;
    gint dependencies_length1;
    gint release;
    gboolean is_source;
    gchar *repo_address;
    gchar *target;
    packagePrivate *priv;
};
struct _packageClass {
    GTypeClass parent_class;
    void (*finalize)(package *self);
};
struct _ympbuild {
    GTypeInstance parent_instance;
    volatile int ref_count;
    gchar *ympbuild_srcpath;
    gchar *ympbuild_buildpath;
    ympbuildPrivate *priv;
};
struct _ympbuildClass {
    GTypeClass parent_class;
    void (*finalize)(ympbuild *self);
};
struct _code_runner_plugin {
    GTypeInstance parent_instance;
    volatile int ref_count;
    gchar *name;
    gchar *ctx;
    code_runner_pluginPrivate *priv;
};
struct _code_runner_pluginClass {
    GTypeClass parent_class;
    void (*finalize)(code_runner_plugin *self);
};
struct _code_runner {
    GTypeInstance parent_instance;
    volatile int ref_count;
    code_runnerPrivate *priv;
};
struct _code_runnerClass {
    GTypeClass parent_class;
    void (*finalize)(code_runner *self);
};
struct _yamlfile {
    GTypeInstance parent_instance;
    volatile int ref_count;
    gchar *data;
    yamlfilePrivate *priv;
};
struct _yamlfileClass {
    GTypeClass parent_class;
    void (*finalize)(yamlfile *self);
};
struct _build_target {
    GTypeInstance parent_instance;
    volatile int ref_count;
    gchar *name;
    gchar *suffix;
    gchar *arch;
    builder *builder;
    build_targetPrivate *priv;
};
struct _build_targetClass {
    GTypeClass parent_class;
    void (*finalize)(build_target *self);
};
struct _builder {
    GTypeInstance parent_instance;
    volatile int ref_count;
    ympbuild *ymp_build;
    gchar *output;
    build_target *build_target;
    gchar *output_package_name;
    builderPrivate *priv;
};
struct _builderClass {
    GTypeClass parent_class;
    void (*finalize)(builder *self);
};

/* Configuration and runtime */
gchar *ymp1_get_config(const gchar *section, const gchar *path);
void ymp1_set_destdir(const gchar *rootfs);
void ymp1_set_builddir(const gchar *path);
gchar *ymp1_get_storage(void);
gchar *ymp1_get_configdir(void);
gchar *ymp1_get_destdir(void);
gchar *ymp1_get_build_dir(void);
void ymp1_set_config(const gchar *path);
void ymp1_quarantine_reset(void);
gboolean ymp1_quarantine_validate(void);
void ymp1_quarantine_install(void);

/* GObject-style boilerplate */
#define YMP1_GOBJ_DECLS(name) \
    gpointer ymp1_##name##_ref(gpointer instance); \
    void ymp1_##name##_unref(gpointer instance); \
    GParamSpec *ymp1_param_spec_##name(const gchar *n, const gchar *nick, \
        const gchar *blurb, GType object_type, GParamFlags flags); \
    void ymp1_value_set_##name(GValue *value, gpointer v_object); \
    void ymp1_value_take_##name(GValue *value, gpointer v_object); \
    gpointer ymp1_value_get_##name(const GValue *value); \
    GType ymp1_##name##_get_type(void) G_GNUC_CONST; \
    name *ymp1_##name##_construct(GType object_type);

YMP1_GOBJ_DECLS(repository)
YMP1_GOBJ_DECLS(package)
YMP1_GOBJ_DECLS(ympbuild)
YMP1_GOBJ_DECLS(code_runner_plugin)
YMP1_GOBJ_DECLS(code_runner)
YMP1_GOBJ_DECLS(yamlfile)
YMP1_GOBJ_DECLS(build_target)
YMP1_GOBJ_DECLS(builder)

/* Repository */
void ymp1_repository_load(repository *self, const gchar *repo_name);
repository *ymp1_repository_new(void);
repository **ymp1_get_repos(gint *result_length1);
gboolean ymp1_is_available_package(const gchar *name);
gboolean ymp1_is_available_source(const gchar *name);
gboolean ymp1_is_available_from_repository(const gchar *name);
package *ymp1_get_package_from_repository(const gchar *name);
package *ymp1_get_package(const gchar *name);
package *ymp1_get_source_from_repository(const gchar *name);
package *ymp1_get_from_repository(const gchar *name);
package *ymp1_get_package_from_file(const gchar *path);
gchar **ymp1_get_repo_address(gint *result_length1);
void ymp1_update_repo(void);
gchar **ymp1_list_available_packages(gint *result_length1);
gchar *ymp1_create_index_data(const gchar *fpath);
repository *ymp1_repository_construct(GType object_type);
void ymp1_repository_unref(gpointer instance);

/* Package */
package *ymp1_package_new(void);
package *ymp1_package_construct(GType object_type);
void ymp1_package_load(package *self, const gchar *path);
void ymp1_package_load_from_data(package *self, const gchar *metadata);
void ymp1_package_set_pkgarea(package *self, const gchar *area, gboolean is_src);
void ymp1_package_load_from_archive(package *self, const gchar *path);
gchar **ymp1_package_list_files(package *self, gint *result_length1);
gchar **ymp1_package_list_links(package *self, gint *result_length1);
gchar **ymp1_package_gets(package *self, const gchar *name, gint *result_length1);
gchar *ymp1_package_get(package *self, const gchar *name);
gboolean ymp1_package_is_unsafe(package *self);
gchar *ymp1_package_get_uri(package *self);
void ymp1_package_download(package *self);
void ymp1_package_download_only(package *self);
void ymp1_package_extract(package *self);
void ymp1_package_build(package *self);
gboolean ymp1_package_is_installed(package *self);
gchar **ymp1_list_installed_packages(gint *result_length1);
package *ymp1_get_installed_package(const gchar *name);
gboolean ymp1_is_installed_package(const gchar *name);
gchar **ymp1_get_upgradable_packages(gint *result_length1);
gchar **ymp1_resolve_dependencies(gchar **names, gint names_length1, gint *result_length1);
gchar **ymp1_resolve_reverse_dependencies(gchar **names, gint names_length1, gint *result_length1);

/* ympbuild and builder */
void ymp1_ympbuild_set_ympbuild_srcpath(ympbuild *self, const gchar *path);
void ymp1_ympbuild_set_ympbuild_buildpath(ympbuild *self, const gchar *path);
gchar *ymp1_ympbuild_get_ympbuild_value(ympbuild *self, const gchar *variable);
gchar **ymp1_ympbuild_get_ympbuild_array(ympbuild *self, const gchar *variable, gint *result_length1);
gboolean ymp1_ympbuild_ympbuild_has_function(ympbuild *self, const gchar *function);
gboolean ymp1_ympbuild_ympbuild_check(ympbuild *self);
gint ymp1_ympbuild_run_ympbuild_function(ympbuild *self, const gchar *function);
void ymp1_ympbuild_ymp_process_binaries(ympbuild *self);
gchar *ymp1_ympbuild_get_ympbuild_metadata(ympbuild *self);
ympbuild *ymp1_ympbuild_new(void);
ympbuild *ymp1_ympbuild_construct(GType object_type);
void ymp1_add_build_target(build_target *bt);
build_target *ymp1_build_target_new(void);
build_target *ymp1_build_target_construct(GType object_type);
builder *ymp1_builder_new(void);
builder *ymp1_builder_construct(GType object_type);
gint ymp1_builder_build_single(builder *self, const gchar *path);
gboolean ymp1_builder_check_build_dependencies(builder *self, gchar **args, gint args_length1);
gboolean ymp1_builder_set_build_target(builder *self, const gchar *src_path);
gboolean ymp1_builder_fetch_package_sources(builder *self);
gboolean ymp1_builder_extract_package_sources(builder *self);
gboolean ymp1_builder_build_package(builder *self);

/* Code runner and yamlfile */
void ymp1_code_runner_load(code_runner *self, const gchar *file);
gint ymp1_code_runner_run(code_runner *self);
code_runner *ymp1_code_runner_new(void);
code_runner *ymp1_code_runner_construct(GType object_type);
void ymp1_add_code_runner_plugin(code_runner_plugin *plug);
code_runner_plugin *ymp1_code_runner_plugin_new(void);
code_runner_plugin *ymp1_code_runner_plugin_construct(GType object_type);
void ymp1_yamlfile_load(yamlfile *self, const gchar *path);
gchar *ymp1_yamlfile_get(yamlfile *self, const gchar *path);
gboolean ymp1_yamlfile_has_area(yamlfile *self, const gchar *fdata, const gchar *path);
gchar **ymp1_yamlfile_get_area_list(yamlfile *self, const gchar *fdata, const gchar *path, gint *result_length1);
gchar **ymp1_yamlfile_get_area_names(yamlfile *self, const gchar *fdata, gint *result_length1);
gchar *ymp1_yamlfile_get_value(yamlfile *self, const gchar *data, const gchar *name);
gchar **ymp1_yamlfile_get_array(yamlfile *self, const gchar *data, const gchar *name, gint *result_length1);
gchar *ymp1_yamlfile_get_area(yamlfile *self, const gchar *data, const gchar *path);
yamlfile *ymp1_yamlfile_new(void);
yamlfile *ymp1_yamlfile_construct(GType object_type);

/* Entry points and process state */
void ymp1_ymp_init(gchar **args, gint args_length1);
gint ymp1_clean_main(gchar **args, gint args_length1);
gint ymp1_exec_main(gchar **args, gint args_length1);
gchar *ymp1_get_ld_path(const gchar *dep);
gint ymp1_help_main(gchar **args, gint args_length1);
void ymp1_write_version(void);
gint ymp1_ymp_run(void);
void ymp1_add_process(const gchar *type, gchar **args, gint args_length1);
void ymp1_add_script(const gchar *data);
void ymp1_backup_process(void);
void ymp1_restore_process(void);
void ymp1_clear_process(void);

/* General utilities */
void ymp1_tty_size_init(void);
gint ymp1_get_tty_width(void);
gint ymp1_get_tty_height(void);
gchar *ymp1_which(const gchar *cmd);
void ymp1_switch_user(const gchar *username);
gint ymp1_get_uid_by_user(const gchar *username);
gboolean ymp1_is_root(void);
gint ymp1_sandbox(const gchar *type, gchar **args, gint args_length1);
extern gboolean ymp1_sandbox_network;
extern gchar *ymp1_sandbox_shared;
extern gchar *ymp1_sandbox_tmpfs;
extern gchar *ymp1_sandbox_rootfs;
extern gint ymp1_sandbox_uid;
extern gint ymp1_sandbox_gid;
void ymp1_skeleton_daemon(void);
guint64 ymp1_filesize(const gchar *path);
void ymp1_fs_sync(void);
void ymp1_create_dir(const gchar *path);
gchar *ymp1_readfile_raw(const gchar *path);
void ymp1_writefile(const gchar *path, const gchar *ctx);
gboolean ymp1_isdir(const gchar *path);
void ymp1_cd(const gchar *path);
gboolean ymp1_isfile(const gchar *path);
gboolean ymp1_issymlink(const gchar *path);
gchar *ymp1_get_content_type(const gchar *path);
void ymp1_block_sigint(void);
void ymp1_unblock_sigint(void);
void ymp1_single_instance(void);
gint ymp1_run(const gchar *command);
glong ymp1_get_epoch(void);
void ymp1_freeze(void);
gint ymp1_run_args(gchar **args, gint args_length1);
gint ymp1_run_args_silent(gchar **args, gint args_length1);
gint ymp1_run_silent(const gchar *command);
gchar *ymp1_getoutput(const gchar *command);
gboolean ymp1_fetch(const gchar *url, const gchar *path);
gchar *ymp1_fetch_string(const gchar *url);
gchar *ymp1_url_encode(const gchar *url);
gchar *ymp1_url_decode(const gchar *url);
gchar *ymp1_run_printf(gchar *format, ...);
void ymp1_csort(gchar **arr, gint arr_length1);
gchar *ymp1_trim(const gchar *data);
gint ymp1_count_tab(const gchar *data);
gchar *ymp1_join(const gchar *f, gchar **array, gint array_length1);
gboolean ymp1_startswith(const gchar *data, const gchar *f);
gboolean ymp1_endswith(const gchar *data, const gchar *f);
void ymp1_print_fn(const gchar *message, gboolean new_line, gboolean err);
gchar *ymp1_colorize(const gchar *msg, gint color);
void ymp1_brainfuck(const gchar *code, gint size);
void ymp1_load_plugin(const gchar *path);
gboolean ymp1_is_oem_available(void);
gboolean ymp1_usr_is_merged(void);
gint ymp1_fork(void);

/* Debian, GPG, string and file helpers */
gint ymp1_deb_extract(const gchar *debfile, const gchar *output);
gint ymp1_deb_create(const gchar *fpath, const gchar *output);
gint ymp1_debian_convert(const gchar *file);
gint ymp1_debian_update_catalog(void);
gchar *ymp1_find_debian_pkgname_from_catalog(const gchar *fname);
void ymp1_create_debian_metadata(const gchar *path);
gint ymp1_start_httpd(void);
void ymp1_sign_file(const gchar *path);
void ymp1_gpg_export_file(const gchar *path);
gboolean ymp1_verify_file(const gchar *path);
void ymp1_add_gpg_key(const gchar *path, const gchar *name);
void ymp1_sign_elf(const gchar *path);
gboolean ymp1_verify_elf(const gchar *path);
gint *ymp1_sindex(const gchar *f, gchar **array, gint array_length1, gint *result_length1);
gchar **ymp1_ssplit(const gchar *data, const gchar *f, gint *result_length1);
gchar *ymp1_sbasename(const gchar *path);
gchar *ymp1_sdirname(const gchar *path);
gchar **ymp1_uniq(gchar **array, gint array_length1, gint *result_length1);
gchar *ymp1_readfile_byte(const gchar *path, guint64 n);
gchar *ymp1_readfile(const gchar *path);
gchar *ymp1_readfile_cached(const gchar *path);
void ymp1_file_cache_reset(void);
gchar *ymp1_safedir(const gchar *dir);
gint ymp1_remove(const gchar *path);
gint ymp1_rmdir(const gchar *path);
gint ymp1_remove_dir(const gchar *path);
gint ymp1_remove_file(const gchar *path);
gint ymp1_remove_all(const gchar *path);
void ymp1_move_file(const gchar *src, const gchar *desc);
void ymp1_copy_file(const gchar *src, const gchar *desc);
gchar **ymp1_listdir(const gchar *path, gint *result_length1);
gboolean ymp1_iself(const gchar *path);
gboolean ymp1_is64bit(const gchar *path);
gboolean ymp1_isexists(const gchar *path);
gchar *ymp1_srealpath(const gchar *path);
gchar *ymp1_p_realpath(const gchar *path);
gchar **ymp1_find(const gchar *path, gint *result_length1);
gchar *ymp1_calculate_sha1sum(const gchar *path);
gchar *ymp1_calculate_sha256sum(const gchar *path);
gchar *ymp1_calculate_md5sum(const gchar *path);
gchar *ymp1_sreadlink(const gchar *path);
gboolean ymp1_is_empty_dir(const gchar *path);
gchar *ymp1_calculate_checksum(const gchar *path, GChecksumType type);
gboolean ymp1_yesno(const gchar *message);
void ymp1_print_array(gchar **array, gint array_length1);
void ymp1_shitcat(const gchar *data);
void ymp1_print_with_amogus(const gchar *data);

#define get_config ymp1_get_config
#define set_destdir ymp1_set_destdir
#define set_builddir ymp1_set_builddir
#define get_storage ymp1_get_storage
#define get_configdir ymp1_get_configdir
#define get_destdir ymp1_get_destdir
#define get_build_dir ymp1_get_build_dir
#define set_config ymp1_set_config
#define quarantine_reset ymp1_quarantine_reset
#define quarantine_validate ymp1_quarantine_validate
#define quarantine_install ymp1_quarantine_install

#define repository_ref ymp1_repository_ref
#define repository_unref ymp1_repository_unref
#define repository_load ymp1_repository_load
#define repository_new ymp1_repository_new
#define repository_construct ymp1_repository_construct
#define repository_get_type ymp1_repository_get_type
#define param_spec_repository ymp1_param_spec_repository
#define value_set_repository ymp1_value_set_repository
#define value_take_repository ymp1_value_take_repository
#define value_get_repository ymp1_value_get_repository
#define get_repos ymp1_get_repos
#define is_available_package ymp1_is_available_package
#define is_available_source ymp1_is_available_source
#define is_available_from_repository ymp1_is_available_from_repository
#define get_package_from_repository ymp1_get_package_from_repository
#define get_package ymp1_get_package
#define get_source_from_repository ymp1_get_source_from_repository
#define get_from_repository ymp1_get_from_repository
#define get_package_from_file ymp1_get_package_from_file
#define get_repo_address ymp1_get_repo_address
#define update_repo ymp1_update_repo
#define list_available_packages ymp1_list_available_packages
#define create_index_data ymp1_create_index_data

#define package_ref ymp1_package_ref
#define package_unref ymp1_package_unref
#define package_load ymp1_package_load
#define package_load_from_data ymp1_package_load_from_data
#define package_set_pkgarea ymp1_package_set_pkgarea
#define package_load_from_archive ymp1_package_load_from_archive
#define package_list_files ymp1_package_list_files
#define package_list_links ymp1_package_list_links
#define package_gets ymp1_package_gets
#define package_get ymp1_package_get
#define package_is_unsafe ymp1_package_is_unsafe
#define package_get_uri ymp1_package_get_uri
#define package_download ymp1_package_download
#define package_download_only ymp1_package_download_only
#define package_extract ymp1_package_extract
#define package_build ymp1_package_build
#define package_is_installed ymp1_package_is_installed
#define package_new ymp1_package_new
#define package_construct ymp1_package_construct
#define package_get_type ymp1_package_get_type
#define param_spec_package ymp1_param_spec_package
#define value_set_package ymp1_value_set_package
#define value_take_package ymp1_value_take_package
#define value_get_package ymp1_value_get_package
#define list_installed_packages ymp1_list_installed_packages
#define get_installed_package ymp1_get_installed_package
#define is_installed_package ymp1_is_installed_package
#define get_upgradable_packages ymp1_get_upgradable_packages
#define resolve_dependencies ymp1_resolve_dependencies
#define resolve_reverse_dependencies ymp1_resolve_reverse_dependencies

#define ympbuild_ref ymp1_ympbuild_ref
#define ympbuild_unref ymp1_ympbuild_unref
#define ympbuild_set_ympbuild_srcpath ymp1_ympbuild_set_ympbuild_srcpath
#define ympbuild_set_ympbuild_buildpath ymp1_ympbuild_set_ympbuild_buildpath
#define ympbuild_get_ympbuild_value ymp1_ympbuild_get_ympbuild_value
#define ympbuild_get_ympbuild_array ymp1_ympbuild_get_ympbuild_array
#define ympbuild_ympbuild_has_function ymp1_ympbuild_ympbuild_has_function
#define ympbuild_ympbuild_check ymp1_ympbuild_ympbuild_check
#define ympbuild_run_ympbuild_function ymp1_ympbuild_run_ympbuild_function
#define ympbuild_ymp_process_binaries ymp1_ympbuild_ymp_process_binaries
#define ympbuild_get_ympbuild_metadata ymp1_ympbuild_get_ympbuild_metadata
#define ympbuild_new ymp1_ympbuild_new
#define ympbuild_construct ymp1_ympbuild_construct
#define ympbuild_get_type ymp1_ympbuild_get_type
#define param_spec_ympbuild ymp1_param_spec_ympbuild
#define value_set_ympbuild ymp1_value_set_ympbuild
#define value_take_ympbuild ymp1_value_take_ympbuild
#define value_get_ympbuild ymp1_value_get_ympbuild
#define code_runner_plugin_new ymp1_code_runner_plugin_new
#define code_runner_plugin_construct ymp1_code_runner_plugin_construct
#define code_runner_plugin_ref ymp1_code_runner_plugin_ref
#define code_runner_plugin_unref ymp1_code_runner_plugin_unref
#define code_runner_plugin_get_type ymp1_code_runner_plugin_get_type
#define param_spec_code_runner_plugin ymp1_param_spec_code_runner_plugin
#define value_set_code_runner_plugin ymp1_value_set_code_runner_plugin
#define value_take_code_runner_plugin ymp1_value_take_code_runner_plugin
#define value_get_code_runner_plugin ymp1_value_get_code_runner_plugin
#define code_runner_load ymp1_code_runner_load
#define code_runner_run ymp1_code_runner_run
#define code_runner_new ymp1_code_runner_new
#define code_runner_construct ymp1_code_runner_construct
#define code_runner_ref ymp1_code_runner_ref
#define code_runner_unref ymp1_code_runner_unref
#define code_runner_get_type ymp1_code_runner_get_type
#define param_spec_code_runner ymp1_param_spec_code_runner
#define value_set_code_runner ymp1_value_set_code_runner
#define value_take_code_runner ymp1_value_take_code_runner
#define value_get_code_runner ymp1_value_get_code_runner
#define add_code_runner_plugin ymp1_add_code_runner_plugin

#define ymp_init ymp1_ymp_init
#define clean_main ymp1_clean_main
#define exec_main ymp1_exec_main
#define get_ld_path ymp1_get_ld_path
#define help_main ymp1_help_main
#define write_version ymp1_write_version
#define ymp_run ymp1_ymp_run
#define add_process ymp1_add_process
#define add_script ymp1_add_script
#define backup_process ymp1_backup_process
#define restore_process ymp1_restore_process
#define clear_process ymp1_clear_process
#define tty_size_init ymp1_tty_size_init
#define get_tty_width ymp1_get_tty_width
#define get_tty_height ymp1_get_tty_height
#define which ymp1_which
#define switch_user ymp1_switch_user
#define get_uid_by_user ymp1_get_uid_by_user
#define is_root ymp1_is_root
#define sandbox ymp1_sandbox
#define sandbox_network ymp1_sandbox_network
#define sandbox_shared ymp1_sandbox_shared
#define sandbox_tmpfs ymp1_sandbox_tmpfs
#define sandbox_rootfs ymp1_sandbox_rootfs
#define sandbox_uid ymp1_sandbox_uid
#define sandbox_gid ymp1_sandbox_gid
#define skeleton_daemon ymp1_skeleton_daemon
#define filesize ymp1_filesize
#define fs_sync ymp1_fs_sync
#define create_dir ymp1_create_dir
#define readfile_raw ymp1_readfile_raw
#define writefile ymp1_writefile
#define isdir ymp1_isdir
#define cd ymp1_cd
#define isfile ymp1_isfile
#define issymlink ymp1_issymlink
#define get_content_type ymp1_get_content_type
#define block_sigint ymp1_block_sigint
#define unblock_sigint ymp1_unblock_sigint
#define single_instance ymp1_single_instance
#define run ymp1_run
#define get_epoch ymp1_get_epoch
#define freeze ymp1_freeze
#define run_args ymp1_run_args
#define run_args_silent ymp1_run_args_silent
#define run_silent ymp1_run_silent
#define getoutput ymp1_getoutput
#define fetch ymp1_fetch
#define fetch_string ymp1_fetch_string
#define url_encode ymp1_url_encode
#define url_decode ymp1_url_decode
#define run_printf ymp1_run_printf
#define csort ymp1_csort
#define trim ymp1_trim
#define count_tab ymp1_count_tab
#define join ymp1_join
#define startswith ymp1_startswith
#define endswith ymp1_endswith
#define print_fn ymp1_print_fn
#define colorize ymp1_colorize
#define brainfuck ymp1_brainfuck
#define load_plugin ymp1_load_plugin
#define is_oem_available ymp1_is_oem_available
#define usr_is_merged ymp1_usr_is_merged
#define fork ymp1_fork

#define deb_extract ymp1_deb_extract
#define deb_create ymp1_deb_create
#define debian_convert ymp1_debian_convert
#define debian_update_catalog ymp1_debian_update_catalog
#define find_debian_pkgname_from_catalog ymp1_find_debian_pkgname_from_catalog
#define create_debian_metadata ymp1_create_debian_metadata
#define start_httpd ymp1_start_httpd
#define sign_file ymp1_sign_file
#define gpg_export_file ymp1_gpg_export_file
#define verify_file ymp1_verify_file
#define add_gpg_key ymp1_add_gpg_key
#define sign_elf ymp1_sign_elf
#define verify_elf ymp1_verify_elf
#define sindex ymp1_sindex
#define ssplit ymp1_ssplit
#define sbasename ymp1_sbasename
#define sdirname ymp1_sdirname
#define uniq ymp1_uniq
#define readfile_byte ymp1_readfile_byte
#define readfile ymp1_readfile
#define readfile_cached ymp1_readfile_cached
#define file_cache_reset ymp1_file_cache_reset
#define safedir ymp1_safedir
#define remove ymp1_remove
#define rmdir ymp1_rmdir
#define remove_dir ymp1_remove_dir
#define remove_file ymp1_remove_file
#define remove_all ymp1_remove_all
#define move_file ymp1_move_file
#define copy_file ymp1_copy_file
#define listdir ymp1_listdir
#define iself ymp1_iself
#define is64bit ymp1_is64bit
#define isexists ymp1_isexists
#define srealpath ymp1_srealpath
#define p_realpath ymp1_p_realpath
#define find ymp1_find
#define calculate_sha1sum ymp1_calculate_sha1sum
#define calculate_sha256sum ymp1_calculate_sha256sum
#define calculate_md5sum ymp1_calculate_md5sum
#define sreadlink ymp1_sreadlink
#define is_empty_dir ymp1_is_empty_dir
#define calculate_checksum ymp1_calculate_checksum

#define yamlfile_ref ymp1_yamlfile_ref
#define yamlfile_unref ymp1_yamlfile_unref
#define yamlfile_load ymp1_yamlfile_load
#define yamlfile_get ymp1_yamlfile_get
#define yamlfile_has_area ymp1_yamlfile_has_area
#define yamlfile_get_area_list ymp1_yamlfile_get_area_list
#define yamlfile_get_area_names ymp1_yamlfile_get_area_names
#define yamlfile_get_value ymp1_yamlfile_get_value
#define yamlfile_get_array ymp1_yamlfile_get_array
#define yamlfile_get_area ymp1_yamlfile_get_area
#define yamlfile_new ymp1_yamlfile_new
#define yamlfile_construct ymp1_yamlfile_construct
#define yamlfile_get_type ymp1_yamlfile_get_type
#define param_spec_yamlfile ymp1_param_spec_yamlfile
#define value_set_yamlfile ymp1_value_set_yamlfile
#define value_take_yamlfile ymp1_value_take_yamlfile
#define value_get_yamlfile ymp1_value_get_yamlfile

#define build_target_new ymp1_build_target_new
#define build_target_construct ymp1_build_target_construct
#define build_target_ref ymp1_build_target_ref
#define build_target_unref ymp1_build_target_unref
#define build_target_get_type ymp1_build_target_get_type
#define param_spec_build_target ymp1_param_spec_build_target
#define value_set_build_target ymp1_value_set_build_target
#define value_take_build_target ymp1_value_take_build_target
#define value_get_build_target ymp1_value_get_build_target
#define add_build_target ymp1_add_build_target
#define builder_new ymp1_builder_new
#define builder_construct ymp1_builder_construct
#define builder_ref ymp1_builder_ref
#define builder_unref ymp1_builder_unref
#define builder_get_type ymp1_builder_get_type
#define param_spec_builder ymp1_param_spec_builder
#define value_set_builder ymp1_value_set_builder
#define value_take_builder ymp1_value_take_builder
#define value_get_builder ymp1_value_get_builder
#define builder_build_single ymp1_builder_build_single
#define builder_check_build_dependencies ymp1_builder_check_build_dependencies
#define builder_set_build_target ymp1_builder_set_build_target
#define builder_fetch_package_sources ymp1_builder_fetch_package_sources
#define builder_extract_package_sources ymp1_builder_extract_package_sources
#define builder_build_package ymp1_builder_build_package

#define yesno ymp1_yesno
#define print_array ymp1_print_array
#define shitcat ymp1_shitcat
#define print_with_amogus ymp1_print_with_amogus

#endif

