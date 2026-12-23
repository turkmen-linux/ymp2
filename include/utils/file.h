#ifndef _file_h
#define _file_h

/**
 * @file file.h
 * @brief Header file for file and directory utilities.
 *
 * This header file contains function declarations for checking file types,
 * creating directories, and obtaining file sizes.
 */

#include <stdint.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <unistd.h>

/**
 * @brief Get the size of a file.
 *
 * @param path The path to the file.
 * @return The size of the file in bytes, or 0 if the file does not exist or an error occurs.
 */
static inline uint64_t filesize(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0) {
        return (uint64_t) st.st_size;
    }
    return 0;
}

/**
 * @brief Check if a given filename is a file.
 *
 * @param filename The name of the file to check.
 * @return true if the file is a file, false otherwise.
 *
 * @code
 * if (isfile("/etc/passwd")) {
 *     printf("File exists\n");
 * }
 * @endcode
 */
static inline bool isfile(const char *filename) {
    if (filename == NULL) {
        return false;
    }
    struct stat st;
    return (stat(filename, &st) == 0) && S_ISREG(st.st_mode);
}

/**
 * @brief Checks if a file or directory exists at the specified path.
 *
 * This function uses the `stat` system call to determine if a file or directory
 * exists at the given path. It returns true if the path exists and false otherwise.
 *
 * @param path representing to check.
 *             The path can be either a file or a directory.
 * @return Returns true (non-zero) if the file or directory exists, 
 *         and false (zero) if it does not exist or an error occurs.
 *
 * @note This function does not differentiate between files and directories;
 *       it simply checks for the existence of the specified path.
 *
 * @code
 * if (isexists("/tmp")) {
 *     printf("/tmp exists\n");
 * }
 * @endcode
 */
static inline bool isexists(const char *path) {
    struct stat path_stat;
    return (stat(path, &path_stat) == 0);
}


/**
 * @brief Check if a given filename is a symbolic link.
 *
 * @param filename The name of the file to check.
 * @return true if the file is a symbolic link, false otherwise.
 */
static inline bool issymlink(const char *filename) {
    if (filename == NULL) {
        return false;
    }
    struct stat st;
    return (lstat(filename, &st) == 0) && S_ISLNK(st.st_mode);
}

/**
 * @brief Check if a given path is a directory.
 *
 * @param path The path to check.
 * @return true if the path is a directory, false otherwise.
 */
bool isdir(const char *path);

/**
 * @brief Create a directory and any necessary parent directories.
 *
 * @param dir The path of the directory to create.
 *
 * @code
 * create_dir("/tmp/foo/bar");
 * // creates /tmp, /tmp/foo, /tmp/foo/bar if needed
 * @endcode
 */
void create_dir(const char *dir);


/**
 * @brief Lists the contents of a directory.
 *
 * This function retrieves the names of all files and subdirectories in the
 * specified directory path.
 *
 * @param path A pointer to a null-terminated string that specifies the path
 *             to the directory to be listed.
 *
 * @return A null-terminated array of strings, where each string is the name
 *         of a file or subdirectory in the specified directory. The caller
 *         is responsible for freeing the memory allocated for the array and
 *         its contents. Returns NULL if the directory cannot be accessed or
 *         if an error occurs.
 */
char** listdir(const char* path);

/**
 * @brief Finds files in a specified directory.
 *
 * This function searches for files in the specified directory path and
 * returns their names. The search criteria can be defined within the
 * implementation of this function.
 *
 * @param path A pointer to a null-terminated string that specifies the path
 *             to the directory in which to search for files.
 *
 * @return A null-terminated array of strings, where each string is the name
 *         of a file found in the specified directory. The caller is responsible
 *         for freeing the memory allocated for the array and its contents.
 *         Returns NULL if the directory cannot be accessed or if an error occurs.
 */
char** find(const char* path);

/**
 * @brief Formats a byte count into a human-readable size string.
 *
 * Writes a human-readable representation of the given byte count into
 * the provided buffer. Sizes are rendered in units of B, KB, MB, or GB
 * depending on their magnitude.
 *
 * @param buf The destination buffer.
 * @param buf_len The size of the destination buffer.
 * @param bytes The number of bytes to format.
 *
 * @code
 * char size[32];
 * format_size(size, sizeof(size), 1536);
 * printf("downloaded %s\n", size); // "1.5KB"
 * @endcode
 */
void format_size(char *buf, size_t buf_len, size_t bytes);

/**
 * @brief Executes a command with arguments and captures its output.
 *
 * This function creates a child process to execute the specified command
 * using the execvp() function. The output of the command is captured and
 * returned as a dynamically allocated string. The caller is responsible for
 * freeing the returned string after use.
 *
 * @param argv An array of command-line arguments, where the first element
 *             is the command to execute, followed by its arguments, and
 *             the last element must be NULL to indicate the end of the array.
 *             Example: {"ls", "-l", NULL}.
 *
 * @param flags Unshare flags
 *
 * @return A pointer to a dynamically allocated string containing the output
 *         of the command. If the command fails to execute or if there is
 *         an error in creating the pipe or forking the process, the function
 *         returns NULL. In case of memory allocation failure, the program
 *         will terminate with an error message.
 *
 * @note The output string is null-terminated. The caller must free the
 *       returned string using free() to avoid memory leaks.
 *
 * @warning This function does not handle commands that require user input
 *          or commands that may block indefinitely.
 *
 * @code
 * char *cmd[] = { "uname", "-m", NULL };
 * char *arch = getoutput_unshare(cmd, 0);
 * if (arch) {
 *     printf("architecture: %s\n", arch);
 *     free(arch);
 * }
 * @endcode
 */
