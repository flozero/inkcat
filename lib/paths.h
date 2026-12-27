// Les dossiers de kobo-os, trouvés à partir de l'exécutable en cours.
//
// Sur la liseuse, tout est dans /mnt/onboard/.adds/kobo-os/ :
//   bin/<app>    les programmes          fonts/   les polices
//   certs/       les certificats (HTTPS) data/<app>/  les données de chaque app
// La racine est le dossier au-dessus de celui de l'exécutable (bin/..).
// Sur le PC, `make` met les apps dans build/bin/ et des liens build/fonts, build/certs :
// la racine est alors build/, et les données vont dans build/data/<app>/.
// (Une app compilée seule, build/app : la racine est le dépôt, ses fonts/ et certs/.)
#pragma once
#include <stddef.h>

// La racine (sans / à la fin), calculée au premier appel.
const char *path_root(void);

// Écrit « racine/dossier/nom » dans out (size octets) et rend out. Ex. path_join(p, sizeof p, "fonts", "NotoSans-Bold.ttf").
char *path_join(char *out, size_t size, const char *folder, const char *name);

// Le dossier des données de l'app (« racine/data/app », sans / à la fin), créé s'il manque. Rend out.
char *path_data(char *out, size_t size, const char *app);
