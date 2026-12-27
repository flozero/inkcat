// Internet et le cache, sans jamais geler le lecteur.
//
// Toutes les requêtes passent par web_json, web_post_json et web_file : un verrou les fait passer une par une
// (le téléchargeur travaille à côté, dans son fil), et MangaDex est ménagé (au plus ~4 requêtes
// par seconde sur son API, une toutes les 1,5 s pour /at-home).
// Les pages téléchargées vont dans data/mangas/cache/ (500 Mo au plus : les plus anciennes partent),
// les couvertures dans data/mangas/covers/.
#pragma once
#include <stddef.h>

#include "cJSON.h"
#include "source.h"

// Un GET qui rend du JSON (à libérer avec cJSON_Delete). auth : un en-tête en plus (ou NULL).
// 0 si ok ; sinon -1 et source_error dit pourquoi.
int web_json(const char *url, const char *auth, cJSON **out);
// Pareil, en POST avec ce contenu JSON (Content-Type: application/json) : pour une API GraphQL.
int web_post_json(const char *url, const char *auth, const char *body, cJSON **out);
// Un GET vers un fichier (gardé seulement s'il est complet). 0 si ok, -1 sinon (source_error).
int web_file(const char *url, const char *auth, const char *path);

// Le nom de fichier d'une clé : son empreinte, 16 caractères.
void cache_name(char out[17], const char *key);
// Le chemin du fichier de cache pour cette clé (une adresse, un identifiant…) : folder est
// "cache" ou "covers", ext l'extension (".jpg"). Rend out.
char *cache_path(char *out, size_t size, const char *folder, const char *key, const char *ext);
// Le cache des pages ne dépasse pas CACHE_MB : les fichiers les plus anciens sont effacés.
#define CACHE_MB 500
void cache_trim(void);

// ---------------------------------------------------------------------------
// Le téléchargeur : un fil qui va chercher les pages voulues, dans l'ordre donné
// ---------------------------------------------------------------------------

// Les pages à aller chercher, les plus pressées d'abord (la liste est copiée, elle remplace la précédente).
// Celles déjà là (PAGE_READY) sont ignorées.
void fetch_want(struct page **pages, int count);
// L'état d'une page (PAGE_...).
int fetch_state(const struct page *p);
// Attend que la page soit là ou ratée, au plus timeout_ms. Rend son état.
int fetch_wait(struct page *p, int timeout_ms);
// 1 s'il reste des pages voulues à aller chercher.
int fetch_busy(void);
// Avant de libérer des pages : le téléchargeur les oublie (et finit celle en cours).
void fetch_release(struct pages *pages);
// Le fichier d'une page est arrivé par un autre chemin (downloads_adopt) : elle est là, dans path.
void fetch_found(struct page *p, const char *path);
// Une page ratée redevient à chercher.
void fetch_retry(struct page *p);
