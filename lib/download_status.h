// Ce qui se télécharge en fond, pour la barre d'état et la veille : les chapitres (mangas --downloads) et les livres
// (lib/media.h). Chaque programme écrit où il en est dans son fichier, souvent, et l'enlève quand il a fini.
#pragma once

#define DOWNLOAD_FLAG "/tmp/kobo-os-download"             // les chapitres
#define DOWNLOAD_MEDIA_FLAG "/tmp/kobo-os-download-media" // les livres et les livres audio

struct download_status {
    int percent;       // du chapitre en cours
    int left, total;   // les chapitres : ceux qui restent (celui en cours compris), et tous ceux de cette fois
    char source[16], series[256], chapter[256]; // le chapitre en cours
    char title[128], name[128];                 // la série et le chapitre, à montrer (vides : inconnus)
};

// 1 si un téléchargement est en cours (*s rempli), 0 sinon ; les chapitres passent devant les livres.
int download_status(struct download_status *s);
// Le même, d'un seul programme (son fichier : flag).
int download_status_read(const char *flag, struct download_status *s);
// Pour le programme qui télécharge.
void download_status_write(const char *flag, const struct download_status *s);
// 1 si un téléchargement avance (dans la dernière minute) : la liseuse ne s'endort pas.
int download_active(void);
// Les pour cent de tout ce qui a été demandé.
int download_status_whole(const struct download_status *s);
