// Google Drive : les fichiers que l'utilisateur a choisis, et eux seuls (la permission « drive.file »).
//   L'écran montre un QR code vers la liseuse (http://<adresse>/<mot>), qui renvoie le téléphone chez Google : on s'y
//   connecte et on y choisit ses fichiers, en une fois. Google renvoie à https://inkcat.app/drive/ (il refuse une
//   adresse locale), et cette page rend la réponse à la liseuse : http://<adresse>/google?code=…&state=….
//   La liseuse échange le code contre un jeton, gardé dans drives.json. Rien ne passe par un serveur à nous, et le
//   code seul ne sert à rien : il faut aussi « verifier », qui ne quitte la liseuse que vers Google (PKCE).
//   Choisir d'autres fichiers : la même chose ; ils s'ajoutent aux premiers.
//
// GOOGLE_ID et GOOGLE_SECRET viennent de ~/.config/kobo-os/google.mk (voir le Makefile) ; sans eux, Google Drive
// n'est pas proposé. Pour un essai sans Google : INKCAT_GOOGLE=http://127.0.0.1:9000 (un faux Google).

#define _GNU_SOURCE // timegm, strptime
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "cJSON.h"
#include "files.h"
#include "json_file.h"
#include "lang.h"
#include "mbedtls/base64.h"
#include "mbedtls/sha256.h"
#include "net.h"
#include "sleep.h"
#include "ui.h"
#include "wifi.h"

#ifndef GOOGLE_ID
#define GOOGLE_ID ""
#define GOOGLE_SECRET ""
#endif
#define REDIRECT "https%%3A%%2F%%2Finkcat.app%%2Fdrive%%2F" // dans un format de printf
#define FORM "Content-Type: application/x-www-form-urlencoded\r\n"
#define MAX_JSON (8 << 20)
#define AWAKE_S 600 // pas de veille pendant qu'on choisit sur le téléphone (10 minutes au plus)

int google_lost; // la dernière erreur : l'accès n'est plus valable, il faut se reconnecter

static const char *fake(void) {
    return getenv("INKCAT_GOOGLE");
}

int google_available(void) {
    return GOOGLE_ID[0] || fake();
}

// L'adresse d'un service de Google (ou du faux).
static char *service(char *out, size_t size, const char *host, const char *path) {
    if (fake()) snprintf(out, size, "%s%s", fake(), path);
    else snprintf(out, size, "https://%s%s", host, path);
    return out;
}

// ---------------------------------------------------------------------------
// Les jetons
// ---------------------------------------------------------------------------

static char access_token[2048], access_for[GOOGLE_TOKEN]; // le jeton d'une heure, et celui qui l'a donné
static time_t access_until;

// POST au service des jetons ; la réponse dans json (à libérer), NULL si erreur (dite dans dav_error).
static cJSON *ask_token(const char *body) {
    char url[300];
    struct net_response r;
    cJSON *json = NULL;
    google_lost = 0;
    net_set_header(NULL);
    if (net_request("POST", service(url, sizeof url, "oauth2.googleapis.com", "/token"), FORM, body, 1 << 16, &r) < 0) {
        snprintf(dav_error, sizeof dav_error, tr("No connection: %s"), net_error());
    } else {
        json = cJSON_Parse(r.body);
        if (r.status != 200 || !json_text(json, "access_token")[0]) {
            printf("google : jeton refusé, %d %s\n", r.status, json_text(json, "error"));
            fflush(stdout);
            google_lost = !strcmp(json_text(json, "error"), "invalid_grant");
            if (google_lost) snprintf(dav_error, sizeof dav_error, "%s", tr("Google Drive is no longer connected"));
            else snprintf(dav_error, sizeof dav_error, tr("The server answered %d"), r.status);
            cJSON_Delete(json);
            json = NULL;
        }
    }
    net_free(&r);
    return json;
}

static void keep_access(const cJSON *json, const char *refresh) {
    const cJSON *seconds = cJSON_GetObjectItemCaseSensitive(json, "expires_in");
    snprintf(access_token, sizeof access_token, "%s", json_text(json, "access_token"));
    snprintf(access_for, sizeof access_for, "%s", refresh);
    access_until = time(NULL) + (cJSON_IsNumber(seconds) ? seconds->valueint : 3600) - 120;
}

