// Les mises à jour, vues par bin/update (apps/update, qui les télécharge) et par l'accueil (qui les montre).
// Tout est dans la racine de kobo-os :
//   version            la version en place : « 2026-12-27.1530-74569f4 » (la date et le commit : l'ordre du texte est
//                      l'ordre des versions), ou « dev-74569f4 » après un tools/kobo push : jamais remplacée toute seule
//   update/release     la dernière version proposée : sa signature sur une ligne, puis son JSON (tools/release)
//   update/next/       ses fichiers ; update/ready : ils y sont tous
//   update/checked     l'heure de la dernière recherche réussie
//   update/status      ce que fait bin/update, en une ligne pour l'utilisateur
//   update/lock        tenu par bin/update tant qu'il tourne
// Le reste (install-next, previous/, trial, bad…) : voir tools/boot/boot.sh, qui met la version en place au démarrage.
#pragma once
#include <stddef.h>

#include "cJSON.h"

#define UPDATE_VERSION_SIZE 64
#define UPDATE_BETA "update_beta" // data/system/settings.json : true pour recevoir aussi les versions beta

// Écrit « racine/update/nom » dans out et rend out.
char *update_path(char *out, size_t size, const char *name);
// 1 si « racine/update/nom » existe.
int update_has(const char *name);

// La version en place (« dev » sans fichier version), et celle d'avant (vide : pas de retour possible).
void update_current(char out[UPDATE_VERSION_SIZE]);
void update_previous(char out[UPDATE_VERSION_SIZE]);
int update_is_dev(const char *version);
// Pour l'écran : « 2026-12-27 15:30 » (l'heure UTC du commit) ; une version dev, entière.
void update_short(const char *version, char *out, size_t size);

// Le JSON de update/release (« version », « notes », « files »), à libérer avec cJSON_Delete ; NULL sans.
cJSON *update_release(void);

// La version proposée : aucune (à jour), pas encore toute là, prête à installer.
enum { UPDATE_NONE, UPDATE_AVAILABLE, UPDATE_READY };
int update_state(void);

// 1 si bin/update tourne. La ligne de update/status (vide sans).
int update_busy(void);
void update_status(char *out, size_t size);
