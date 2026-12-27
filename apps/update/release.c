#include "release.h"

#include <string.h>
#include <strings.h>

#include <mbedtls/base64.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>

#include "json_file.h"
#ifndef UPDATE_KEY // un essai peut donner la sienne en compilant
#include "key.h"
#endif

static int signature_ok(const char *signature, size_t length, const char *json) {
    unsigned char raw[256], hash[32];
    size_t raw_size = 0;
    if (mbedtls_base64_decode(raw, sizeof raw, &raw_size, (const unsigned char *)signature, length) != 0) return 0;
    mbedtls_sha256((const unsigned char *)json, strlen(json), hash, 0);
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    int ok = mbedtls_pk_parse_public_key(&key, (const unsigned char *)UPDATE_KEY, sizeof UPDATE_KEY) == 0 &&
             mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, hash, sizeof hash, raw, raw_size) == 0;
    mbedtls_pk_free(&key);
    return ok;
}

// Ce qu'une mise à jour ne touche jamais : les données, son propre dossier, le secours (recovery/, boot.sh).
static int allowed(const char *path) {
    return path[0] && path[0] != '/' && !strstr(path, "..") && strncasecmp(path, "data", 4) &&
           strncasecmp(path, "update", 6) && strncasecmp(path, "recovery", 8) &&
           strcasecmp(path, "boot.sh"); // vfat ne distingue pas les majuscules
}

cJSON *release_open(const char *text) {
    const char *json = strchr(text, '\n');
    if (!json || !signature_ok(text, json - text, json + 1)) return NULL;
    cJSON *release = cJSON_Parse(json + 1);
    const cJSON *file;
    cJSON_ArrayForEach(file, cJSON_GetObjectItemCaseSensitive(release, "files")) {
        if (allowed(json_text(file, "path"))) continue;
        cJSON_Delete(release);
        return NULL;
    }
    return release;
}