int google_auth(const struct drive *d) {
    time_t now = time(NULL);
    // L'heure peut reculer (réglée par Internet) : un jeton « valable » plus d'une heure est redemandé.
    if (!access_token[0] || strcmp(access_for, d->token) || now >= access_until || access_until - now > 3600) {
        char body[GOOGLE_TOKEN + 500];
        snprintf(body, sizeof body, "client_id=%s&client_secret=%s&grant_type=refresh_token&refresh_token=%s", GOOGLE_ID,
                 GOOGLE_SECRET, d->token);
        cJSON *json = ask_token(body);
        if (!json) return -1;
        keep_access(json, d->token);
        cJSON_Delete(json);
    }
    char header[sizeof access_token + 40];
    snprintf(header, sizeof header, "Authorization: Bearer %s", access_token);
    net_set_header(header);
    return 0;
}

// ---------------------------------------------------------------------------
// La liste
// ---------------------------------------------------------------------------

// Un nom de Drive peut tout contenir : sans /, ni point au début, il devient un nom de fichier.
static void file_name(const char *in, char *out, size_t size) {
    size_t n = 0;
    while (*in == '.' || *in == ' ') in++;
    for (; *in && n + 1 < size; in++) out[n++] = (unsigned char)*in < 32 || strchr("/\\:*?\"<>|", *in) ? '_' : *in;
    while (n > 0 && ((unsigned char)in[0] & 0xC0) == 0x80 && ((unsigned char)out[n - 1] & 0x80)) { // coupé dans une lettre
        n--;
        if (((unsigned char)out[n] & 0xC0) == 0xC0) break;
    }
    out[n] = 0;
}

static void add_file(const cJSON *file, struct items *out) {
    const char *id = json_text(file, "id"), *type = json_text(file, "mimeType");
    // Un document Google (Docs, Sheets…) ou un dossier : pas de fichier à télécharger.
    if (!id[0] || !strncmp(type, "application/vnd.google-apps.", 28)) return;
    char name[256], path[600];
    file_name(json_text(file, "name"), name, sizeof name);
    struct item *it = name[0] ? items_add(out) : NULL;
    if (!it) return;
    snprintf(it->name, sizeof it->name, "%s", name);
    snprintf(path, sizeof path, "/drive/v3/files/%.400s?alt=media", id);
    service(it->url, sizeof it->url, "www.googleapis.com", path);
    it->size = atoll(json_text(file, "size"));
    it->kind = kind_of(name);
    struct tm tm = {0};
    if (strptime(json_text(file, "modifiedTime"), "%Y-%m-%dT%H:%M:%S", &tm)) it->mtime = (long)timegm(&tm);
}

int google_list(const struct drive *d, struct items *out) {
    char next[1500] = "";
    dav_error[0] = 0;
    do {
        char path[2000], url[2100];
        snprintf(path, sizeof path, "/drive/v3/files?q=trashed%%3Dfalse&pageSize=1000"
                 "&fields=nextPageToken%%2Cfiles(id%%2Cname%%2Csize%%2CmodifiedTime%%2CmimeType)%s%s",
                 next[0] ? "&pageToken=" : "", next);
        struct net_response r;
        if (google_auth(d) < 0) return -1;
        int result = net_get(service(url, sizeof url, "www.googleapis.com", path), MAX_JSON, &r);
        net_set_header(NULL);
        next[0] = 0;
        if (result < 0) {
            snprintf(dav_error, sizeof dav_error, tr("No connection: %s"), net_error());
        } else if (r.status != 200) {
            snprintf(dav_error, sizeof dav_error, tr("The server answered %d"), r.status);
            if (r.status == 401) access_token[0] = 0; // le prochain essai en demande un neuf
            result = -1;
        } else {
            cJSON *json = cJSON_Parse(r.body);
            const cJSON *file;
            cJSON_ArrayForEach(file, cJSON_GetObjectItemCaseSensitive(json, "files")) add_file(file, out);
            url_encode(json_text(json, "nextPageToken"), next, sizeof next);
            cJSON_Delete(json);
        }
        net_free(&r);
        if (result < 0) return -1;
    } while (next[0]);
    return 0;
}

// ---------------------------------------------------------------------------
// La liseuse répond au téléphone
// ---------------------------------------------------------------------------

