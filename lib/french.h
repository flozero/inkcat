// La table des textes en français (lib/lang.h : tr), finie par une ligne vide.
#pragma once

struct translation {
    const char *english, *french;
};
extern const struct translation french[];
