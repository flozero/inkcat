#include "media_bar.h"

#include "lang.h"
#include "place_icon.h"
#include "ui.h"

#define PLAY_WIDTH 400

static struct ui_rect button_rect(int top, int button) {
    struct ui_rect play = {UI_MARGIN, top, PLAY_WIDTH, UI_BUTTON_HEIGHT};
    struct ui_rect trash = {screen.width - UI_MARGIN - UI_TOUCH, top, UI_TOUCH, UI_BUTTON_HEIGHT};
    if (button == MEDIA_BAR_PLAY) return play;
    if (button == MEDIA_BAR_DELETE) return trash;
    int x = play.x + play.w + UI_GAP;
    return (struct ui_rect){x, top, trash.x - UI_GAP - x, UI_BUTTON_HEIGHT};
}

void media_bar(int y, const char *play) {
    struct ui_rect trash = button_rect(y, MEDIA_BAR_DELETE);
    ui_play_button(button_rect(y, MEDIA_BAR_PLAY), play);
    ui_button(button_rect(y, MEDIA_BAR_CLOUD), tr("Save to the cloud"), UI_PLAIN);
    ui_button(trash, "", UI_PLAIN);
    delete_icon(trash.x + trash.w / 2, trash.y + trash.h / 2, BLACK);
    for (int button = MEDIA_BAR_PLAY; button <= MEDIA_BAR_DELETE; button++) {
        struct ui_rect r = button_rect(y, button);
        ui_pressable_as(ui_inset(r, -UI_GAP / 2), r, UI_RADIUS);
    }
}

int media_bar_hit(int top, int x, int y) {
    for (int button = MEDIA_BAR_PLAY; button <= MEDIA_BAR_DELETE; button++) {
        if (ui_inside(ui_inset(button_rect(top, button), -UI_GAP / 2), x, y)) return button;
    }
    return MEDIA_BAR_NOTHING;
}