static struct {
    pthread_t thread;
    pthread_mutex_t lock;
    int listen_fd, port;
    volatile int stop;
    char word[7];       // le chemin du QR code
    char state[24];     // rendu par Google : la réponse est bien à notre demande
    char verifier[48], challenge[48];
    char address[32];   // de la liseuse, "" sans wifi
    char code[600];     // la réponse (encore encodée), sous lock ; "" : pas encore
    int refused;        // annulé chez Google, sous lock
} link_ = {.lock = PTHREAD_MUTEX_INITIALIZER};

static int random_bytes(unsigned char *out, size_t size) {
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    ssize_t n = fd < 0 ? -1 : read(fd, out, size);
    if (fd >= 0) close(fd);
    return n == (ssize_t)size ? 0 : -1;
}

// En base64 pour une adresse : - et _, sans = à la fin.
static void base64_url(const unsigned char *in, size_t length, char *out, size_t size) {
    size_t n = 0;
    if (mbedtls_base64_encode((unsigned char *)out, size, &n, in, length) != 0) n = 0;
    while (n > 0 && out[n - 1] == '=') n--;
    out[n] = 0;
    for (char *c = out; *c; c++) *c = *c == '+' ? '-' : *c == '/' ? '_' : *c;
}

static int new_secrets(void) {
    unsigned char bytes[32], hash[32];
    static const char letters[] = "abcdefghjkmnpqrstuvwxyz23456789"; // sans i, l, o, 0, 1
    if (random_bytes(bytes, 32) < 0) return -1;
    base64_url(bytes, 32, link_.verifier, sizeof link_.verifier);
    if (mbedtls_sha256((const unsigned char *)link_.verifier, strlen(link_.verifier), hash, 0) != 0) return -1;
    base64_url(hash, 32, link_.challenge, sizeof link_.challenge);
    if (random_bytes(bytes, 22) < 0) return -1;
    base64_url(bytes, 15, link_.state, sizeof link_.state);
    for (int i = 0; i < 6; i++) link_.word[i] = letters[bytes[16 + i] % (sizeof letters - 1)];
    link_.word[6] = 0;
    return 0;
}

static void answer(int fd, const char *status, const char *header, const char *title, const char *text) {
    char body[900], out[2600];
    snprintf(body, sizeof body,
             "<!doctype html><html lang=\"%s\"><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width\">"
             "<title>Inkcat</title><body style=\"font:20px/1.5 sans-serif;margin:15vh auto;max-width:22em;padding:0 1em;"
             "text-align:center\"><h1>%s</h1><p>%s</p>", lang_french() ? "fr" : "en", title, text);
    int n = snprintf(out, sizeof out, "HTTP/1.1 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %zu\r\n"
                     "Cache-Control: no-store\r\n%sConnection: close\r\n\r\n%s", status, strlen(body), header, body);
    for (char *p = out; n > 0;) {
        ssize_t sent = send(fd, p, (size_t)n, MSG_NOSIGNAL);
        if (sent <= 0) return;
        p += sent, n -= (int)sent;
    }
}

// La valeur, encore encodée, de key dans l'adresse. "" si elle manque ou ne tient pas.
static void raw_param(const char *target, const char *key, char *out, size_t size) {
    size_t n = strlen(key);
    out[0] = 0;
    for (const char *p = strchr(target, '?'); p; p = strchr(p + 1, '&')) {
        if (strncmp(p + 1, key, n) || p[1 + n] != '=') continue;
        size_t length = strcspn(p + 2 + n, "&");
        if (length < size) snprintf(out, size, "%.*s", (int)length, p + 2 + n);
        return;
    }
}

