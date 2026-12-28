#include "server.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <mbedtls/base64.h>

#include "cJSON.h"
#include "json_file.h"
#include "lang.h"
#include "net.h"
#include "paths.h"
#include "wifi.h"

static char *library_path(char *out, size_t size) {
    char dir[500];
    snprintf(out, size, "%s/library.json", path_data(dir, sizeof dir, "mangas"));
    return out;
}

void server_url(char *out, size_t size) {
    char path[600];
    cJSON *root = json_read(library_path(path, sizeof path));
    const char *url = json_text(cJSON_GetObjectItemCaseSensitive(root, "settings"), "suwayomi_url");
    if (!url[0]) url = json_text(root, "suwayomi_url"); // sa place d'avant
    snprintf(out, size, "%s", url);
    cJSON_Delete(root);
}

int server_set_url(const char *url) {
    char path[600];
    cJSON *root = json_read(library_path(path, sizeof path));
    if (!root && access(path, F_OK) == 0) return -1; // illisible : il a aussi toute la bibliothèque
    if (!root) root = cJSON_CreateObject();
    cJSON *settings = cJSON_GetObjectItemCaseSensitive(root, "settings");
    if (!settings) settings = cJSON_AddObjectToObject(root, "settings");
    cJSON_DeleteItemFromObjectCaseSensitive(settings, "suwayomi_url");
    cJSON_AddStringToObject(settings, "suwayomi_url", url);
    return json_write(path, root);
}

int server_check(char *error, size_t size) {
    char base[400], auth[500], url[500], headers[520];
    error[0] = 0;
    if (server_address(base, sizeof base, auth, sizeof auth) < 0) snprintf(error, size, tr("No server address"));
    else if (wifi_offline()) snprintf(error, size, tr("No wifi"));
    if (error[0]) return -1;
    snprintf(url, sizeof url, "%s/api/graphql", base);
    snprintf(headers, sizeof headers, "%s%sContent-Type: application/json\r\n", auth, auth[0] ? "\r\n" : "");
    struct net_response response;
    int result = net_request("POST", url, headers, "{\"query\":\"{ sources { nodes { id } } }\"}", 1 << 20, &response);
    cJSON *root = result == 0 && response.status == 200 ? cJSON_Parse(response.body) : NULL;
    int ok = cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(root, "data"));
    if (result < 0) snprintf(error, size, "%s", net_error());
    else if (response.status == 401) snprintf(error, size, tr("Wrong server password"));
    else if (response.status != 200) snprintf(error, size, tr("Server error %d"), response.status);
    else if (!ok) snprintf(error, size, tr("Not a server for this app"));
    cJSON_Delete(root);
    net_free(&response);
    return ok ? 0 : -1;
}

int server_address(char *base, size_t base_size, char *auth, size_t auth_size) {
    char url[400];
    server_url(url, sizeof url);
    if (!url[0]) return -1;
    const char *scheme_end = strstr(url, "://");
    const char *host = scheme_end ? scheme_end + 3 : url;
    const char *at = strchr(host, '@');
    const char *slash = strchr(host, '/');
    if (at && slash && slash < at) at = NULL; // un @ dans le chemin n'est pas un identifiant
    auth[0] = 0;
    if (at) {
        char plain[300], encoded[420];
        snprintf(plain, sizeof plain, "%.*s", (int)(at - host), host);
        size_t length = 0;
        if (mbedtls_base64_encode((unsigned char *)encoded, sizeof encoded, &length, (const unsigned char *)plain,
                                  strlen(plain)) == 0) {
            encoded[length] = 0;
            snprintf(auth, auth_size, "Authorization: Basic %s", encoded);
        }
    }
    snprintf(base, base_size, "%s%.*s%s", scheme_end ? "" : "http://", (int)(host - url), url, at ? at + 1 : host);
    size_t n = strlen(base);
    while (n > 0 && base[n - 1] == '/') base[--n] = 0;
    return 0;
}
