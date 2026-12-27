// Ce que la sauvegarde garde (lib/backup.h) : la liste des fichiers de data/, l'archive (un zip), et la remise
// en place.
#pragma once
#include <stddef.h>

#define BACKUP_MAX (50 << 20) // l'archive, en octets (MAX_SIZE, server/src/backups.js)

// L'archive des données de l'utilisateur, en mémoire (à libérer avec free) ; NULL si erreur (*error dit laquelle).
// Les mêmes données donnent la même archive, octet pour octet. L'adresse du serveur, avec son mot de passe,
// n'y est pas.
unsigned char *backup_pack(size_t *size, const char **error);

// Remplace les données par celles de l'archive, tout ou rien :
//   1. tout est écrit à côté, dans data/restore/new, avec l'adresse du serveur de cette liseuse ;
//   2. le fichier data/restore/ready : à partir de là, un arrêt au milieu est repris par backup_unpack_finish ;
//   3. les données d'avant vont dans data/restore/old, puis les nouvelles prennent leur place ;
//   4. celles d'avant restent dans data/before-restore/<date>.
// 0 si ok ; -1 sinon (*error dit pourquoi).
int backup_unpack(const unsigned char *zip, size_t size, const char **error);

// Finit une remise en place coupée (à l'ouverture de l'accueil) ; ne fait rien sinon. 0 si ok.
int backup_unpack_finish(void);
