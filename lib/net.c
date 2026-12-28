#include "net.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "lang.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

#include "paths.h"

#define MAX_REDIRECTS 5
#define MAX_HEADERS 16384 // les en-têtes de la réponse, au plus
#define USER_AGENT "kobo-os/1.0"

static int timeout_ms = 15000;
static char error[256];
static char extra_header[1024]; // net_set_header, avec son retour à la ligne
static void (*progress)(long long done, long long total, void *arg); // net_set_progress
static void *progress_arg;
static int stop; // net_stop

void net_set_progress(void (*callback)(long long done, long long total, void *arg), void *arg) {
    progress = callback;
    progress_arg = arg;
}

void net_stop(void) {
    stop = 1;
}

void net_set_header(const char *header) {
    if (header && header[0]) snprintf(extra_header, sizeof extra_header, "%s\r\n", header);
    else extra_header[0] = 0;
}

const char *net_error(void) {
    return error;
}

void net_set_timeout(int ms) {
    timeout_ms = ms;
}

static void fail(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(error, sizeof error, tr(format), args);
    va_end(args);
}

// ---------------------------------------------------------------------------
// TLS : la configuration commune, préparée une fois (les certificats sont longs à lire)
// ---------------------------------------------------------------------------

static mbedtls_entropy_context entropy;
static mbedtls_ctr_drbg_context random_generator;
static mbedtls_x509_crt authorities;
static mbedtls_ssl_config tls_config;

static int tls_ready(void) {
    static int ready = 0; // 0 : pas encore, 1 : prêt, -1 : impossible
    if (ready) return ready;
    ready = -1;
    if (psa_crypto_init() != PSA_SUCCESS) { // TLS 1.3 passe par PSA
        fail("TLS: cannot initialize");
        return ready;
    }
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&random_generator);
    if (mbedtls_ctr_drbg_seed(&random_generator, mbedtls_entropy_func, &entropy,
                              (const unsigned char *)USER_AGENT, strlen(USER_AGENT)) != 0) {
        fail("TLS: no randomness");
        return ready;
    }
    char path[512];
    path_join(path, sizeof path, "certs", "ca-certificates.crt");
    mbedtls_x509_crt_init(&authorities);
    int result = mbedtls_x509_crt_parse_file(&authorities, path);
    if (result < 0) {
        fail("unreadable certificates: %s", path);
        return ready;
    }
    mbedtls_ssl_config_init(&tls_config);
    mbedtls_ssl_config_defaults(&tls_config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_authmode(&tls_config, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&tls_config, &authorities, NULL);
    mbedtls_ssl_conf_rng(&tls_config, mbedtls_ctr_drbg_random, &random_generator);
    ready = 1;
    return ready;
}

// ---------------------------------------------------------------------------
// Une connexion : une socket, avec ou sans TLS, et un tampon de lecture
// ---------------------------------------------------------------------------

struct connection {
    int fd;
    int tls;
    mbedtls_ssl_context ssl;
    char buffer[16384];
    size_t start, end; // ce qui reste à lire dans buffer
};

// Attend que la socket soit prête (POLLIN ou POLLOUT) : 1 si oui, 0 si le délai est dépassé.
static int wait_socket(int fd, short events) {
    struct pollfd p = {fd, events, 0};
    int result;
    do result = poll(&p, 1, timeout_ms);
    while (result < 0 && errno == EINTR);
    return result > 0;
}

// Pour mbedTLS : envoyer et recevoir sur la socket, avec la limite d'attente.
static int socket_send(void *context, const unsigned char *data, size_t size) {
    int fd = *(int *)context;
    if (!wait_socket(fd, POLLOUT)) return MBEDTLS_ERR_SSL_TIMEOUT;
    ssize_t sent = send(fd, data, size, MSG_NOSIGNAL);
    return sent < 0 ? MBEDTLS_ERR_NET_SEND_FAILED : (int)sent;
}

static int socket_receive(void *context, unsigned char *data, size_t size) {
    int fd = *(int *)context;
    if (!wait_socket(fd, POLLIN)) return MBEDTLS_ERR_SSL_TIMEOUT;
    ssize_t received = recv(fd, data, size, 0);
    return received < 0 ? MBEDTLS_ERR_NET_RECV_FAILED : (int)received;
}

