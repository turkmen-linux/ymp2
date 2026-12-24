#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <core/logger.h>
#include <core/operations.h>
#include <core/variable.h>
#include <core/ymp.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <utils/file.h>
#include <utils/string.h>

static Ymp *y;

typedef struct {
    size_t start;
    size_t end;
} Range;

#define swrite(A, B) write(A, B, strlen(B))

#define BUFFER_SIZE 1024 * 1024

static void serve_file(int client_fd, FILE *file, size_t fsize, size_t start,
                       size_t end, bool has_range) {
    char *buffer = calloc(1, BUFFER_SIZE);
    if (!buffer) {
        return;
    }
    // Without a Range header serve the complete file from byte zero.
    size_t to_send = has_range ? (start < fsize ? fsize - start : 0) : fsize;
    if (has_range && to_send > 0 && end >= start && end < fsize) {
        size_t range = end - start + 1;
        if (range < to_send) {
            to_send = range;
        }
    }
    // Use 206 only when a Range header asks for a partial file.
    bool partial = has_range && (start > 0 || end + 1 < fsize);
    const char *status = partial ? "HTTP/1.1 206 Partial Content\n" : "HTTP/1.1 200 OK\n";
    if (swrite(client_fd, status) < 0 ||
        swrite(client_fd, "Content-Type: application/octet-stream\n") < 0 ||
        swrite(client_fd, "Accept-Ranges: bytes\n") < 0) {
        free(buffer);
        return;
    }
    char *msg = build_string("Content-Length: %zu\n\n", to_send);
    if (!msg) {
        free(buffer);
        return;
    }
    if (fcntl(client_fd, F_GETFD) < 0 || swrite(client_fd, msg) < 0) {
        free(msg);
        free(buffer);
        return;
    }
    free(msg);
    if (start > 0 && start < fsize) {
        fseek(file, (long) start, SEEK_SET);
    }
    // Send exactly Content-Length bytes, reaching EOF or the range limit.
    size_t remaining = to_send;
    while (remaining > 0) {
        size_t chunk = remaining > BUFFER_SIZE ? BUFFER_SIZE : remaining;
        size_t bytesRead = fread(buffer, 1, chunk, file);
        if (bytesRead == 0) {
            break;
        }
        if (fcntl(client_fd, F_GETFD) < 0) {
            free(buffer);
            return;
        }
        if (write(client_fd, buffer, bytesRead) < 0) {
            break;
        }
        remaining -= bytesRead;
    }
    free(buffer);
}

// Escape HTML metacharacters before inserting user-controlled names into the
// generated directory listing.
static char *html_escape(const char *text) {
    array *out = array_new();
    if (!out || !text) {
        if (out) {
            array_unref(out);
        }
        return text ? strdup(text) : strdup("");
    }
    for (size_t i = 0; text[i]; i++) {
        const char *rep = NULL;
        switch (text[i]) {
        case '&':
            rep = "&amp;";
            break;
        case '<':
            rep = "&lt;";
            break;
        case '>':
            rep = "&gt;";
            break;
        case '"':
            rep = "&quot;";
            break;
        case '\'':
            rep = "&#39;";
            break;
        default:
            break;
        }
        char one[2] = { text[i], '\0' };
        array_add(out, rep ? rep : one);
    }
    char *ret = array_get_string(out);
    array_unref(out);
    return ret ? ret : strdup("");
}

static void list_directory(int client_fd, const char *dir_path, const char *serve) {
    DIR *dir = opendir(dir_path);
    if (dir == NULL) {
        print(_("Failed to open directory: %s\n"), dir_path);
        return;
    }

    // Send HTTP header
    const char *header = "HTTP/1.1 200 OK\n"
                         "Content-Type: text/html\n\n";
    if (write(client_fd, header, strlen(header)) < 0) {
        closedir(dir);
        return;
    }

    const char *head = "<head>"
                       "<meta charset=\"utf-8\">"
                       "</head>";

    // Start HTML response
    // Escape the displayed directory path to prevent HTML injection.
    char *escaped_dir = html_escape(dir_path + strlen(serve));
    char *msg = build_string("<html>%s<body><h1>Directory Listing for /%s</h1><ul>\n", head, escaped_dir ? escaped_dir : "");
    free(escaped_dir);
    if (!msg) {
        closedir(dir);
        return;
    }
    if (swrite(client_fd, msg) < 0) {
        free(msg);
        closedir(dir);
        return;
    }
    free(msg);

    // Read directory entries
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        const char *em = "&#x1F4C1;";
        char *file_path = build_string("%s/%s", dir_path, entry->d_name);
        char *file_link = build_string("/%s/%s", dir_path + strlen(serve), entry->d_name);
        debug("%s %s\n", serve, file_link);
        if (isfile(file_path)) {
            em = "&#x1F4C4;";
        }
        free(file_path);
        size_t skip = 0;
        if (strlen(file_link) > 2) {
            for (skip = 0; file_link[skip + 1] && file_link[skip] == '/' && file_link[skip + 1] == '/'; skip++) {
            }
        }
        // Escape both the visible name and the href attribute value.
        char *escaped_name = html_escape(entry->d_name);
        char *escaped_link = html_escape(file_link + skip);
        char *msg = build_string("<br>%s<a href=\"%s\">%s</a></li>\n", em,
                                 escaped_link ? escaped_link : "",
                                 escaped_name ? escaped_name : "");
        free(escaped_name);
        free(escaped_link);
        free(file_link);
        if (!msg) {
            closedir(dir);
            return;
        }
        if (swrite(client_fd, msg) < 0) {
            free(msg);
            closedir(dir);
            return;
        }
        free(msg);
    }

    // Close the unordered list and HTML tags
    msg = strdup("</ul></body></html>\n");
    if (!msg) {
        closedir(dir);
        return;
    }
    if (swrite(client_fd, msg) < 0) {
        free(msg);
        closedir(dir);
        return;
    }
    free(msg);

    closedir(dir);
}

