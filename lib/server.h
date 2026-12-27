// Le serveur de kobo-os (le Worker de server/) : son adresse, choisie dans les Settings de l'accueil et gardée avec les
// réglages de l'app Mangas (data/mangas/library.json, « suwayomi_url », avec l'identifiant et le mot de passe dedans).
#pragma once
#include <stddef.h>

// L'adresse sans / à la fin et sans user:motdepasse@ (dans base) ; dans auth, l'en-tête
// « Authorization: Basic … » (vide sans identifiant). 0 si ok, -1 sans serveur réglé.
int server_address(char *base, size_t base_size, char *auth, size_t auth_size);

// L'adresse entière, avec l'identifiant et le mot de passe, pour la changer ("" sans serveur réglé).
void server_url(char *out, size_t size);
// La change. 0 si ok, -1 si le fichier ne s'écrit pas.
int server_set_url(const char *url);
// Le serveur répond-il ? 0 si oui ; -1 sinon, et pourquoi dans error.
int server_check(char *error, size_t size);
