// Où est un chapitre ou un livre : sur la liseuse, dans le cloud du serveur, les deux, nulle part. Un dessin de 72 de
// côté, à droite d'une ligne ; un toucher dessus propose de changer.
#pragma once
#include <stdint.h>

// CLOUD_OFF : pas de cloud pour ça, ou sans wifi ; CLOUD_WAITING : demandé, le serveur ne l'a pas encore.
enum { CLOUD_OFF, CLOUD_NO, CLOUD_WAITING, CLOUD_SAVED };

// Télécharger : une flèche vers le bas dans un bac (UI_ICON de côté), centrée en (cx, cy).
void download_icon(int cx, int cy, uint32_t ink);
// Une corbeille, pareil.
void delete_icon(int cx, int cy, uint32_t ink);
// Sur fond noir : sur la liseuse. Un nuage : dans le cloud (trois points dessous : pas encore). La flèche : nulle part.
void place_icon(int cx, int cy, int on_device, int cloud, uint32_t ink, uint32_t paper);
