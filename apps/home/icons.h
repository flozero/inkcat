// Les icônes des tuiles de l'accueil, dessinées en traits (lib/ui). ink : la couleur du trait, paper :
// celle du fond. Celles de la barre d'état sont dans lib/status_bar.h.
#pragma once
#include <stdint.h>

#include "ui.h"

// Les tuiles : centrées dans la zone r (un carré), et à sa taille.
void icon_reading(struct ui_rect r, uint32_t ink, uint32_t paper);
void icon_mangas(struct ui_rect r, uint32_t ink, uint32_t paper);
void icon_books(struct ui_rect r, uint32_t ink, uint32_t paper);
void icon_notes(struct ui_rect r, uint32_t ink, uint32_t paper);
void icon_weather(struct ui_rect r, uint32_t ink, uint32_t paper);
void icon_files(struct ui_rect r, uint32_t ink, uint32_t paper);
void icon_games(struct ui_rect r, uint32_t ink, uint32_t paper);
void icon_settings(struct ui_rect r, uint32_t ink, uint32_t paper);
void icon_audiobooks(struct ui_rect r, uint32_t ink, uint32_t paper);
void icon_words(struct ui_rect r, uint32_t ink, uint32_t paper);
void icon_timer(struct ui_rect r, uint32_t ink, uint32_t paper);
