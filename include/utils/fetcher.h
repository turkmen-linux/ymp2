#ifndef _fetcher_h
#define _fetcher_h
/**
 * @file fetcher.h
 * @brief Header file for the fetch function.
 *
 * This file contains the declaration of the fetch function, which is used
 * to download a file from a specified URL and save it to a local path.
 */

#include <stdbool.h>

/**
 * @brief Callback invoked with download progress information.
 *
 * @param url The URL currently being downloaded.
 * @param downloaded Number of bytes downloaded so far.
 * @param total Total number of bytes expected, or 0 if unknown.
 * @param userdata User data passed to fetch_with_progress().
 */
typedef void (*FetchProgressCallback)(const char* url, size_t downloaded, size_t total, void* userdata);

/**
 * @brief Downloads a file from a URL to a local path with progress callback.
 *
 * @param url The URL to download from.
 * @param path The local file path to save to.
 * @param cb Optional progress callback function, may be NULL.
 * @param userdata User data passed to the progress callback.
 * @return true if the download succeeded, false otherwise.
 *
 * @code
 * // Simple download without progress
 * if (fetch("https://example.com/file.tar.gz", "/tmp/file.tar.gz")) {
 *     printf("Download complete\n");
 * }
 * @endcode
 */
bool fetch_with_progress(const char* url, const char* path, FetchProgressCallback cb, void* userdata);

/**
 * @brief Downloads a file if it is available without reporting errors.
 *
 * This is used for optional resources such as detached signatures. Failures
 * are silent and do not queue an application error.
 *
 * @param url The URL to download from.
 * @param path The local file path to save to.
 * @return true if the download succeeded, false otherwise.
 *
 * @code
 * if (fetch_optional("https://repo.example/index.yaml.asc",
 *                    "/tmp/index.yaml.asc")) {
 *     printf("signature downloaded\n");
 * }
 * @endcode
 */
bool fetch_optional(const char* url, const char* path);

/**
 * @brief Convenience macro for fetch_with_progress() without a callback.
 * @param A URL to download from.
 * @param B Local destination path.
 */
#define fetch(A, B) fetch_with_progress(A, B, NULL, NULL)

/**
 * @brief Convenience macro alias for fetch_optional().
 * @param A URL to download from.
 * @param B Local destination path.
 */
#define fetch_if_available(A, B) fetch_optional(A, B)

#endif

