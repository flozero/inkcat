// La mémoire de la liseuse : la place prise et libre (statvfs), la taille d'un dossier (tout ce qu'il
// contient), et une taille lisible (« 1.2 GB »).
#pragma once

// La taille totale et la place libre du système de fichiers de path, en octets. 0 si lu.
int storage_space(const char *path, long long *total, long long *free);
// La somme des fichiers sous path (les cachés compris), sans suivre les liens.
long long storage_folder_size(const char *path);
// « 512 B », « 34 KB », « 1.2 MB », « 26.4 GB ».
void storage_text(long long bytes, char *out, int size);