// Ouvre une connexion TCP vers host:port, en au plus timeout_ms. -1 si erreur.
static int tcp_connect(const char *host, const char *port) {
    struct addrinfo hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM}, *addresses;
    int result = getaddrinfo(host, port, &hints, &addresses);
    if (result != 0) {
        fail("%s not found (%s)", host, gai_strerror(result));
        return -1;
    }
    int fd = -1;
    for (struct addrinfo *a = addresses; a; a = a->ai_next) {
        fd = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
        if (fd < 0) continue;
        // Sans bloquer, pour limiter l'attente de la connexion.
        fcntl(fd, F_SETFL, O_NONBLOCK);
        if (connect(fd, a->ai_addr, a->ai_addrlen) == 0) break;
        int status = 0;
        socklen_t length = sizeof status;
        if (errno == EINPROGRESS && wait_socket(fd, POLLOUT) &&
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &status, &length) == 0 && status == 0) {
            break;
        }
        fail("%s does not answer", host);
        close(fd);
        fd = -1;
    }
    freeaddrinfo(addresses);
    return fd;
}

static int connection_open(struct connection *c, int tls, const char *host, const char *port) {
    c->start = c->end = 0;
    c->tls = tls;
    if (tls && tls_ready() < 0) return -1;
    c->fd = tcp_connect(host, port);
    if (c->fd < 0) return -1;
    if (!tls) return 0;
    mbedtls_ssl_init(&c->ssl);
    mbedtls_ssl_setup(&c->ssl, &tls_config);
    mbedtls_ssl_set_hostname(&c->ssl, host); // le nom vérifié dans le certificat
    mbedtls_ssl_set_bio(&c->ssl, &c->fd, socket_send, socket_receive, NULL);
    int result;
    while ((result = mbedtls_ssl_handshake(&c->ssl)) != 0) {
        if (result == MBEDTLS_ERR_SSL_WANT_READ || result == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        uint32_t flags = mbedtls_ssl_get_verify_result(&c->ssl);
        if (result == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && flags) {
            char why[200];
            mbedtls_x509_crt_verify_info(why, sizeof why, "", flags);
            why[strcspn(why, "\n")] = 0;
            fail("certificate refused (%s): %s", host, why);
        } else if (result == MBEDTLS_ERR_SSL_TIMEOUT) {
            fail("timed out (%s)", host);
        } else {
            char why[120];
            mbedtls_strerror(result, why, sizeof why);
            fail("TLS with %s: %s", host, why);
        }
        mbedtls_ssl_free(&c->ssl);
        close(c->fd);
        return -1;
    }
    return 0;
}

static void connection_close(struct connection *c) {
    if (c->tls) {
        mbedtls_ssl_close_notify(&c->ssl);
        mbedtls_ssl_free(&c->ssl);
    }
    close(c->fd);
}

static int connection_write(struct connection *c, const char *data, size_t size) {
    while (size > 0) {
        int sent;
        if (c->tls) {
            sent = mbedtls_ssl_write(&c->ssl, (const unsigned char *)data, size);
            if (sent == MBEDTLS_ERR_SSL_WANT_READ || sent == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        } else {
            sent = socket_send(&c->fd, (const unsigned char *)data, size);
        }
        if (sent <= 0) {
            fail("cannot send");
            return -1;
        }
        data += sent;
        size -= sent;
    }
    return 0;
}

// Remplit le tampon. Rend le nombre d'octets lus, 0 à la fin, -1 si erreur.
static int connection_fill(struct connection *c) {
    int received;
    for (;;) {
        if (c->tls) {
            received = mbedtls_ssl_read(&c->ssl, (unsigned char *)c->buffer, sizeof c->buffer);
            if (received == MBEDTLS_ERR_SSL_WANT_READ || received == MBEDTLS_ERR_SSL_WANT_WRITE ||
                received == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) continue; // TLS 1.3 : un ticket, on continue
            if (received == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) received = 0;
        } else {
            received = socket_receive(&c->fd, (unsigned char *)c->buffer, sizeof c->buffer);
        }
        break;
    }
    if (received < 0) {
        fail(received == MBEDTLS_ERR_SSL_TIMEOUT ? tr("timed out") : tr("cannot read"));
        return -1;
    }
    c->start = 0;
    c->end = received;
    return received;
}

// Lit une ligne (sans \r\n) dans line. 0 si ok, -1 si erreur ou fin.
static int connection_line(struct connection *c, char *line, size_t size) {
    size_t length = 0;
    for (;;) {
        if (c->start == c->end && connection_fill(c) <= 0) return -1;
        char ch = c->buffer[c->start++];
        if (ch == '\n') break;
        if (ch != '\r' && length + 1 < size) line[length++] = ch;
    }
    line[length] = 0;
    return 0;
}

// ---------------------------------------------------------------------------
// Où va le contenu : en mémoire ou dans un fichier
// ---------------------------------------------------------------------------

struct sink {
    char *data;
    size_t size, capacity, max;
    FILE *file;
    long long total; // la taille annoncée (Content-Length), -1 si inconnue
};

// Dit où en est la requête. -1 si le callback l'arrête.
static int report(long long done, long long total) {
    if (progress) progress(done, total, progress_arg);
    if (stop) fail("stopped");
    return stop ? -1 : 0;
}

static int sink_write(struct sink *s, const char *data, size_t size) {
    if (s->size + size > s->max) {
        fail("too big (over %zu bytes)", s->max);
        return -1;
    }
    if (s->file) {
        if (fwrite(data, 1, size, s->file) != size) {
            fail("cannot write");
            return -1;
        }
    } else {
        if (s->size + size + 1 > s->capacity) {
            size_t capacity = s->capacity ? s->capacity : 16384;
            while (capacity < s->size + size + 1) capacity *= 2;
            char *grown = realloc(s->data, capacity);
            if (!grown) {
                fail("out of memory");
                return -1;
            }
            s->data = grown;
            s->capacity = capacity;
        }
        memcpy(s->data + s->size, data, size);
        s->data[s->size + size] = 0;
    }
    s->size += size;
    return s->file ? report((long long)s->size, s->total) : 0;
}

// Recopie jusqu'à count octets de la connexion vers le contenu (count < 0 : jusqu'à la fin).
static int copy_body(struct connection *c, struct sink *s, long long count) {
    while (count != 0) {
        if (c->start == c->end) {
            int received = connection_fill(c);
            if (received < 0) return -1;
            if (received == 0) {
                if (count > 0) {
                    fail("response cut short");
                    return -1;
                }
                return 0;
            }
        }
        size_t available = c->end - c->start;
        size_t take = count >= 0 && (long long)available > count ? (size_t)count : available;
        if (sink_write(s, c->buffer + c->start, take) < 0) return -1;
        c->start += take;
        if (count > 0) count -= take;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// HTTP
// ---------------------------------------------------------------------------

struct url {
    int tls;
    char host[256], port[8], path[2048];
};

static int parse_url(const char *text, struct url *u) {
    const char *rest;
    if (!strncmp(text, "https://", 8)) {
        u->tls = 1;
        rest = text + 8;
        strcpy(u->port, "443");
    } else if (!strncmp(text, "http://", 7)) {
        u->tls = 0;
        rest = text + 7;
        strcpy(u->port, "80");
    } else {
        fail("invalid address: %s", text);
        return -1;
    }
    size_t host_length = strcspn(rest, ":/?#");
    if (host_length == 0 || host_length >= sizeof u->host) {
        fail("invalid address: %s", text);
        return -1;
    }
    memcpy(u->host, rest, host_length);
    u->host[host_length] = 0;
    rest += host_length;
    if (*rest == ':') {
        size_t port_length = strcspn(++rest, "/?#");
        if (port_length == 0 || port_length >= sizeof u->port) {
            fail("invalid port: %s", text);
            return -1;
        }
        memcpy(u->port, rest, port_length);
        u->port[port_length] = 0;
        rest += port_length;
    }
    size_t path_length = strcspn(rest, "#"); // le # reste dans le navigateur
    if (path_length + 2 > sizeof u->path) {
        fail("address too long");
        return -1;
    }
    snprintf(u->path, sizeof u->path, "%s%.*s", *rest == '/' ? "" : "/", (int)path_length, rest);
    return 0;
}

// Ce qu'on envoie : la méthode, des en-têtes en plus (chacun suivi de \r\n) et un contenu.
struct outgoing {
    const char *method;
    const char *headers; // NULL : aucun
    const char *body;    // NULL : aucun
    FILE *file;          // ou un fichier à envoyer, de file_size octets
    long long file_size;
};

static int send_file(struct connection *c, const struct outgoing *out) {
    char data[16384];
    rewind(out->file);
    for (long long sent = 0; sent < out->file_size;) {
        size_t n = fread(data, 1, sizeof data, out->file);
        if (n == 0) {
            fail("cannot read the file");
            return -1;
        }
        if (connection_write(c, data, n) < 0) return -1;
        sent += (long long)n;
        if (report(sent, out->file_size) < 0) return -1;
    }
    return 0;
}

// Une requête, sans suivre les redirections. Rend le code HTTP (location rempli pour une
// redirection), -1 si erreur.
static int request(const struct url *u, const struct outgoing *out, struct sink *s, char *location,
                   size_t location_size) {
    struct connection *c = malloc(sizeof *c);
    if (!c) {
        fail("out of memory");
        return -1;
    }
    if (connection_open(c, u->tls, u->host, u->port) < 0) {
        free(c);
        return -1;
    }
    char head[6144], length_header[64] = "";
    int default_port = !strcmp(u->port, u->tls ? "443" : "80");
    if (out->body) snprintf(length_header, sizeof length_header, "Content-Length: %zu\r\n", strlen(out->body));
    if (out->file) snprintf(length_header, sizeof length_header, "Content-Length: %lld\r\n", out->file_size);
    snprintf(head, sizeof head,
             "%s %s HTTP/1.1\r\nHost: %s%s%s\r\nUser-Agent: " USER_AGENT "\r\nAccept: */*\r\n"
             "Accept-Encoding: identity\r\n%s%s%sConnection: close\r\n\r\n",
             out->method, u->path, u->host, default_port ? "" : ":", default_port ? "" : u->port, extra_header,
             out->headers ? out->headers : "", length_header);
    int status = -1;
    if (connection_write(c, head, strlen(head)) < 0) goto done;
    if (out->body && connection_write(c, out->body, strlen(out->body)) < 0) goto done;
    if (out->file && send_file(c, out) < 0) goto done;

    // La ligne d'état, puis les en-têtes.
    char line[MAX_HEADERS];
    if (connection_line(c, line, sizeof line) < 0 || sscanf(line, "HTTP/%*s %d", &status) != 1) {
        if (!error[0]) fail("unreadable response");
        status = -1;
        goto done;
    }
    long long length = -1;
    int chunked = 0;
    location[0] = 0;
    for (;;) {
        if (connection_line(c, line, sizeof line) < 0) {
            fail("response cut short");
            status = -1;
            goto done;
        }
        if (!line[0]) break;
        char *value = strchr(line, ':');
        if (!value) continue;
        *value++ = 0;
        while (*value == ' ' || *value == '\t') value++;
        if (!strcasecmp(line, "Content-Length")) length = atoll(value);
        else if (!strcasecmp(line, "Transfer-Encoding") && strstr(value, "chunked")) chunked = 1;
        else if (!strcasecmp(line, "Location")) snprintf(location, location_size, "%s", value);
    }
    if (status >= 300 && status < 400 && location[0]) goto done; // le contenu ne sert à rien
    s->total = chunked ? -1 : length;
    // Pas de contenu : la réponse à HEAD, 204 et 304.
    if (!strcmp(out->method, "HEAD") || status == 204 || status == 304) goto done;

    // Le contenu : par morceaux (chunked), d'une longueur donnée, ou jusqu'à la fin.
    if (chunked) {
        for (;;) {
            if (connection_line(c, line, sizeof line) < 0) {
                fail("response cut short");
                status = -1;
                break;
            }
            long long size = strtoll(line, NULL, 16);
            if (size == 0) break;
            if (copy_body(c, s, size) < 0 || connection_line(c, line, sizeof line) < 0) {
                status = -1;
                break;
            }
        }
    } else if (copy_body(c, s, length) < 0) {
        status = -1;
    }
done:
    connection_close(c);
    free(c);
    return status;
}

// Suit les redirections (avec la même méthode). Rend le code HTTP final, -1 si erreur.
static int send_request(const char *address, const struct outgoing *out, struct sink *s) {
    error[0] = 0, stop = 0;
    char current[4608], location[2048];
    snprintf(current, sizeof current, "%s", address);
    for (int redirect = 0; redirect <= MAX_REDIRECTS; redirect++) {
        struct url u;
        if (parse_url(current, &u) < 0) return -1;
        int status = request(&u, out, s, location, sizeof location);
        if (status < 300 || status >= 400 || !location[0]) return status;
        // Une redirection : l'adresse peut être complète, sans protocole (//hôte/…) ou un chemin.
        if (strstr(location, "://")) {
            snprintf(current, sizeof current, "%s", location);
        } else if (!strncmp(location, "//", 2)) {
            snprintf(current, sizeof current, "%s:%s", u.tls ? "https" : "http", location);
        } else if (location[0] == '/') {
            snprintf(current, sizeof current, "%s://%s:%s%s", u.tls ? "https" : "http", u.host, u.port, location);
        } else {
            char *slash = strrchr(u.path, '/');
            slash[1] = 0;
            snprintf(current, sizeof current, "%s://%s:%s%s%s", u.tls ? "https" : "http", u.host, u.port,
                     u.path, location);
        }
        s->size = 0; // rien n'a été gardé, mais on repart de zéro
    }
    fail("too many redirects");
    return -1;
}

static int get(const char *address, struct sink *s) {
    struct outgoing out = {.method = "GET"};
    return send_request(address, &out, s);
}

int net_request(const char *method, const char *url, const char *headers, const char *body, size_t max_size,
                struct net_response *response) {
    struct outgoing out = {.method = method, .headers = headers, .body = body};
    struct sink s = {.max = max_size};
    int status = send_request(url, &out, &s);
    response->status = status;
    response->body = s.data ? s.data : calloc(1, 1);
    response->size = s.size;
    return status < 0 ? -1 : 0;
}

int net_put_file(const char *url, const char *path, struct net_response *response) {
    struct outgoing out = {.method = "PUT", .file = fopen(path, "rb")};
    struct sink s = {.max = 65536};
    int status = -1;
    error[0] = 0;
    if (out.file && fseeko(out.file, 0, SEEK_END) == 0) {
        out.file_size = ftello(out.file);
        status = send_request(url, &out, &s);
    } else {
        fail("cannot read the file");
    }
    if (out.file) fclose(out.file);
    response->status = status;
    response->body = s.data ? s.data : calloc(1, 1);
    response->size = s.size;
    return status < 0 ? -1 : 0;
}

int net_get(const char *url, size_t max_size, struct net_response *response) {
    struct sink s = {.max = max_size};
    int status = get(url, &s);
    response->status = status;
    response->body = s.data ? s.data : calloc(1, 1);
    response->size = s.size;
    return status < 0 ? -1 : 0;
}

void net_free(struct net_response *response) {
    free(response->body);
    response->body = NULL;
    response->size = 0;
}

int net_get_file(const char *url, const char *path, size_t max_size) {
    char partial[4096];
    snprintf(partial, sizeof partial, "%s.partiel", path);
    struct sink s = {.max = max_size, .file = fopen(partial, "wb")};
    if (!s.file) {
        fail("cannot write %s", partial);
        return -1;
    }
    int status = get(url, &s);
    if (fclose(s.file) != 0 && status >= 0) {
        fail("cannot write");
        status = -1;
    }
    if (status == 200 && rename(partial, path) == 0) return status;
    unlink(partial);
    return status;
}
