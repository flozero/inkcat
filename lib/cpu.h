// La vitesse du processeur. Au repos, il descend à 600 MHz et met du temps à remonter :
// un calcul juste après un appui irait trois fois moins vite.
#pragma once

// 1 : à fond (2 GHz) tout de suite, jusqu'à cpu_boost(0). Sans effet hors de la liseuse.
void cpu_boost(int on);
