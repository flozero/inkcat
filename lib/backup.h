// La sauvegarde des données de l'utilisateur (bibliothèques, progression, annotations, carnets, réglages…,
// la liste : lib/backup_files.c) sur le serveur de kobo-os (lib/server.h, server/src/backups.js).
//
// Une fois par jour, si elles ont changé, un programme à part (bin/backup, lancé par l'accueil) les envoie ;
// le serveur garde les 7 dernières de chaque liseuse. Une seule sauvegarde ou remise en place à la fois.
// data/system/backup.json : l'identifiant de la liseuse (au hasard, la première fois), son nom, et quand.
#pragma once
#include <stddef.h>
#include <time.h>

#define BACKUP_NAME 25 // le nom d'une liseuse, avec son 0

struct backup {
    long id;               // sur le serveur
    char name[BACKUP_NAME]; // la liseuse d'où elle vient
    int mine;              // 1 : celle-ci
    char hash[65];         // le SHA-256 de l'archive
    size_t size;           // l'archive, en octets
    time_t created;
};

// La dernière erreur, en anglais pour l'utilisateur.
const char *backup_error(void);

// Quand les données ont été envoyées pour la dernière fois (0 : jamais).
time_t backup_last(void);
// 1 si rien n'a été vérifié aujourd'hui.
int backup_due(void);
// À chaque tour de l'accueil : lance bin/backup s'il est l'heure, avec le réseau. Après un échec : dans une heure.
void backup_tick(void);

// Le nom de cette liseuse (« Kobo 3F2A » au départ).
char *backup_name(char *out, size_t size);
void backup_set_name(const char *name);

// Envoie les données. 1 si envoyées, 0 si rien n'a changé depuis la dernière, -1 si erreur.
int backup_now(void);
// Les sauvegardes de toutes les liseuses, la plus récente d'abord. Rend leur nombre, -1 si erreur.
int backup_list(struct backup *out, int max);
// Télécharge b, la vérifie et la met à la place des données (backup_unpack). 0 si ok : l'accueil est à relancer.
int backup_restore(const struct backup *b);
