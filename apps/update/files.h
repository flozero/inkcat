// Les fichiers d'une mise à jour : lus et vérifiés en mémoire (le plus gros fait quelques Mo), écrits jusqu'au disque.
#pragma once
#include <stddef.h>

// 1 si data a cette empreinte SHA-256 (en hexadécimal).
int file_matches(const void *data, size_t size, const char *sha256);
// Écrit le fichier, ses dossiers créés, et attend qu'il soit sur le disque. 0 si ok.
int file_store(const char *path, const void *data, size_t size);
// Efface un fichier, ou un dossier et tout ce qu'il contient (absent : rien).
void file_remove(const char *path);
