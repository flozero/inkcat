// La bande du lecteur vertical : les images d'un chapitre, mises bout à bout à la largeur de l'écran
// (ou, « natural », à leur taille si elles sont plus étroites : centrées, des marges blanches).
// Les fichiers peuvent arriver peu à peu (téléchargés) : une image pas encore là a la hauteur
// moyenne des autres, en attendant (strip_set). Elles sont décodées et analysées à l'avance,
// autour de ce qu'on regarde.
#pragma once

// Une bande de count images, pas encore là. natural : 1 pour ne pas agrandir les images plus
// étroites que l'écran (Fit page), 0 pour les mettre toutes à la largeur (Fill width).
// strip_close libère tout.
void strip_open(int count, int natural);
void strip_close(void);
int strip_count(void);

// L'image i est dans le fichier path (NULL : ratée, une place blanche). Rend de combien sa
// hauteur a changé (tout ce qui est en dessous a bougé d'autant).
int strip_set(int i, const char *path);
int strip_known(int i);

// La hauteur totale de la bande, en pixels de l'écran ; la place de l'image i ; l'image à la ligne y.
int strip_height(void);
int strip_top(int i);
int strip_shown(int i);
int strip_image_at(int y);

// 1 si les images des lignes from à to (exclue) sont toutes là et décodées (ou ratées) : strip_draw n'y
// décode rien, et strip_block y coupe comme il le fera plus tard.
int strip_decoded(int from, int to);

// Dessine la bande à partir de sa ligne offset, sur tout l'écran (en mémoire seulement).
void strip_draw(int offset);

// Pareil, zoomé : la partie de l'écran non zoomé qui commence en (x, y), agrandie de percent %
// (150 : une fois et demie), sur tout l'écran. Chaque image est reprise à sa pleine taille
// d'origine (bilinéaire) : le texte gagne en détail, il n'est pas seulement grossi.
void strip_draw_zoom(int offset, int x, int y, int percent);

// Précharge le plus possible autour de l'écran, jusqu'à ce que interrupted() rende 1
// (un appui ou un toucher attend : il passe d'abord).
void strip_prefetch(int offset, int (*interrupted)(void));

// Un saut par bloc (les boutons) : la nouvelle ligne du haut de l'écran.
// On coupe là où c'est le plus calme : une séparation entre cases (et on saute le blanc qui suit),
// sinon une ligne sans texte ni détail. Rien de ce qu'on n'a pas encore vu n'est sauté.
// direction : +1 pour avancer, -1 pour reculer.
enum { BLOCK_MEDIUM, BLOCK_BIG }; // vertical : ~60 % de l'écran ; horizontal en Fill width : un écran
int strip_block(int offset, int direction, int size);
