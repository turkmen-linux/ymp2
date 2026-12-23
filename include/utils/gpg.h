#ifndef GPG_H
#define GPG_H

#include <stdbool.h>

/**
 * @file gpg.h
 * @brief GPG signing, key export/import and signature verification helpers.
 */

/**
 * @brief Sets the GPG recipient identifier.
 *
 * This function assigns the provided recipient identifier to the global
 * variable `gpg_repicent`. This identifier will be used in GPG operations
 * such as signing and encrypting files.
 *
 * @param repicent A pointer to a string containing the recipient identifier.
 *                 This should be a valid identifier recognized by GPG.
 *
 * @note The caller is responsible for ensuring that the memory for the
 *       recipient identifier remains valid for the duration of its use.
 */
void set_gpg_repicent(char* repicent);

/**
 * @brief Signs a file using GPG.
 *
 * This function checks if the specified file exists and then signs it
 * using GPG with the recipient specified in the configuration.
 *
 * @param path The path to the file to be signed.
 * @return true if the file was successfully signed, false otherwise.
 *
 * @code
 * set_gpg_repicent("release@example.org");
 * if (!gpg_sign_file("/tmp/ymp-index.yaml")) {
 *     fprintf(stderr, "signing failed\n");
 * }
 * @endcode
 */
bool gpg_sign_file(const char *path);

/**
 * @brief Exports a GPG public key to a file.
 *
 * This function checks if the specified file exists and then exports
 * the public key of the recipient specified in the configuration to
 * the given path.
 *
 * @param path The path where the public key will be exported.
 * @return true if the key was successfully exported, false otherwise.
 *
 * @code
 * set_gpg_repicent("release@example.org");
 * if (gpg_export_file("/tmp/main.asc")) {
 *     printf("public key exported\n");
 * }
 * @endcode
 */
bool gpg_export_file(const char *path);

/**
 * @brief Imports an armored GPG key into the repository keyring.
 *
 * Copies the ASCII-armored key at `path` into the YMP GPG directory,
 * dearmors it and stores it as `<name>.gpg`.
 *
 * @param path Path to an armored (`.asc`) public key file.
 * @param name Name of the repository key.
 * @return true if the key was imported successfully, false otherwise.
 *
 * @code
 * if (!gpg_add_key("/tmp/main.asc", "main")) {
 *     fprintf(stderr, "failed to import repository key\n");
 * }
 * @endcode
 */
bool gpg_add_key(const char *path, const char *name);

/**
 * @brief Verifies a signed file using GPG.
 *
 * This function checks if the GPG verification is ignored based on
 * the configuration. If not ignored, it verifies the signature of the
 * specified file using the provided keyring.
 *
 * @param path The path to the signed file to be verified.
 * @param keyring The path to the GPG keyring to be used for verification.
 * @return true if the file signature is valid, false otherwise.
 *
 * @code
 * bool ok = verify_file("/tmp/ymp-index.yaml",
 *                       "/var/lib/ymp/gpg/main.gpg");
 * if (!ok) {
 *     fprintf(stderr, "signature verification failed\n");
 * }
 * @endcode
 */
bool verify_file(const char *path, const char* keyring);

#endif
