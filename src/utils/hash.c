#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>  // For system calls write, read e close

#include <core/logger.h>
#include <openssl/evp.h>
#include <utils/file.h>
#include <utils/hash.h>

#define BUFFER_SIZE 8196
#define OPENSSL_API_COMPAT

// Compute a hex digest (MD5 by default, or SHA1/SHA256/SHA512 based on type)
// for the file at path. Returns an allocated string or NULL on error.
visible char *calculate_hash(int type, const char *path) {
    debug("calculate hash: %d %s\n", type, path);
    unsigned char buffer[BUFFER_SIZE];
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int md_len = 0;
    char hashstring[EVP_MAX_MD_SIZE * 2 + 1] = "";

    // https://pragmaticjoe.gitlab.io/posts/2015-02-09-how-to-generate-a-sha1-hash-in-c
    EVP_MD_CTX *mdctx;
    const EVP_MD *md;
    switch (type) {
    case SHA512:
        md = EVP_sha512();
        break;
    case SHA256:
        md = EVP_sha256();
        break;
    case SHA1:
        md = EVP_sha1();
        break;
    default:
        md = EVP_md5();
        break;
    }
    mdctx = EVP_MD_CTX_create();
    if (!mdctx) {
        return NULL;
    }

    ssize_t byte = 0;

    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        perror("Failed to open file");
        EVP_MD_CTX_destroy(mdctx);
        return NULL;
    }
    if (EVP_DigestInit_ex(mdctx, md, NULL) != 1) {
        EVP_MD_CTX_destroy(mdctx);
        close(fd);
        return NULL;
    }

    while ((byte = read(fd, buffer, sizeof(buffer))) > 0) {
        // Propagate OpenSSL failures instead of hashing incomplete data.
        if (EVP_DigestUpdate(mdctx, buffer, (size_t) byte) != 1) {
            EVP_MD_CTX_destroy(mdctx);
            close(fd);
            return NULL;
        }
        memset(buffer, 0, BUFFER_SIZE);
    }
    if (byte < 0) {
        perror("Failed to read file");
        EVP_MD_CTX_destroy(mdctx);
        close(fd);
        return NULL;
    }

    if (EVP_DigestFinal_ex(mdctx, digest, &md_len) != 1 || md_len > EVP_MAX_MD_SIZE) {
        EVP_MD_CTX_destroy(mdctx);
        close(fd);
        return NULL;
    }
    EVP_MD_CTX_destroy(mdctx);
    close(fd);
    // Note: no global EVP_cleanup() call here; it is thread-unsafe and
    // deprecated, and contexts are released individually above.
    for (unsigned int i = 0; i < md_len; i++) {
        snprintf(&hashstring[i * 2], sizeof(hashstring) - (i * 2), "%02x", (unsigned int) digest[i]);
    }

    return strdup(hashstring);
}
