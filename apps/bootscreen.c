// L'écran du démarrage, dessiné par start.sh (à la place de l'animation de Kobo) :
// un titre en grand au milieu, puis quelques lignes dessous. Affiché avec un flash, puis l'app s'arrête.
//
//   bootscreen "kobo-os" "Starting..."
//   bootscreen "Home keeps crashing" "Retrying in 30 s" "ssh root@192.168.1.20"
//
// Pas de toucher ni de boutons : seulement l'écran et les polices, pour dépendre de peu de choses.

#include "paths.h"
#include "screen.h"
#include "text.h"

#define TITLE_SIZE 88
#define LINE_SIZE 44
#define LINE_GAP 24

static void center(int y, const char *text, int size) {
    text_draw((screen.width - text_width(text, size)) / 2, y, text, size, BLACK);
}

int main(int argc, char **argv) {
    if (screen_open() < 0) return 1;
    char path[512];
    if (text_load(TEXT_REGULAR, path_join(path, sizeof path, "fonts", "NotoSans-Regular.ttf")) < 0) return 1;
    text_load(TEXT_BOLD, path_join(path, sizeof path, "fonts", "NotoSans-Bold.ttf"));

    const char *title = argc > 1 ? argv[1] : "kobo-os";
    int lines = argc > 2 ? argc - 2 : 0;
    int height = TITLE_SIZE + lines * (LINE_SIZE + LINE_GAP);
    int y = (screen.height - height) / 2;

    screen_fill(0, 0, screen.width, screen.height, WHITE);
    text_set_font(TEXT_BOLD);
    center(y, title, TITLE_SIZE);
    y += TITLE_SIZE + LINE_GAP;
    text_set_font(TEXT_REGULAR);
    for (int i = 0; i < lines; i++) {
        center(y, argv[2 + i], LINE_SIZE);
        y += LINE_SIZE + LINE_GAP;
    }
    screen_wait(screen_refresh(0, 0, screen.width, screen.height, WAVEFORM_GC16, FLASH));
    return 0;
}
