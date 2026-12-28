// L'heure telle que la personne la veut : son fuseau et son format, dans Settings → Date and time.
//   « timezone »      : "America/Toronto" ; absent : celui de Kobo (/etc/localtime)
//   « timezone_city » : la ville choisie, pour l'afficher
//   « clock_12 »      : true pour « 4:47 PM », sinon « 16:47 »
#pragma once
#include <stddef.h>
#include <time.h>

// Le fuseau choisi, pour cette app et celles qu'elle lance. Appelé par ui_open.
void clock_zone_apply(void);
// Garde ce fuseau et l'applique. 0 si ok, -1 si la liseuse ne le connaît pas.
int clock_zone_set(const char *zone, const char *city);
// La ville du fuseau : « Toronto », "" si on ne sait pas.
void clock_zone_city(char *out, size_t size);

int clock_12(void);
void clock_set_12(int on);

// « 16:47 » ou « 4:47 PM ». Rend out.
#define CLOCK_TEXT 16
char *clock_text(int hour, int minute, char *out, size_t size);
char *clock_text_at(time_t when, char *out, size_t size);
