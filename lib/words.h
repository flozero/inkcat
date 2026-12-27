// Le carnet de mots : ceux cherchés dans le dictionnaire de Books (apps/livres/dict.h), à revoir dans l'app Words.
// data/livres/words.json, le dernier cherché en premier.
#pragma once

struct word {
    char word[64];      // le mot de base (« leave » pour « left »)
    char meaning[300];
    char sentence[300]; // où on l'a trouvé
    char book[256];
    int known;          // 1 : appris
};

// Le mot cherché passe en premier, à apprendre (de nouveau, s'il était appris).
void words_add(const struct word *w);
// Tous les mots (à libérer avec free). *count : leur nombre.
struct word *words_load(int *count);
void words_save(const struct word *words, int count);
