// Le livre ouvert, par MuPDF : la mise en page (EPUB, FB2, MOBI : le texte coule à la taille de
// l'écran), les pages, leur rendu en gris, leur texte (pour surligner), la table des matières.
//
// Une page se repère par un fz_location (chapitre, page dans le chapitre), qui change quand la
// taille du texte change. Ce qui doit rester (la progression, les passages surlignés) se repère
// par une ancre : le chapitre et le nombre de caractères avant, dans ce chapitre. Seuls les
// caractères qui ne dépendent pas de la mise en page sont comptés : pas les espaces ni les
// traits d'union (la coupure des mots en ajoute en fin de ligne). Les livres en pages fixes
// (PDF, CBZ, XPS) : l'ancre est la page, et les caractères dans la page.
#pragma once
#include <stddef.h>

#include <mupdf/fitz.h>

extern fz_context *ctx;

// Crée le contexte MuPDF (une fois). 0 si ok.
int doc_init(void);

// Ouvre un livre (un seul à la fois). 0 si ok, -1 s'il ne s'ouvre pas (protégé ou abîmé).
int doc_open(const char *path);
void doc_close(void);
fz_document *doc_get(void);
int doc_reflowable(void); // 1 : le texte coule (EPUB…), 0 : des pages fixes (PDF…)

// Met en page un livre qui coule : la page fait w x h points, le texte em points, css en plus.
void doc_layout(float w, float h, float em, const char *css);

int doc_chapters(void);        // 1 pour un livre en pages fixes
int doc_pages(int chapter);    // les pages du chapitre
int doc_number(fz_location l); // le numéro de la page dans tout le livre (0 : la première)
// La page d'après ou d'avant ; 0 si l n'en a pas.
int doc_next(fz_location *l);
int doc_previous(fz_location *l);

// La taille d'une page, en points.
fz_rect doc_bounds(fz_location l);
// Le rendu en gris de la page à l'échelle scale (pixels par point). NULL si raté.
fz_pixmap *doc_render(fz_location l, float scale);

// Le texte d'une page : chaque caractère, son rectangle (en points), sa ligne, et son ancre
// (offset : les caractères comptés avant lui dans le chapitre ; -1 s'il ne compte pas).
struct doc_char {
    int c;
    fz_rect box;
    int line;
    int offset;
    int mono; // une police à chasse fixe (du code)
};
struct doc_text {
    fz_location loc;
    struct doc_char *chars;
    int count;
    int first, end; // les ancres du premier caractère compté et après le dernier
};
const struct doc_text *doc_text(fz_location l); // gardé par doc.c (ne pas libérer) ; jamais NULL

// Les ancres.
struct anchor {
    int unit;   // le chapitre (pages fixes : la page)
    int offset; // les caractères comptés avant, dans unit
};
struct anchor doc_anchor(fz_location l); // le début de la page
fz_location doc_locate(struct anchor a); // la page qui contient l'ancre
int doc_unit(fz_location l);             // l'unité de la page
int doc_counted(int c);                   // 1 si le caractère compte dans les ancres

// Les informations du livre (titre et auteur ; vides s'il n'y en a pas).
void doc_meta(char *title, size_t title_size, char *author, size_t author_size);
