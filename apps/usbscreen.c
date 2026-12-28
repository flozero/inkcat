// L'écran du mode données : la mémoire est au PC, et « Disconnect » la reprend sans toucher au câble.
//
//   usbscreen DRAPEAU     un toucher sur « Disconnect » crée le fichier DRAPEAU ; start.sh (usb_data) fait le reste
//
// Il tourne pendant que /mnt/onboard est au PC : start.sh le copie dans /tmp avec ses polices, et l'arrête à la fin.
// Il affiche et lit les touchers directement, comme bootmenu : ni veille, ni barre d'état, ni suivi de l'encre.

#include <stdio.h>
#include <unistd.h>

#include "input.h"
#include "lang.h"
#include "touch.h"
#include "ui.h"

#define TITLE_SIZE 72
#define TOP 560
#define BUTTON_WIDTH 480

static struct ui_rect button_rect(void) {
    return (struct ui_rect){(screen.width - BUTTON_WIDTH) / 2, TOP + 300, BUTTON_WIDTH, UI_ROW_HEIGHT};
}

static void center(int y, const char *text, int size, int bold) {
    ui_text_center((struct ui_rect){0, y, screen.width, size}, text, size, bold, BLACK);
}

static void draw(int leaving) {
    struct ui_rect button = button_rect();
    ui_clear();
    center(TOP, tr("Connected to a computer"), TITLE_SIZE, 1);
    if (leaving) {
        center(TOP + 140, tr("Waiting for the computer to finish writing..."), UI_TEXT, 0);
        center(TOP + 140 + 2 * UI_TEXT, tr("Up to a minute. Keep the cable plugged in."), UI_TEXT, 0);
        return;
    }
    center(TOP + 140, tr("The eReader is a USB drive on the computer."), UI_TEXT, 0);
    ui_button(button, tr("Disconnect"), UI_FILLED);
    center(button.y + button.h + UI_PAD, tr("Copied something? Eject it on the computer first."), UI_TEXT, 0);
}

static void show(int flash) {
    screen_wait(screen_refresh(0, 0, screen.width, screen.height, WAVEFORM_GC16, flash));
}

// 1 si le doigt vient de se lever sur le bouton.
static int touched(void) {
    static struct finger before;
    struct finger f;
    int found = 0;
    while (touch_read(&f)) {
        if (before.down && !f.down && ui_inside(button_rect(), before.x, before.y)) found = 1;
        before = f;
    }
    return found;
}

int main(int argc, char **argv) {
    if (argc < 2 || ui_open() < 0) return 1;
    draw(0);
    show(FLASH);
    while (!touched()) input_wait(-1);
    draw(1);
    show(NO_FLASH);
    FILE *f = fopen(argv[1], "w");
    if (!f) return 1;
    fclose(f);
    pause(); // l'écran reste, start.sh nous arrête
    return 0;
}
