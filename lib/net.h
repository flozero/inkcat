// Internet : des requêtes GET (ou une autre méthode : PROPFIND…) en HTTP ou HTTPS (mbedTLS), en mémoire ou dans un fichier.
//
// Les certificats des sites sont vérifiés avec certs/ca-certificates.crt (voir lib/paths.h),
// chargés une fois au premier appel HTTPS. Les redirections sont suivies (5 au plus).
// Chaque attente (connexion, lecture) a une limite : net_set_timeout().
// Pour lire du JSON : cJSON (#include "cJSON.h"), voir third_party/cjson/.
#pragma once
#include <stddef.h>

struct net_response {
    int status;   // le code HTTP final : 200, 404…
    char *body;   // le contenu, terminé par un 0 en plus (pratique pour du texte ou du JSON)
    size_t size;  // sa taille, sans ce 0
};

// GET url, le contenu en mémoire (au plus max_size octets, sinon erreur).
// 0 si la réponse est arrivée (quel que soit son code : regarder status), -1 sinon (voir net_error()).
// À libérer avec net_free(), même en cas d'erreur.
int net_get(const char *url, size_t max_size, struct net_response *response);
void net_free(struct net_response *response);

// GET url, le contenu dans le fichier path (au plus max_size octets). Rend le code HTTP, -1 si erreur.
// Le fichier n'est gardé que si le code est 200 (écrit à côté, puis renommé : jamais à moitié).
int net_get_file(const char *url, const char *path, size_t max_size);

// Une requête avec une autre méthode (« PROPFIND », « HEAD »…), des en-têtes en plus (chacun suivi
// de \r\n, NULL pour aucun) et un contenu à envoyer (du texte, NULL pour aucun). Les redirections
// gardent la méthode. Comme net_get pour la réponse (à libérer avec net_free).
int net_request(const char *method, const char *url, const char *headers, const char *body, size_t max_size,
                struct net_response *response);

// PUT url, avec le fichier path comme contenu (lu au fur et à mesure). Comme net_get pour la réponse.
int net_put_file(const char *url, const char *path, struct net_response *response);

// Pour net_get_file et net_put_file : callback(fait, total, arg) à chaque morceau (total : -1 s'il est inconnu).
// NULL pour ne plus rien appeler. Le callback ne doit pas faire de requête.
void net_set_progress(void (*callback)(long long done, long long total, void *arg), void *arg);
// Dans ce callback : arrête la requête en cours, qui rend une erreur (« stopped »).
void net_stop(void);

// La dernière erreur, en anglais pour l'utilisateur (« timed out », « certificate refused »…).
const char *net_error(void);

// Un en-tête de plus pour les requêtes suivantes, sans le retour à la ligne
// (ex. « Authorization: Basic … »), NULL pour aucun. Il part aussi vers les redirections :
// à mettre juste autour des requêtes qui en ont besoin.
void net_set_header(const char *header);

// La limite de chaque attente, en millisecondes (15 000 au départ).
void net_set_timeout(int ms);
