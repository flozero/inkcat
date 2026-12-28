// Les drives : data/files/drives.json (le mot de passe y est en clair : le fichier n'est lisible que
// par son propriétaire), et le formulaire pour en ajouter ou en changer un.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "cJSON.h"
#include "files.h"
#include "lang.h"
#include "paths.h"
#include "ui.h"
#include "json_file.h"

struct drive drives[DRIVES_MAX];
int drive_count;

static char *file_path(char *out, size_t size) {
    char dir[400];
    snprintf(out, size, "%s/drives.json", path_data(dir, sizeof dir, "files"));
    return out;
}

#define COPY(field, value) snprintf(field, sizeof field, "%s", value)

void drives_load(void) {
    drive_count = 0;
    char path[500];
    cJSON *root = json_read(file_path(path, sizeof path));
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "drives")) {
        if (drive_count == DRIVES_MAX) break;
        struct drive *d = &drives[drive_count++];
        COPY(d->name, json_text(item, "name"));
        COPY(d->url, json_text(item, "url"));
        COPY(d->user, json_text(item, "user"));
        COPY(d->password, json_text(item, "password"));
        COPY(d->token, json_text(item, "google"));
    }
    cJSON_Delete(root);
}

void drives_save(void) {
    cJSON *root = cJSON_CreateObject();
    cJSON *list = cJSON_AddArrayToObject(root, "drives");
    for (int i = 0; i < drive_count; i++) {
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "name", drives[i].name);
        cJSON_AddStringToObject(item, "url", drives[i].url);
        cJSON_AddStringToObject(item, "user", drives[i].user);
        cJSON_AddStringToObject(item, "password", drives[i].password);
        if (drives[i].token[0]) cJSON_AddStringToObject(item, "google", drives[i].token);
        cJSON_AddItemToArray(list, item);
    }
    char *json = cJSON_Print(root);
    cJSON_Delete(root);
    if (!json) return;
    char path[500], partial[520];
    snprintf(partial, sizeof partial, "%s.new", file_path(path, sizeof path));
    FILE *f = fopen(partial, "wb");
    if (f) {
        chmod(partial, 0600);
        int ok = fputs(json, f) >= 0;
        if (fclose(f) == 0 && ok) rename(partial, path);
    }
    free(json);
}

// ---------------------------------------------------------------------------
// Le formulaire
// ---------------------------------------------------------------------------

enum { FIELD_NAME, FIELD_URL, FIELD_USER, FIELD_PASSWORD, FIELDS };
static const char *const labels[FIELDS] = {"Name", "Address", "User", "Password"};
#define FORM_TOP (UI_BAR_HEIGHT + UI_GAP)

static struct ui_rect field_rect(int i) {
    return (struct ui_rect){UI_MARGIN, FORM_TOP + i * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

static struct ui_rect button_rect(int i) { // 0 : Test, 1 : Save
    int width = (screen.width - 2 * UI_MARGIN - UI_GAP) / 2;
    return (struct ui_rect){UI_MARGIN + i * (width + UI_GAP), FORM_TOP + FIELDS * UI_ROW_HEIGHT + 2 * UI_GAP, width,
                            UI_BUTTON_HEIGHT};
}

static char *field(struct drive *d, int i) {
    return i == FIELD_NAME ? d->name : i == FIELD_URL ? d->url : i == FIELD_USER ? d->user : d->password;
}

static size_t field_size(int i) {
    return i == FIELD_NAME ? sizeof drives[0].name : i == FIELD_URL ? sizeof drives[0].url
         : i == FIELD_USER ? sizeof drives[0].user : sizeof drives[0].password;
}

static void draw_form(struct drive *d, int adding) {
    ui_clear();
    ui_title_bar(adding ? tr("Add drive") : tr("Edit drive"), NULL);
    for (int i = 0; i < FIELDS; i++) {
        char value[600];
        if (i == FIELD_PASSWORD && d->password[0]) {
            size_t n = strlen(d->password);
            if (n > 20) n = 20;
            memset(value, '*', n);
            value[n] = 0;
        } else {
            snprintf(value, sizeof value, "%s", field(d, i)[0] ? field(d, i) : tr("Not set"));
        }
        ui_row(field_rect(i), tr(labels[i]), value);
    }
    ui_button(button_rect(0), tr("Test"), UI_PLAIN);
    ui_button(button_rect(1), tr("Save"), UI_FILLED);
    struct ui_rect help = {UI_MARGIN, button_rect(0).y + UI_BUTTON_HEIGHT + 2 * UI_GAP, screen.width - 2 * UI_MARGIN, 400};
    ui_text_wrap(help, "A WebDAV address, for example http://192.168.1.10:8090 (rclone serve webdav), "
                       "https://cloud.example.com/remote.php/dav/files/me/ (Nextcloud) or a NAS.",
                 UI_TEXT_SMALL, 0, 0, BLACK);
}

// Le drive répond-il ? Le dit dans un message.
static void test(struct drive *d) {
    char url[600];
    dav_root(d, url, sizeof url);
    ui_message(tr("Connecting…"));
    struct items found = {0};
    int ok = dav_list(d, url, &found) == 0;
    ui_message_hide();
    char text[400];
    if (ok) snprintf(text, sizeof text, tr_count(found.count, "Connected: %d item", "Connected: %d items"), found.count);
    else snprintf(text, sizeof text, "%s", dav_error);
    items_free(&found);
    ui_say(text, 1500);
}

int drive_form(struct drive *d) {
    struct drive edit = {0};
    int adding = d == NULL;
    if (d) edit = *d;
    else snprintf(edit.url, sizeof edit.url, "http://");
    draw_form(&edit, adding);
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
        for (int i = 0; i < FIELDS; i++) {
            if (!ui_inside(field_rect(i), e.x, e.y)) continue;
            char value[600];
            snprintf(value, sizeof value, "%s", field(&edit, i));
            if (!ui_keyboard(tr(labels[i]), value, field_size(i))) break;
            if (snprintf(field(&edit, i), field_size(i), "%s", value) >= (int)field_size(i)) ui_say(tr("Too long: cut"), 1500);
            draw_form(&edit, adding);
            ui_show((struct ui_rect){0, UI_BAR_HEIGHT, screen.width, screen.height - UI_BAR_HEIGHT});
        }
        int url_ok = !strncmp(edit.url, "http://", 7) ? edit.url[7] != 0 : !strncmp(edit.url, "https://", 8) && edit.url[8];
        if (ui_inside(button_rect(0), e.x, e.y)) {
            if (url_ok) test(&edit);
            else ui_say("The address starts with http:// or https://", 1500);
        }
        if (ui_inside(button_rect(1), e.x, e.y)) {
            if (!edit.name[0]) {
                ui_say(tr("Give the drive a name"), 1500);
                continue;
            }
            if (!url_ok) {
                ui_say("The address starts with http:// or https://", 1500);
                continue;
            }
            if (adding) {
                if (drive_count == DRIVES_MAX) {
                    ui_say(tr("Too many drives"), 1500);
                    continue;
                }
                d = &drives[drive_count++];
            }
            *d = edit;
            drives_save();
            return 1;
        }
    }
}
