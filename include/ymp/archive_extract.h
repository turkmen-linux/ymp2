#ifndef ARCHIVE_CREATE_H
#define ARCHIVE_CREATE_H

#include <ymp/array.h>

typedef struct archive {
    struct archive *archive;
    char *archive_path;
    char *target_path;
    int add_list_size;
    int aformat;
    int afilter;
    array *a;
} archive;

archive *ymp1_archive_new(void);
void ymp1_archive_create(archive *arch);
void ymp1_archive_unref(archive *arch);
void ymp1_archive_load(archive *arch, char *path);
void ymp1_archive_set_target(archive *arch, char *path);
void ymp1_archive_extract_all(archive *arch);
void ymp1_archive_extract(archive *arch, char *path);
void ymp1_archive_create_archive(archive *arch);
void ymp1_archive_add(archive *arch, char *path);
char *ymp1_archive_readfile(archive *arch, char *path);
char **ymp1_archive_list_files(archive *arch, int *len);
int ymp1_archive_is_archive(archive *arch, char *path);
void ymp1_archive_write(archive *data, const char *outname, const char **filename);
void ymp1_archive_set_type(archive *data, char *form, char *filt);

#define archive_new ymp1_archive_new
#define archive_create ymp1_archive_create
#define archive_unref ymp1_archive_unref
#define archive_load ymp1_archive_load
#define archive_set_target ymp1_archive_set_target
#define archive_extract_all ymp1_archive_extract_all
#define archive_extract ymp1_archive_extract
#define archive_create_archive ymp1_archive_create_archive
#define archive_add ymp1_archive_add
#define archive_readfile ymp1_archive_readfile
#define archive_list_files ymp1_archive_list_files
#define archive_is_archive ymp1_archive_is_archive
#define archive_write ymp1_archive_write
#define archive_set_type ymp1_archive_set_type

#endif