// Check the peer address against a comma/space-separated --allow list; a
// literal 0.0.0.0 entry (or *) allows every client.
static bool client_allowed(int client_fd) {
    const char *allow = variable_get_value(y->variables, "allow");
    struct sockaddr_in peer;
    socklen_t len = sizeof(peer);
    if (getpeername(client_fd, (struct sockaddr *) &peer, &len) != 0) {
        return false;
    }
    char ip[INET_ADDRSTRLEN];
    if (!inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof(ip))) {
        return false;
    }
    // With no explicit allow-list, only loopback clients may connect.
    if (!allow || allow[0] == '\0') {
        return peer.sin_addr.s_addr == htonl(INADDR_LOOPBACK);
    }
    char *copy = strdup(allow);
    if (!copy) {
        return false;
    }
    bool allowed = false;
    char *save = NULL;
    for (char *token = strtok_r(copy, ", ;", &save); token;
         token = strtok_r(NULL, ", ;", &save)) {
        if (strcmp(token, ip) == 0 || strcmp(token, "*") == 0 ||
            strcmp(token, "0.0.0.0") == 0) {
            allowed = true;
            break;
        }
    }
    free(copy);
    return allowed;
}

static void *handle_client(void *arg) {
    const char *serve = variable_get_value(y->variables, "source");
    int client_fd = *(int *) arg;
    free(arg);
    if (!client_allowed(client_fd)) {
        const char *denied = "HTTP/1.1 403 Forbidden\n\n";
        int rc = write(client_fd, denied, strlen(denied));
        if (rc < 0) {
            perror("write");
        }
        close(client_fd);
        return NULL;
    }
    char buffer[1024];
    memset(buffer, 0, sizeof(buffer));
    // Read the request from the client
    char *res;
    char *path = strdup("/");
    char *serve_path = realpath(serve, NULL);
    if (!serve_path || !path) {
        free(path);
        free(serve_path);
        close(client_fd);
        return NULL;
    }
    int bytes_read = read(client_fd, buffer, sizeof(buffer) - 1);
    if (bytes_read <= 0) {
        if (bytes_read < 0) {
            print(_("Failed to read from client"));
        }
        free(path);
        free(serve_path);
        close(client_fd);
        return NULL;
    }
    // parse request body
    char **lines = split(buffer, "\n");
    Range r;
    r.start = 0;
    r.end = 0;
    bool has_range = false;
    for (size_t i = 0; lines[i]; i++) {
        debug("fd: %d line: %ld data: %s\n", client_fd, i, lines[i]);
        // fetch get request url
        if (strncmp(lines[i], "GET ", 4) == 0) {
            free(path);
            path = strdup(lines[i] + 4);
            if (!path) {
                break;
            }
            // use first word before space
            for (size_t j = 0; path[j]; j++) {
                if (path[j] == ' ') {
                    path[j] = '\0';
                    break;
                }
            }
        }
        if (strncmp(lines[i], "Range: bytes=", 13) == 0) {
            char *range_str = lines[i] + 13;
            char *dash = strchr(range_str, '-');
            if (dash) {
                has_range = true;
                *dash = '\0';
                r.start = (size_t) strtoul(range_str, NULL, 10);
                if (dash[1]) {
                    r.end = (size_t) strtoul(dash + 1, NULL, 10);
                }
            }
        }
        free(lines[i]);
    }
    free(lines);
    // build requested path
    char *tmp = build_string("%s/%s", serve_path, path);
    free(path);
    // decode url
    path = url_decode(tmp);
    free(tmp);
    // realpath
    tmp = realpath(path, NULL);
    free(path);
    // final
    path = tmp;
    if (path == NULL) {
        res = "HTTP/1.1 404 Not Found\n";
        info("404 not found\n");
        goto write_response;
    }
    // Ensure the resolved request path is the served root or one of its
    // children, preventing traversal outside the served directory.
    size_t serve_len = strlen(serve_path);
    bool inside_serve = (serve_len == 1 && serve_path[0] == '/') ||
                        (strncmp(path, serve_path, serve_len) == 0 &&
                         (path[serve_len] == '\0' || path[serve_len] == '/'));
    if (!inside_serve) {
        res = "HTTP/1.1 403 Forbidden\n\n";
        goto write_response;
    }
    // check path is valid
    info(_("GET: %s\n"), path);
    if (isfile(path)) {
        FILE *file = fopen(path, "rb");
        if (file == NULL) {
            print(_("Failed to open file: %s\n"), path);
        } else {
            size_t fsize = filesize(path);
            serve_file(client_fd, file, fsize, r.start, r.end, has_range);
            fclose(file);
        }
        goto free_handle_client;
    } else if (isdir(path)) {
        list_directory(client_fd, path, serve_path);
        goto free_handle_client;
    }
    res = "HTTP/1.1 200 OK\n"
          "Content-Type: text/plain\n\n"
          "Hello World";
    goto write_response;

write_response:

    if (swrite(client_fd, res) < 0) {
        goto free_handle_client;
    }

free_handle_client:

    // free memory
    free(path);
    free(serve_path);
    close(client_fd);
    return NULL;
}

