#include "resume.h"

#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "draw.h"
#include "json_file.h"
#include "paths.h"
#include "recent.h"
#include "settings.h"
#include "update_row.h"
#include "wifi.h"

#define CARD_HEIGHT 280
#define NEWS_ROWS 3
#define CHECK_EVERY (24 * 3600) // les nouveaux chapitres, en secondes : une fois par jour
#define CHECK_RETRY 3600        // après un échec

struct news {
    char source[16], id[256], title[256];
    int count;      // les nouveaux chapitres
    long last_read; // la série
};

static int top;
static struct recent recent;
static const char *recent_app; // celle de la dernière lecture : mangas ou livres, NULL si aucune
static struct news news[NEWS_ROWS];
static int news_count;

// 1 si l'app est là, et pas éteinte dans Settings → Apps.
static int available(const char *app) {
    char path[512];
    return !app_hidden(app) && access(path_join(path, sizeof path, "bin", app), X_OK) == 0;
}

// ---------------------------------------------------------------------------
// Les données
// ---------------------------------------------------------------------------

static void load_recent(void) {
    static const char *apps[] = {"mangas", "livres"};
    recent_app = NULL;
    for (int i = 0; i < 2; i++) {
        struct recent r;
        if (!available(apps[i]) || !recent_load(apps[i], &r)) continue;
        if (recent_app && r.when <= recent.when) continue;
        recent = r;
        recent_app = apps[i];
    }
}

static cJSON *read_mangas(const char *name) {
    char dir[512], path[600];
    snprintf(path, sizeof path, "%s/%s", path_data(dir, sizeof dir, "mangas"), name);
    return json_read(path);
}

// Le nombre de chapitres de la série n : celui de la bibliothèque, ou celui trouvé depuis (news.json).
static int total_chapters(const struct news *n, const cJSON *series, const cJSON *found) {
    int total = (int)json_number(series, "total");
    const cJSON *item;
    cJSON_ArrayForEach(item, found) {
        if (strcmp(json_text(item, "id"), n->id) || strcmp(json_text(item, "source"), n->source)) continue;
        if ((int)json_number(item, "total") > total) total = (int)json_number(item, "total");
    }
    return total;
}

// Garde n parmi les séries montrées : les dernières lues d'abord.
static void add_news(const struct news *n) {
    int i = news_count;
    while (i > 0 && news[i - 1].last_read < n->last_read) i--;
    if (i == NEWS_ROWS) return;
    if (news_count < NEWS_ROWS) news_count++;
    memmove(&news[i + 1], &news[i], (news_count - 1 - i) * sizeof *news);
    news[i] = *n;
}

// Les nouveaux chapitres : ceux d'après « seen », le nombre de chapitres quand on a ouvert la série.
static void load_news(void) {
    memset(news, 0, sizeof news);
    news_count = 0;
    if (!available("mangas")) return;
    cJSON *library = read_mangas("library.json"), *found = read_mangas("news.json");
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(library, "series")) {
        if (!json_number(item, "in_library")) continue;
        struct news n = {.last_read = (long)json_number(item, "last_read")};
        snprintf(n.source, sizeof n.source, "%s", json_text(item, "source"));
        snprintf(n.id, sizeof n.id, "%s", json_text(item, "id"));
        snprintf(n.title, sizeof n.title, "%s", json_text(item, "title"));
        // Une bibliothèque d'avant « seen » : ce qu'elle connaît déjà n'est pas nouveau.
        int seen = (int)json_number(item, cJSON_HasObjectItem(item, "seen") ? "seen" : "total");
        n.count = total_chapters(&n, item, found) - seen;
        if (n.count > 0) add_news(&n);
    }
    cJSON_Delete(library);
    cJSON_Delete(found);
}

void resume_load(void) {
    load_recent();
    load_news();
}

// ---------------------------------------------------------------------------
// Dessin
// ---------------------------------------------------------------------------

struct ui_rect resume_rect(void) {
    return (struct ui_rect){0, top, screen.width, update_row_rect().y - UI_HAIRLINE - top}; // la ligne du bas : une mise à jour
}

static struct ui_rect card_rect(void) {
    return (struct ui_rect){UI_MARGIN, top, screen.width - 2 * UI_MARGIN, CARD_HEIGHT};
}

static struct ui_rect news_rect(int i) {
    int y = top + (recent_app ? CARD_HEIGHT : 0) + i * UI_ROW_HEIGHT;
    return (struct ui_rect){UI_MARGIN, y, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

void resume_draw(int y) {
    top = y;
    ui_fill(resume_rect(), WHITE);
    if (recent_app) draw_cover(ui_continue(card_rect(), recent.title, recent.detail), recent.cover, recent.title);
    for (int i = 0; i < news_count; i++) {
        char text[40];
        snprintf(text, sizeof text, "%d new chapter%s", news[i].count, news[i].count > 1 ? "s" : "");
        ui_row(news_rect(i), news[i].title, text);
    }
}

// ---------------------------------------------------------------------------
// La recherche en fond
// ---------------------------------------------------------------------------

static pid_t check;       // le programme qui cherche (0 : aucun)
static time_t next_check; // pas avant

static void start_check(void) {
    if (time(NULL) < next_check || !available("mangas") || wifi_offline()) return;
    char path[512];
    path_join(path, sizeof path, "bin", "mangas");
    fflush(stdout);
    check = fork();
    if (check == 0) {
        execl(path, "mangas", "--check", (char *)NULL);
        _exit(127);
    }
    if (check < 0) check = 0;
    next_check = time(NULL) + CHECK_RETRY;
}

int resume_tick(void) {
    int status;
    if (!check) start_check();
    if (!check || waitpid(check, &status, WNOHANG) != check) return 0;
    check = 0;
    int ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    printf("nouveaux chapitres : %s\n", ok ? "cherchés" : "échec");
    fflush(stdout);
    if (!ok) return 0;
    next_check = time(NULL) + CHECK_EVERY;
    struct news before[NEWS_ROWS];
    memcpy(before, news, sizeof before);
    int had_card = recent_app != NULL;
    resume_load();
    if (had_card == (recent_app != NULL) && !memcmp(before, news, sizeof before)) return 0;
    resume_draw(top);
    return 1;
}

// ---------------------------------------------------------------------------
// Les touchers
// ---------------------------------------------------------------------------

char *const *resume_tap(int x, int y) {
    static char *command[5];
    memset(command, 0, sizeof command);
    if (recent_app && ui_inside(card_rect(), x, y)) {
        command[0] = (char *)recent_app;
        command[1] = "--continue";
        return command;
    }
    for (int i = 0; i < news_count; i++) {
        if (!ui_inside(news_rect(i), x, y)) continue;
        command[0] = "mangas";
        command[1] = "--series";
        command[2] = news[i].source;
        command[3] = news[i].id;
        return command;
    }
    return NULL;
}
