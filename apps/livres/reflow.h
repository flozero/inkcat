// Reflow : le texte d'un PDF remis en page comme un EPUB (à la taille du texte choisie, images gardées).
//
// Le PDF est converti une fois, en un EPUB gardé dans data/livres/reflow/<id>.epub : le texte de
// chaque page (le texte structuré de MuPDF, en blocs, dans l'ordre de lecture), en XHTML, par
// chapitres de quelques pages (MuPDF n'en garde que quelques-uns en mémoire). À côté, <id>.map :
// pour chaque page du PDF, son ancre dans l'EPUB (le chapitre et les caractères comptés avant,
// doc.h), pour passer d'une version à l'autre à la même page.
#pragma once

#include "doc.h"
#include "store.h"

// 1 si le livre peut couler (un PDF).
int reflow_possible(const struct book *b);

// Ouvre la version qui coule (doc_open), convertie d'abord si elle n'est pas encore là ou si le PDF a
// changé (le PDF est ouvert pour ça s'il ne l'est pas ; « Loading… » pendant ce temps). 0 si ok ;
// -1 sinon (le PDF est alors ouvert).
int reflow_open(const struct book *b);

// D'une page du PDF à l'ancre de son début dans la version qui coule, et l'inverse : la page du PDF
// montrée par le passage [from, to) (la première qui y commence, sinon celle où il commence).
// Après reflow_open.
struct anchor reflow_anchor(int page);
int reflow_page(struct anchor from, struct anchor to);