static int httpd(char **args) {
    // Broken client connections must not terminate the whole server.
    signal(SIGPIPE, SIG_IGN);
    if (strlen(variable_get_value(y->variables, "source")) == 0) {
        variable_set_value(y->variables, "source", "/");
    }
    (void) args;
    int port = 8000;
    const char *server_address = NULL;
    // set port if defined
    if (!iseq(variable_get_value(y->variables, "port"), "")) {
        port = atoi(variable_get_value(y->variables, "port"));
    }
    // set address if defined
    if (!iseq(variable_get_value(y->variables, "address"), "")) {
        server_address = variable_get_value(y->variables, "address");
    }
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        print(_("Error opening socket\n"));
        return 1;
    }
    addr.sin_port = htons(port);
    addr.sin_family = AF_INET;
    if (server_address == NULL) {
        server_address = "127.0.0.1";
    }
    if (inet_pton(AF_INET, server_address, &addr.sin_addr) != 1) {
        fprintf(stderr, "Invalid IPv4 address: %s\n", server_address);
        close(fd);
        return 1;
    }
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &(int){ 1 }, sizeof(int)) < 0) {
        perror("setsockopt(SO_REUSEPORT) failed");
    }
    if (bind(fd, (struct sockaddr *) &addr, sizeof(struct sockaddr_in)) < 0) {
        print(_("Error binding socket\n"));
        close(fd);
        return 1;
    }
    if ((listen(fd, 3)) < 0) {
        print(_("Listen failed...\n"));
        close(fd);
        return 1;
    }
    info(_("Server listening %s:%d\n"), server_address, port);
    while (true) {
        socklen_t len = sizeof(addr);
        int client_fd = accept(fd, (struct sockaddr *) &addr, &len);
        if (client_fd < 0) {
            continue;
        }
        int *pclient = calloc(1, sizeof(int));
        if (!pclient) {
            close(client_fd);
            continue;
        }
        *pclient = client_fd;
        pthread_t th;
        if (pthread_create(&th, NULL, handle_client, pclient) != 0) {
            perror("Failed to create thread");
            close(client_fd);
            free(pclient);
            continue;
        }
        // Detach the client thread so it is reclaimed automatically when done.
        pthread_detach(th);
    }
    return 0;
}

visible void plugin_init(Ymp *ymp) {
    y = ymp;
    Operation op;
    op.name = "httpd";
    op.description = _("simple http server");
    op.call = (callback) httpd;
    op.alias = NULL;
    op.help = help_new();
    help_add_parameter(op.help, "--address", _("serve listen address. (default 127.0.0.1)"));
    help_add_parameter(op.help, "--source", _("serve directory. (default /)"));
    help_add_parameter(op.help, "--port", _("server tcp port (default 8000)"));
    help_add_parameter(op.help, "--allow", _("allowed clients (0.0.0.0 for allow everyone)"));
    op.min_args = 0;
    operation_register(y->manager, op);
}
