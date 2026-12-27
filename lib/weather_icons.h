// Les icônes de la météo, dessinées en traits (lib/ui) pour les codes WMO d'Open-Meteo :
// soleil, lune, nuage, pluie, neige, orage, brouillard.
#pragma once

// L'icône du code, dans un carré de size pixels centré en (cx, cy). day : 0 la nuit (une lune).
void weather_icon(int cx, int cy, int size, int code, int day);

// Le temps en mots : « Partly cloudy », « Light rain »…
const char *weather_condition(int code);
