#include <config.h>
#include <libgen.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <core/logger.h>
#include <core/ymp.h>
#include <curl/curl.h>
#include <utils/error.h>
#include <utils/fetcher.h>
#include <utils/file.h>
#include <utils/string.h>

typedef struct {
    CURL *curl;
    FILE *fp;
    CURLcode res;
    size_t cur_size;
    size_t total_size;
    FetchProgressCallback progress_cb;
    void *userdata;
    char *url;
} fetcher;

static size_t write_data(const void *ptr, size_t size, size_t nmemb, void *stream) {
    fetcher *f = (fetcher *) stream;
    size_t written = fwrite(ptr, size, nmemb, f->fp);
    // libcurl expects the number of bytes consumed, not the number of items.
    size_t bytes = written * size;
    f->cur_size += bytes;
    return bytes;
}

static int progress_callback(void *clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
    (void) ultotal;
    (void) ulnow;
    fetcher *f = (fetcher *) clientp;
    if (f && f->progress_cb) {
        f->progress_cb(f->url, (size_t) dlnow, (size_t) dltotal, f->userdata);
    }
    return 0;
}

static bool fetch_internal(const char *url, const char *path, FetchProgressCallback cb, void *userdata, bool silent) {
    debug("Fetch: %s -> %s\n", url, path);
    // Reject missing endpoints before creating any download state.
    if (!url || !path) {
        if (!silent) {
            error_add(_("Invalid download source or destination.\n"));
        }
        return false;
    }
    fetcher *fetch = calloc(1, sizeof(fetcher));

    if (!fetch) {
        if (!silent) {
            perror("calloc");
            error_add(_("Failed to allocate download context.\n"));
        }
        return false;
    }

    fetch->progress_cb = cb;
    fetch->userdata = userdata;
    fetch->url = (char *) url;
    fetch->cur_size = 0;
    fetch->total_size = 0;

    CURL *curl = curl_easy_init();
    fetch->curl = curl;
    if (!fetch->curl) {
        if (!silent) {
            error_add(_("Failed to initialize downloader.\n"));
        }
        free(fetch);
        return false;
    }

    char *dir = strdup(path);
    if (!dir) {
        if (!silent) {
            error_add(_("Failed to allocate download path.\n"));
        }
        curl_easy_cleanup(fetch->curl);
        free(fetch);
        return false;
    }
    char *parent = dirname(dir);
    create_dir(parent);
    free(dir);

    /* Download into a temporary file in the target directory and atomically
       replace the target only after a successful transfer. */
    // mkstemp creates a unique temporary file with safe permissions and avoids
    // predictable-name collisions between concurrent downloads.
    char *tmp_path = build_string("%s.tmp.XXXXXX", path);
    if (!tmp_path) {
        if (!silent) {
            error_add(_("Failed to allocate download path.\n"));
        }
        curl_easy_cleanup(fetch->curl);
        free(fetch);
        return false;
    }

    int tmp_fd = mkstemp(tmp_path);
    if (tmp_fd < 0) {
        if (!silent) {
            perror("Failed to open file");
            char *msg = build_string(_("Failed to open file for writing: %s\n"), path);
            error_add(msg);
            free(msg);
        }
        free(tmp_path);
        curl_easy_cleanup(fetch->curl);
        free(fetch);
        return false;
    }
    fetch->fp = fdopen(tmp_fd, "wb");
    if (fetch->fp == NULL) {
        if (!silent) {
            perror("Failed to open file");
            char *msg = build_string(_("Failed to open file for writing: %s\n"), path);
            error_add(msg);
            free(msg);
        }
        // fdopen failed, so the descriptor still has to be closed manually.
        close(tmp_fd);
        unlink(tmp_path);
        free(tmp_path);
        curl_easy_cleanup(fetch->curl);
        free(fetch);
        return false;
    }

    struct curl_slist *chunk = NULL;
    chunk = curl_slist_append(chunk, "Connection: keep-alive");
    chunk = curl_slist_append(chunk, "DNT: 1");
    chunk = curl_slist_append(chunk, "Sec-GPC: 1");
    chunk = curl_slist_append(chunk, "Ymp: \"NE MUTLU TURKUM DIYENE\"");
    curl_easy_setopt(fetch->curl, CURLOPT_HTTPHEADER, chunk);
    char *useragent = build_string("Ymp fetcher/%s", VERSION);
    if (useragent) {
        curl_easy_setopt(fetch->curl, CURLOPT_USERAGENT, useragent);
    }
    curl_easy_setopt(fetch->curl, CURLOPT_URL, url);
    // Treat HTTP 4xx/5xx responses as failures rather than saving error bodies.
    curl_easy_setopt(fetch->curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(fetch->curl, CURLOPT_WRITEFUNCTION, write_data);
    curl_easy_setopt(fetch->curl, CURLOPT_WRITEDATA, fetch);
    curl_easy_setopt(fetch->curl, CURLOPT_FOLLOWLOCATION, 1L);
    // --ignore-ssl is only honored when explicitly requested by the caller.
    if (get_bool("ignore-ssl")) {
        curl_easy_setopt(fetch->curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(fetch->curl, CURLOPT_SSL_VERIFYHOST, 0L);
    }

    if (cb) {
        curl_easy_setopt(fetch->curl, CURLOPT_XFERINFOFUNCTION, progress_callback);
        curl_easy_setopt(fetch->curl, CURLOPT_XFERINFODATA, fetch);
        curl_easy_setopt(fetch->curl, CURLOPT_NOPROGRESS, 0L);
    }

    fetch->res = curl_easy_perform(fetch->curl);
    if (fetch->res != CURLE_OK) {
        if (!silent) {
            print(_("Download failed: %s\n"), curl_easy_strerror(fetch->res));
            char *msg = build_string(_("Download failed: %s\n"), curl_easy_strerror(fetch->res));
            error_add(msg);
            free(msg);
        }
        fclose(fetch->fp);
        unlink(tmp_path);
        curl_slist_free_all(chunk);
        free(useragent);
        curl_easy_cleanup(fetch->curl);
        free(tmp_path);
        free(fetch);
        return false;
    }

    curl_off_t clen = 0;
    curl_easy_getinfo(fetch->curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &clen);
    fetch->total_size = (size_t) clen;
    if (cb) {
        cb(url, fetch->cur_size, fetch->total_size, userdata);
    }

    bool ok = true;
    if (fclose(fetch->fp) != 0) {
        if (!silent) {
            char *msg = build_string(_("Failed to write file: %s\n"), path);
            error_add(msg);
            free(msg);
        }
        ok = false;
    }
    if (ok && rename(tmp_path, path) != 0) {
        if (!silent) {
            char *msg = build_string(_("Failed to finalize download: %s\n"), path);
            error_add(msg);
            free(msg);
        }
        ok = false;
    }
    if (!ok) {
        unlink(tmp_path);
    }
    curl_slist_free_all(chunk);
    free(useragent);
    curl_easy_cleanup(fetch->curl);
    free(tmp_path);
    free(fetch);
    return ok;
}

visible bool fetch_with_progress(const char *url, const char *path, FetchProgressCallback cb, void *userdata) {
    return fetch_internal(url, path, cb, userdata, false);
}

visible bool fetch_optional(const char *url, const char *path) {
    if (!url) {
        return false;
    }
    const char *prefix = "file://";
    size_t prefix_len = strlen(prefix);
    if (strncmp(url, prefix, prefix_len) == 0) {
        const char *local = url + prefix_len;
        if (!isfile(local)) {
            return false;
        }
    }
    return fetch_internal(url, path, NULL, NULL, true);
}
