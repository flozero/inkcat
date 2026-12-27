// Les livres trouvés, leur progression et les réglages (data/livres/library.json), les passages
// surlignés et les notes de chaque livre (data/livres/marks/<id>.json ; <id>-reflow.json pour un PDF
// lu en Reflow : les ancres n'y sont pas les mêmes).
//
// Les livres : tous les EPUB, PDF, FB2, MOBI, CBZ et XPS sous /mnt/onboard (sans les dossiers
// cachés comme .kobo et .adds, ni Mangas, celui de l'app mangas), et les TXT du dossier Books ;
// sur le PC, sous build/Books.
#pragma once

struct book {
    char path[512];
    char id[20];          // le nom de ses fichiers dans data/livres (tiré du chemin)
    char title[256], author[256];
    long size, mtime;     // pour voir qu'il a changé
    int known;            // titre, auteur et couverture déjà lus dans le fichier
    int failed;           // il ne s'ouvre pas
    long last_read;       // 0 : jamais ouvert
    int unit, offset;     // où on en est (doc.h, struct anchor)
    int percent;          // pour la bibliothèque
    int view;             // l'ajustement (pages fixes) : 0 pas choisi, sinon VIEW_... + 1
    int reflow;           // un PDF : 1 lu en Reflow (reflow.h), unit et offset sont alors dans sa version qui coule
    int found;            // vu sur le disque (store_scan)
};

struct settings {
    int size;    // la taille du texte (un indice de text_sizes, reader.c)
    int spacing; // l'interligne
    int zoom;    // la force du zoom (un de zoom_steps, reader_menu.h)
    int sort;    // l'ordre de la bibliothèque (shelf.c)
    int tool, color, thickness; // les annotations (annot.h) : l'outil (ANNOT_MARKER, ANNOT_PEN), la couleur, l'épaisseur
};
extern struct settings settings;

extern struct book *books;
extern int book_count;

void store_load(void);
void store_save(void); // et la dernière lecture, pour l'accueil (lib/recent.h)
// Cherche les livres sur le disque : ajoute les nouveaux, retire ceux qui n'y sont plus.
void store_scan(void);
// Le livre de ce chemin, ajouté s'il n'y est pas (un livre hors du dossier des livres : oublié au
// prochain store_scan). NULL si le fichier n'existe pas.
struct book *store_find(const char *path);
// Le dernier livre lu, NULL s'il n'y en a pas.
struct book *store_last(void);
// Efface le livre de la liseuse : le fichier, sa couverture, ses passages surlignés et ses notes.
void store_delete(struct book *b);
// « L'auteur · 42% », ou juste « 42% ».
void store_detail(const struct book *b, char *out, int size);
// Le chemin de la couverture en cache (une image grise .pgm).
char *store_cover_path(const struct book *b, char *out, int size);
// Le chemin d'un fichier de la version qui coule (reflow.h) : data/livres/reflow/<id>.<extension>.
char *store_reflow_path(const struct book *b, const char *extension, char *out, int size);

// Une annotation (annot.h) : un passage surligné ou un dessin à l'encre, avec un commentaire ou non.
enum { MARK_HIGHLIGHT, MARK_DRAWING };

// Un point d'un dessin, accroché au caractère le plus près (son ancre, doc.h) : sa place depuis le coin
// haut gauche du rectangle de ce caractère, en hauteurs de ce rectangle. Ainsi le dessin suit le texte
// quand la taille change : chaque point reste près de son mot, à la nouvelle échelle.
struct ink_point {
    int anchor;
    float x, y;
};

struct mark {
    int kind;             // MARK_HIGHLIGHT ou MARK_DRAWING
    int unit, start, end; // les ancres du premier caractère et après le dernier (doc.h)
    char text[400];       // le passage (pour la liste) ; un dessin : le texte qu'il couvre
    char note[1000];      // le commentaire ; vide : pas de commentaire
    long created;
    int color;            // un indice des couleurs (annot.h)
    int thickness;        // 0, 1 ou 2 : un surlignage : souligné, demi-ligne, toute la ligne
    float width;          // un dessin : l'épaisseur du trait, en hauteurs de caractère
    struct ink_point *points; // un dessin : ses points, dans l'ordre du trait (à libérer : marks_delete)
    int point_count;
};
extern struct mark *marks;
extern int mark_count;

void marks_load(const struct book *b);
void marks_save(const struct book *b);
void marks_add(const struct mark *m); // garde m->points (ne pas le libérer)
void marks_delete(int i);
