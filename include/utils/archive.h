#ifndef _archive_h
#define _archive_h

#include <stdbool.h>

#include <utils/array.h>

/** @file archive.h
 * @brief extract or create archives
 */

/**
 * @struct Archive
 * @brief Represents an archive with associated metadata and configuration.
 *
 * This structure holds information related to an archive, including
 * the archive object, paths, and configuration settings for adding
 * files to the archive.
 */
typedef struct {
    struct archive *archive;      /**< Pointer to the archive object. */
    array* errors;               /**< Archive error message array */
    char *archive_path;          /**< Path to the archive file. */
    char *target_path;           /**< Path to the target directory or file. */
    int add_list_size;           /**< Size of the list of files to be added to the archive. */
    int aformat;                 /**< Format of the archive (e.g., zip, tar). */
    int afilter;                 /**< Filter options for the archive (e.g., compression level). */
    bool preserve_perm;          /**< Preserve permission. If false use 755 for files under standard binary/library directories and /etc/sysconf.d, and 644 for others. */
    /** @cond */
    array *a;                    /** Pointer to an array structure containing files to be added. */
    /** @endcond */
} Archive;


/** @brief Archive format identifier for ZIP archives. */
#define zip 0
/** @brief Archive format identifier for tar archives. */
#define tar 1
/** @brief Archive format identifier for 7z/p7zip archives. */
#define p7zip 2
/** @brief Archive format identifier for cpio archives. */
#define cpio 3
/** @brief Archive format identifier for Unix ar archives. */
#define ar 4

/** @brief Compression filter identifier for uncompressed output. */
#define filter_none 0
/** @brief Compression filter identifier for gzip output. */
#define filter_gzip 1
/** @brief Compression filter identifier for xz output. */
#define filter_xz 2

/**
 * @brief Creates a new Archive instance.
 *
 * @return A pointer to the newly created Archive.
 *
 * @code
 * Archive *a = archive_new();
 * archive_load(a, "package.zip");
 * archive_extract_all(a);
 * archive_unref(a);
 * @endcode
 */
Archive* archive_new();

/**
 * @brief Loads an archive from the specified path.
 *
 * @param data Pointer to the Archive instance.
 * @param path Path to the archive file.
 *
 * @return true if archive load success.
 *
 * @code
 * Archive *a = archive_new();
 * if (archive_load(a, "package.tar.gz")) {
 *     archive_set_target(a, "/tmp/output");
 *     archive_extract_all(a);
 * }
 * archive_unref(a);
 * @endcode
 */
bool archive_load(Archive *data, const char* path);

/**
 * @brief Sets the output path for a new archive.
 *
 * Unlike archive_load(), this does not require the path to exist and
 * does not read or validate an existing archive. Use it before
 * archive_add()/archive_create() when writing a new archive.
 *
 * @param data Pointer to the Archive instance.
 * @param path Output archive path.
 */
void archive_set_path(Archive *data, const char* path);

/**
 * @brief Sets the target extraction path for the archive.
 *
 * @param data Pointer to the Archive instance.
 * @param target Path where the archive will be extracted.
 *
 * @code
 * Archive *a = archive_new();
 * archive_load(a, "package.zip");
 * archive_set_target(a, "/output/dir");
 * archive_extract_all(a);
 * archive_unref(a);
 * @endcode
 */
void archive_set_target(Archive *data, const char* target);

/**
 * @brief Checks if the specified path is a valid archive.
 *
 * @param data Pointer to the Archive instance.
 * @param path Path to check.
 * @return true if the path is a valid archive, false otherwise.
 */
bool archive_is_archive(Archive *data, const char *path);

/**
 * @brief Lists the files contained in the archive.
 *
 * @param data Pointer to the Archive instance.
 * @param len Pointer to an integer to store the number of files.
 * @return An array of file names contained in the archive.
 *
 * @code
 * size_t count = 0;
 * char **files = archive_list_files(a, &count);
 * for (size_t i = 0; i < count; i++) {
 *     printf("%s\n", files[i]);
 *     free(files[i]);
 * }
 * free(files);
 * @endcode
 */
char** archive_list_files(Archive *data, size_t* len);

/**
 * @brief Adds a file path to the archive for future writing.
 *
 * @param data Pointer to the Archive instance.
 * @param path Path of the file to add.
 */
void archive_add(Archive *data, const char *path);

/**
 * @brief Creates an archive with the specified files.
 *
 * @param data Pointer to the Archive instance.
 *
 * @code
 * Archive *a = archive_new();
 * archive_set_path(a, "example.tar.gz");
 * archive_set_type(a, "tar", "gzip");
 * archive_add(a, "README.md");
 * archive_create(a);
 * archive_unref(a);
 * @endcode
 */
void archive_create(Archive *data);

/**
 * @brief Reads a file from the archive.
 *
 * @param data Pointer to the Archive instance.
 * @param file_path Path of the file to read from the archive.
 * @return A string containing the file's contents, or NULL on failure.
 *
 * @code
 * char *metadata = archive_readfile(a, "metadata.yaml");
 * if (metadata) {
 *     printf("%s", metadata);
 *     free(metadata);
 * }
 * @endcode
 */
char* archive_readfile(Archive *data, const char *file_path);

/**
 * @brief Sets the type and filter for the archive.
 *
 * @param data Pointer to the Archive instance.
 * @param form The format of the archive (e.g., "zip", "tar").
 * @param filt The filter to apply (e.g., "none", "gzip").
 */
void archive_set_type(Archive *data, const char* form, const char* filt);

/**
 * @brief Writes files to the archive.
 *
 * @param data Pointer to the Archive instance.
 * @param outname Name of the output archive file.
 * @param filename Array of file names to include in the archive.
 *
 * @code
 * Archive *a = archive_new();
 * archive_set_type(a, "tar", "gzip");
 * char *entries[] = { "README.md", "docs/index.md", NULL };
 * archive_write(a, "docs.tar.gz", entries);
 * archive_unref(a);
 * @endcode
 */
void archive_write(const Archive *data, const char *outname, char **filename);

/**
 * @brief Extracts all files from the archive.
 *
 * @param data Pointer to the Archive instance.
 */
void archive_extract_all(Archive *data);

/**
 * @brief Extracts a specific file from the archive.
 *
 * @param data Pointer to the Archive instance.
 * @param path Path of the file to extract.
 */
void archive_extract(Archive *data, const char* path);

/**
 * @brief Releases the resources associated with an Archive.
 *
 * Frees all internal allocations including the libarchive handle,
 * error array, and the Archive struct itself.
 *
 * @param data Pointer to the Archive instance to release.
 */
void archive_unref(Archive *data);
#endif
