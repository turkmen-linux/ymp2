/**
 * @file debian.h
 * @brief Debian (.deb) package operations.
 *
 * Provides helpers to extract, create and convert Debian packages,
 * as well as update and query the Debian package catalog.
 */

#ifndef DEBIAN_H
#define DEBIAN_H

#include <stdbool.h>

/**
 * @brief Extracts a Debian package into the target directory.
 *
 * Unpacks the .deb archive at the given path. The control archive is
 * extracted to a "DEBIAN" subdirectory while the data archive is
 * extracted with original file permissions preserved.
 *
 * @param package The path to the .deb package file.
 * @param target The directory where the package contents are extracted.
 * @return true if the package was successfully extracted, false otherwise.
 *
 * @code
 * if (!deb_extract("/tmp/example_1.0_amd64.deb", "/tmp/example-root")) {
 *     fprintf(stderr, "extract failed\n");
 * }
 * @endcode
 */
bool deb_extract(const char *package, const char *target);

/**
 * @brief Creates a Debian package from a directory tree.
 *
 * Generates data.tar.xz from the directory contents (excluding DEBIAN),
 * generates md5sums, creates control.tar.xz from DEBIAN and wraps both
 * archives in an ar archive named after the source directory.
 *
 * @param path The Debian package directory containing a DEBIAN directory.
 * @param output The directory where the .deb file is written.
 * @return true on success, false otherwise.
 *
 * @code
 * if (!deb_create("/tmp/example-root", "/tmp/out")) {
 *     fprintf(stderr, "failed to create .deb\n");
 * }
 * @endcode
 */
bool deb_create(const char *path, const char *output);

/**
 * @brief Creates YMP package metadata from an extracted Debian package.
 *
 * Reads PATH/DEBIAN/control, translates dependencies through the Debian
 * catalog and writes PATH/metadata.yaml. The DEBIAN directory is removed
 * afterwards.
 *
 * @param path The extracted Debian package root directory.
 * @return true on success, false otherwise.
 */
bool create_debian_metadata(const char *path);

/**
 * @brief Updates the Debian source/binary package catalog.
 *
 * Downloads Sources.gz from the configured mirror, decompresses it and
 * stores the source-to-binary package mapping in the YMP storage.
 *
 * @return true on success, false otherwise.
 */
bool debian_update_catalog(void);

/**
 * @brief Finds the source package name for a Debian binary dependency.
 *
 * @param fname Dependency string, for example "libc6 (>= 2.34)".
 * @return A newly allocated source package name, or an empty string if
 *         it cannot be found. The caller must free the returned string.
 *
 * @code
 * char *source = find_debian_pkgname_from_catalog("libc6 (>= 2.34)");
 * printf("source package: %s\n", source);
 * free(source);
 * @endcode
 */
char *find_debian_pkgname_from_catalog(const char *fname);

/**
 * @brief Converts a Debian package into a YMP package.
 *
 * The resulting package is written next to the input file with the
 * .deb extension replaced by .ymp.
 *
 * @param file The path to the .deb package file.
 * @return true on success, false otherwise.
 *
 * @code
 * if (debian_convert("/tmp/example.deb")) {
 *     printf("converted to example.ymp\n");
 * }
 * @endcode
 */
bool debian_convert(const char *file);

/**
 * @brief Converts a Debian package and returns the output package path.
 *
 * @param file The path to the .deb package file.
 * @return A newly allocated path to the created .ymp package, or NULL on
 *         failure. The caller must free the returned string.
 *
 * @code
 * char *ypkg = debian_convert_package("/tmp/example.deb");
 * if (ypkg) {
 *     printf("created %s\n", ypkg);
 *     free(ypkg);
 * }
 * @endcode
 */
char *debian_convert_package(const char *file);

#endif // DEBIAN_H