static void serve(int fd) {
    struct timeval timeout = {2, 0}; // un navigateur ouvre parfois une connexion sans rien demander
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    char head[8192], target[2000];
    size_t have = 0;
    do {
        ssize_t n = read(fd, head + have, sizeof head - 1 - have);
        if (n <= 0) return;
        have += (size_t)n;
        head[have] = 0;
    } while (!strstr(head, "\r\n\r\n") && have < sizeof head - 1);
    if (sscanf(head, "GET %1999s", target) != 1) return;
    if (target[0] == '/' && !strcmp(target + 1, link_.word)) { // le QR code : chez Google
        char url[300], header[1400];
        pthread_mutex_lock(&link_.lock);
        snprintf(header, sizeof header,
                 "Location: %s?client_id=%s&redirect_uri=" REDIRECT "&response_type=code"
                 "&scope=https%%3A%%2F%%2Fwww.googleapis.com%%2Fauth%%2Fdrive.file&access_type=offline&prompt=consent"
                 "&trigger_onepick=true&allow_multiple=true&code_challenge=%s&code_challenge_method=S256&state=%s.%s.%d\r\n",
                 service(url, sizeof url, "accounts.google.com", "/o/oauth2/v2/auth"), GOOGLE_ID, link_.challenge,
                 link_.state, link_.address, link_.port);
        pthread_mutex_unlock(&link_.lock);
        answer(fd, "302 Found", header, "Google Drive", "");
        return;
    }
    char state[100], code[600], error[100];
    raw_param(target, "state", state, sizeof state);
    raw_param(target, "code", code, sizeof code);
    raw_param(target, "error", error, sizeof error);
    size_t length = strlen(link_.state);
    if (strncmp(target, "/google?", 8) || strncmp(state, link_.state, length) || state[length] != '.' || (!code[0] && !error[0])) {
        answer(fd, "404 Not Found", "", tr("Not found"), tr("Scan the code on the eReader again."));
        return;
    }
    for (char *c = code; *c; c++) { // il repart tel quel dans une requête : seulement ce qu'une valeur encodée contient
        if (!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789%-._~/", *c)) code[0] = 0;
        if (!code[0]) break;
    }
    pthread_mutex_lock(&link_.lock);
    if (code[0]) snprintf(link_.code, sizeof link_.code, "%s", code);
    else link_.refused = 1;
    pthread_mutex_unlock(&link_.lock);
    if (code[0]) answer(fd, "200 OK", "", tr("It's done"), tr("The eReader is getting your files. You can close this page."));
    else answer(fd, "200 OK", "", tr("Canceled"), tr("Scan the code on the eReader again."));
}

static void *run(void *unused) {
    (void)unused;
    while (!link_.stop) {
        struct pollfd p = {link_.listen_fd, POLLIN, 0};
        if (poll(&p, 1, 300) <= 0) continue;
        int fd = accept(link_.listen_fd, NULL, NULL);
        if (fd < 0) continue;
        serve(fd);
        close(fd);
    }
    return NULL;
}

static int server_start(void) {
    if (new_secrets() < 0) return -1;
    link_.code[0] = 0, link_.refused = 0, link_.stop = 0;
    signal(SIGPIPE, SIG_IGN);
    int ports[] = {80, 8080};
    for (int i = 0; i < 2; i++) {
        int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), yes = 1;
        if (fd < 0) return -1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
        struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(ports[i]), .sin_addr.s_addr = INADDR_ANY};
        if (bind(fd, (struct sockaddr *)&a, sizeof a) == 0 && listen(fd, 4) == 0) {
            link_.listen_fd = fd, link_.port = ports[i];
            if (pthread_create(&link_.thread, NULL, run, NULL) == 0) return 0;
        }
        close(fd);
    }
    return -1;
}

static void server_stop(void) {
    link_.stop = 1;
    pthread_join(link_.thread, NULL);
    close(link_.listen_fd);
}

// ---------------------------------------------------------------------------
// L'écran
// ---------------------------------------------------------------------------

#define QR_TOP 330
#define QR_SIZE 440

// 1 si l'adresse de la liseuse a changé.
static int find_address(void) {
    char now[32];
    wifi_address(now, sizeof now);
    if (!now[0] && fake()) snprintf(now, sizeof now, "127.0.0.1");
    pthread_mutex_lock(&link_.lock);
    int changed = strcmp(now, link_.address) != 0;
    snprintf(link_.address, sizeof link_.address, "%s", now);
    pthread_mutex_unlock(&link_.lock);
    return changed;
}

