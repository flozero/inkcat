// Le menu du démarrage : quelle version de kobo-os démarrer, celle en place ou l'autre. Lancé par boot.sh quand deux
// versions sont là, avant tout le reste (sauf le wifi). Sans réponse, celle par défaut part après 5 s.
//
//   bootmenu VERSION AUTRE          par défaut : celle en place
//   bootmenu VERSION AUTRE failed   celle en place vient de rater son essai : le dit, et par défaut l'autre
//
// Un toucher démarre une version. Les boutons de page : reculer passe à l'autre, avancer démarre celle en noir.
// Le code de sortie : 10 celle en place, 11 l'autre ; tout autre code (un plantage) : boot.sh prend celle par défaut.
//
// Il fait partie du secours (recovery/, copié seulement par tools/kobo push), pas d'une version. Il affiche et lit les
// touchers directement, comme bootscreen : ni veille, ni barre d'état, ni suivi de l'encre.

#include <stdio.h>
#include <string.h>

#include "buttons.h"
#include "input.h"
#include "lang.h"
#include "timing.h"
#include "touch.h"
#include "ui.h"
#include "update.h"

#define WAIT_MS 5000
#define TITLE_SIZE 88
#define TOP 480
#define CHOSEN 10 // le code de sortie de la première ligne

static char labels[2][UPDATE_VERSION_SIZE + 24];

static struct ui_rect row(int i) {
    int height = UI_ROW_HEIGHT + UI_PAD;
    return (struct ui_rect){UI_MARGIN, TOP + i * (height + UI_GAP), screen.width - 2 * UI_MARGIN, height};
}

static void center(int y, const char *text, int size, int bold) {
    ui_text_center((struct ui_rect){0, y, screen.width, size}, text, size, bold, BLACK);
}

static void draw(int selected, int failed) {
    ui_clear();
    center(TOP - 260, tr("Start Inkcat"), TITLE_SIZE, 1);
    if (failed) center(TOP - 120, tr("The new version did not work."), UI_TEXT, 0);
    for (int i = 0; i < 2; i++) ui_button(row(i), labels[i], i == selected ? UI_FILLED : UI_PLAIN);
    center(row(1).y + row(1).h + UI_PAD, tr("Starts in 5 seconds"), UI_TEXT, 0);
}

static void show(int flash) {
    screen_wait(screen_refresh(0, 0, screen.width, screen.height, WAVEFORM_GC16, flash));
}

// La ligne touchée (au lever du doigt), -1 sinon.
static int touched(void) {
    static struct finger before;
    struct finger f;
    int found = -1;
    while (touch_read(&f)) {
        for (int i = 0; i < 2; i++)
            if (before.down && !f.down && ui_inside(row(i), before.x, before.y)) found = i;
        before = f;
    }
    return found;
}

int main(int argc, char **argv) {
    if (argc < 3 || ui_open() < 0) return 1;
    int failed = argc > 3 && !strcmp(argv[3], "failed"), selected = failed;
    char name[UPDATE_VERSION_SIZE];
    for (int i = 0; i < 2; i++) {
        update_short(argv[1 + i], name, sizeof name);
        snprintf(labels[i], sizeof labels[i], "%s — %s", name, i == 0 ? "current" : "previous");
    }
    draw(selected, failed);
    show(FLASH);
    long end = now_ms() + WAIT_MS;
    while (now_ms() < end) {
        input_wait((int)(end - now_ms()));
        int i = touched();
        if (i >= 0) return CHOSEN + i;
        struct button b;
        while (buttons_read(&b)) {
            if (!b.down) continue;
            if (b.which == BUTTON_FORWARD) return CHOSEN + selected;
            if (b.which != BUTTON_BACK) continue;
            selected = !selected;
            draw(selected, failed);
            show(NO_FLASH);
            end = now_ms() + WAIT_MS;
        }
    }
    return CHOSEN + selected;
}
