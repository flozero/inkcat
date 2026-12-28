// Les écrans de Calendar sous le mois : un jour et ses événements, puis un événement à remplir.
#pragma once
#include "events.h"

// Le jour (month : 1 à 12), jusqu'à la flèche retour.
void day_screen(int year, int month, int day);
// L'événement d'index dans events_read, ou un nouveau (-1) le jour de *event. Rend quand il est gardé, enlevé ou laissé.
void event_screen(int index, struct event event);
