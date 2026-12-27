// La dernière lecture de chaque app (mangas, livres), pour la carte « Continue reading » de l'accueil :
// data/<app>/recent.json, écrit par l'app quand elle garde la progression, lu par l'accueil.
#pragma once

struct recent {
    char title[256];
    char detail[300]; // le chapitre, ou l'auteur et le pourcentage
    char cover[700];  // le fichier de la couverture, vide s'il n'y en a pas
    long when;        // quand (secondes)
};

// Garde la dernière lecture de l'app. Rien n'est écrit si le titre, le détail et la couverture sont ceux de la
// dernière fois (depuis que l'app tourne) : on peut l'appeler souvent.
void recent_save(const char *app, const struct recent *r);
// Plus rien à continuer (le livre a été effacé).
void recent_forget(const char *app);
// 1 si l'app a une dernière lecture, 0 sinon.
int recent_load(const char *app, struct recent *r);