static void draw(void) {
    ui_clear();
    ui_title_bar("Google Drive", NULL);
    struct ui_rect line = {UI_MARGIN, QR_TOP + 160, screen.width - 2 * UI_MARGIN, UI_TEXT_TITLE};
    if (!link_.address[0]) {
        ui_text_center(line, tr("Connect the eReader to Wi-Fi"), UI_TEXT_TITLE, 1, BLACK);
        line.y += UI_TEXT_TITLE + 24;
        ui_text_center(line, tr("The phone must be on the same network."), UI_TEXT, 0, BLACK);
        return;
    }
    char url[80];
    if (link_.port == 80) snprintf(url, sizeof url, "http://%s/%s", link_.address, link_.word);
    else snprintf(url, sizeof url, "http://%s:%d/%s", link_.address, link_.port, link_.word);
    line.y = QR_TOP - UI_TEXT - 30;
    ui_text_center(line, tr("Scan with the phone's camera"), UI_TEXT, 0, BLACK);
    draw_qr(url, (struct ui_rect){(screen.width - QR_SIZE) / 2, QR_TOP, QR_SIZE, QR_SIZE});
    line.y = QR_TOP + QR_SIZE + 30;
    ui_text_center(line, url + 7, UI_TEXT_TITLE, 1, BLACK); // sans « http:// »
    line.y += UI_TEXT_TITLE + 24;
    ui_text_center(line, tr("Same Wi-Fi as the eReader · keep this page open"), UI_TEXT_SMALL, 0, BLACK);
    struct ui_rect help = {UI_MARGIN, line.y + 120, screen.width - 2 * UI_MARGIN, 300};
    ui_text_wrap(help, tr("On the phone, sign in to Google and choose your books and mangas. Inkcat sees only the files you choose."),
                 UI_TEXT, 0, 0, BLACK);
}

// Le code reçu contre un jeton, gardé dans le drive Google (ajouté s'il n'y en a pas). 0 si ok.
static int connect_drive(const char *code) {
    char body[1500];
    snprintf(body, sizeof body, "client_id=%s&client_secret=%s&grant_type=authorization_code&redirect_uri=" REDIRECT
             "&code_verifier=%s&code=%s", GOOGLE_ID, GOOGLE_SECRET, link_.verifier, code);
    cJSON *json = ask_token(body);
    if (!json) return -1;
    const char *refresh = json_text(json, "refresh_token");
    struct drive *d = google_drive();
    int ok = refresh[0] && strlen(refresh) < sizeof d->token;
    if (!ok) {
        snprintf(dav_error, sizeof dav_error, "%s", tr("Google did not give access"));
    } else {
        if (!d) {
            d = &drives[drive_count++]; // la place a été vérifiée en ouvrant l'écran
            memset(d, 0, sizeof *d);
            snprintf(d->name, sizeof d->name, "Google Drive");
        }
        snprintf(d->token, sizeof d->token, "%s", refresh);
        keep_access(json, refresh);
        drives_save();
    }
    cJSON_Delete(json);
    return ok ? 0 : -1;
}

struct drive *google_drive(void) {
    for (int i = 0; i < drive_count; i++) {
        if (drives[i].token[0]) return &drives[i];
    }
    return NULL;
}

int google_screen(void) {
    struct ui_rect full = {0, 0, screen.width, screen.height};
    if (!google_drive() && drive_count == DRIVES_MAX) {
        ui_say(tr("Too many drives"), 1500);
        return 0;
    }
    if (server_start() < 0) {
        ui_say(tr("Could not start the transfer"), 2000);
        return 0;
    }
    find_address();
    draw();
    ui_show(full);
    time_t start = time(NULL);
    int done = 0;
    while (!done) {
        struct ui_event e;
        int type = ui_wait(&e, 500);
        if (type == UI_TAP && ui_title_bar_hit(e.x, e.y) == UI_BACK) break;
        if (type != UI_TIMEOUT) continue;
        if (time(NULL) - start < AWAKE_S) sleep_activity();
        if (find_address()) { // le wifi est arrivé (ou parti)
            draw();
            ui_show(full);
        }
        char code[sizeof link_.code];
        pthread_mutex_lock(&link_.lock);
        int refused = link_.refused;
        snprintf(code, sizeof code, "%s", link_.code);
        link_.code[0] = 0, link_.refused = 0;
        pthread_mutex_unlock(&link_.lock);
        if (refused) ui_say(tr("Canceled"), 1500);
        if (!code[0]) continue;
        ui_message(tr("Connecting…"));
        done = connect_drive(code) == 0;
        ui_message_hide();
        if (!done) ui_say(dav_error, 2500);
    }
    server_stop();
    return done;
}
