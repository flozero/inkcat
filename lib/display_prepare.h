// Interne à lib/display : ce que display.c reprend de la préparation des images (display_prepare.c).
#pragma once
#include <stdint.h>

// Les seuils de la trame de la ligne y de l'écran (8 valeurs, 0 à 63), décalés par display_set_phase.
const uint8_t *display_dither_row(int y);

// Toutes les 64 lignes (row : la ligne dans la zone), 1 si stop() rend 1 : un préparatif fait d'avance s'arrête.
int display_stopped(int (*stop)(void), int row);
