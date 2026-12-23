#include <stdio.h>
#include <stdlib.h>

#include <utils/hash.h>

// Print SHA1, MD5, SHA256, and SHA512 digests for /etc/os-release.
int main() {
    char *path = "/etc/os-release";

    char *sha1 = calculate_sha1(path);
    printf("SHA1 %s\n", sha1);

    char *md5 = calculate_md5(path);
    printf("MD5 %s\n", md5);

    char *sha256 = calculate_sha256(path);
    printf("SHA256 %s\n", sha256);

    char *sha512 = calculate_sha512(path);
    printf("SHA512 %s\n", sha512);

    free(sha1);
    free(md5);
    free(sha256);
    free(sha512);

    return 0;
}