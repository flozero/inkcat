// La bibliothèque : les livres en grille de couvertures, « Continue » le dernier lu ; et la page d'un livre : sa couverture,
// où on en est, lire, le garder dans le cloud, l'effacer.
#pragma once

// Jusqu'au retour (la flèche) : vers l'accueil.
void shelf_screen(void);
// Ouvre le livre du chemin (pour l'app Files) et le lit ; revient quand on quitte le lecteur.
// 0 si lu, -1 s'il ne s'ouvre pas (le message a été montré).
int shelf_open(const char *path);