char* getoutput_unshare(char* argv[], int flags);

/**
 * @brief Convenience macro for getoutput_unshare() with no unshare flags.
 * @param A NULL-terminated command argument array.
 */
#define getoutput(A) getoutput_unshare(A, 0)

/**
 * @brief Copies a file from the source path to the destination path.
 *
 * This function attempts to copy the contents of the file specified by
 * the `sourceFile` parameter to the file specified by the `destFile`
 * parameter. If the destination file already exists, it will be overwritten.
 *
 * @param sourceFile The path to the source file to be copied.
 * @param destFile The path to the destination file where the source file
 *                 will be copied.
 *
 * @return true if the file was copied successfully, false otherwise.
 *
 * @note This function does not handle directory copying. It only copies
 *       files. Ensure that the source file exists and is accessible,
 *       and that the destination path is writable.
 *
 * @warning If the destination file already exists, it will be overwritten
 *          without any confirmation.
 *
 * @code
 * if (copy_file("/tmp/foo", "/tmp/bar")) {
 *     printf("Copied successfully\n");
 * }
 * @endcode
 */
bool copy_file(const char *sourceFile, const char *destFile);


/**
 * @brief Copies a directory and its contents from the source path to the destination path.
 *
 * This function recursively copies all files and subdirectories from the directory
 * specified by the `sourceDir` parameter to the directory specified by the `destDir`
 * parameter. If the destination directory already exists, it will be used as the target
 * for the copied contents.
 *
 * @param sourceDir The path to the source directory to be copied.
 * @param destDir The path to the destination directory where the source directory
 *                and its contents will be copied.
 *
 * @return true if the directory and its contents were copied successfully, false otherwise.
 *
 * @note This function will create the destination directory if it does not already exist.
 *       It will copy all files and subdirectories, preserving the directory structure.
 *
 * @warning If the destination directory already exists, its contents will be overwritten
 *          without any confirmation. Ensure that you want to overwrite existing files.
 *
 * @see copy_file() for the function that handles file copying.
 *
 * @code
 * if (!copy_directory("/tmp/source-tree", "/tmp/target-tree")) {
 *     fprintf(stderr, "directory copy failed\n");
 * }
 * @endcode
 */
bool copy_directory(const char *sourceDir, const char *destDir);

/**
 * @brief Moves a file or directory from source to destination.
 *
 * Performs a rename(2) operation; falls back to copy + remove
 * if the paths are on different filesystems.
 *
 * @param src The source path.
 * @param dest The destination path.
 * @return true if the move succeeded, false otherwise.
 *
 * @code
 * if (!move_file("/tmp/package.ymp", "/var/cache/package.ymp")) {
 *     fprintf(stderr, "move failed\n");
 * }
 * @endcode
 */
bool move_file(const char* src, const char* dest);
/**
 * @brief Reads the target of a symbolic link.
 *
 * This function reads the value of a symbolic link specified by the
 * given path and returns it as a dynamically allocated string. The
 * caller is responsible for freeing the allocated memory.
 *
 * @param path The path to the symbolic link.
 * @return A pointer to a dynamically allocated string containing the
 *         target of the symbolic link, or NULL if an error occurs.
 *         In case of an error, errno is set to indicate the error.
 *
 * @note The returned string is null-terminated. If the symbolic link
 *       points to a target that is too long to fit in the allocated
 *       buffer, the function will return the target path truncated
 *       to the buffer size.
 *
 * @warning The caller must free the memory allocated for the returned
 *          string to avoid memory leaks.
 */
char* sreadlink(const char* path);

/**
 * @brief Writes data to a specified file.
 *
 * This function opens a file in write mode and writes the provided data
 * to it. If the file cannot be opened or if there is an error during
 * writing, an error message is printed to stderr.
 *
 * @param path The path to the file where data will be written.
 * @param data The data to be written to the file.
 *
 * @code
 * writefile("/tmp/hello.txt", "Hello, world\n");
 * @endcode
 */
void writefile(const char* path, const char* data);

/**
 * @brief Remove file or directory recursivelly
 *
 * This function remove a file or directory with sub directories.
 * @param path The path of target file or directory
 *
 * @return true if all files or directories successfully removed.
 *
 * @code
 * create_dir("/tmp/ymp-example");
 * writefile("/tmp/ymp-example/data.txt", "hello\n");
 * remove_all("/tmp/ymp-example");
 * @endcode
 */
bool remove_all(const char* path);


/**
 * @brief Checks if a file is an ELF (Executable and Linkable Format) file.
 *
 * This function examines the file specified by the given path to determine
 * whether it is in the ELF format. The ELF format is commonly used for
 * executable files, object code, shared libraries, and core dumps in UNIX-like
 * operating systems.
 *
 * @param path A pointer to a null-terminated string containing the path to
 *             the file to be checked.
 *
 * @return Returns true (non-zero) if the file is an ELF file, otherwise
 *         returns false (zero).
 *
 */
bool is_elf(const char* path);

#endif
