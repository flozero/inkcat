#include "page.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MIN_STEP 2 // un point à moins de 2 pixels du précédent n'apporte rien

int page_add_stroke(struct page *p, int width) {
    if (p->count == p->capacity) {
        p->capacity = p->capacity ? p->capacity * 2 : 64;
        p->strokes = realloc(p->strokes, p->capacity * sizeof *p->strokes);
    }
    p->strokes[p->count] = (struct stroke){.width = width};
    return p->count++;
}

// Ajoute le point, sans condition, et agrandit le rectangle du trait.
static void append(struct stroke *s, int x, int y, int size) {
    if (s->count == s->capacity) {
        s->capacity = s->capacity ? s->capacity * 2 : 64;
        s->points = realloc(s->points, s->capacity * sizeof *s->points);
    }
    s->points[s->count++] = (struct point){x, y, size};
    int pad = s->width * size / 200 + 2; // la moitié de l'épaisseur autour du point
    struct ui_rect r = {x - pad, y - pad, 2 * pad + 1, 2 * pad + 1};
    if (s->count == 1) {
        s->box = r;
        return;
    }
    int left = s->box.x < r.x ? s->box.x : r.x, top = s->box.y < r.y ? s->box.y : r.y;
    int right = s->box.x + s->box.w > r.x + r.w ? s->box.x + s->box.w : r.x + r.w;
    int bottom = s->box.y + s->box.h > r.y + r.h ? s->box.y + s->box.h : r.y + r.h;
    s->box = (struct ui_rect){left, top, right - left, bottom - top};
}

int stroke_add_point(struct stroke *s, int x, int y, int size) {
    if (s->count > 0) {
        struct point last = s->points[s->count - 1];
        int dx = x - last.x, dy = y - last.y;
        if (dx * dx + dy * dy < MIN_STEP * MIN_STEP) return 0;
    }
    append(s, x, y, size);
    return 1;
}

void page_free(struct page *p) {
    for (int i = 0; i < p->count; i++) free(p->strokes[i].points);
    free(p->strokes);
    *p = (struct page){.template = p->template};
}

int page_save(const struct page *p, const char *path) {
    char temporary[600];
    snprintf(temporary, sizeof temporary, "%s.tmp", path);
    FILE *f = fopen(temporary, "w");
    if (!f) {
        perror(temporary);
        return -1;
    }
    fprintf(f, "template %d\n", p->template);
    for (int i = 0; i < p->count; i++) {
        const struct stroke *s = &p->strokes[i];
        if (s->erased || s->count == 0) continue;
        int variable = 0; // une épaisseur qui change : le format « v », sinon « s » comme avant
        for (int j = 0; j < s->count; j++) variable |= s->points[j].size != 100;
        if (s->highlight) variable = 0; // le surligneur : une épaisseur fixe
        fprintf(f, "%s %d %d", s->highlight ? "h" : variable ? "v" : "s", s->width, s->count);
        for (int j = 0; j < s->count; j++) {
            if (variable) fprintf(f, " %d %d %d", s->points[j].x, s->points[j].y, s->points[j].size);
            else fprintf(f, " %d %d", s->points[j].x, s->points[j].y);
        }
        fputc('\n', f);
    }
    // Sur le disque avant de remplacer l'ancienne version.
    int ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(temporary, path) < 0) {
        perror(path);
        return -1;
    }
    return 0;
}

int page_load(struct page *p, const char *path) {
    page_free(p);
    p->template = TEMPLATE_BLANK;
    FILE *f = fopen(path, "r");
    if (!f) return 0; // pas encore de fichier : une page vide
    char word[16];
    while (fscanf(f, "%15s", word) == 1) {
        if (!strcmp(word, "template")) {
            if (fscanf(f, "%d", &p->template) != 1) break;
        } else if (!strcmp(word, "s") || !strcmp(word, "v") || !strcmp(word, "h")) {
            int variable = word[0] == 'v', width, count;
            if (fscanf(f, "%d %d", &width, &count) != 2) break;
            int added = page_add_stroke(p, width); // avant de lire p->strokes, qui peut avoir bougé
            struct stroke *s = &p->strokes[added];
            s->highlight = word[0] == 'h';
            for (int j = 0; j < count; j++) {
                int x, y, size = 100;
                if (fscanf(f, "%d %d", &x, &y) != 2) break;
                if (variable && fscanf(f, "%d", &size) != 1) break;
                append(s, x, y, size); // tous les points, même proches : la page revient comme elle était
            }
        }
    }
    fclose(f);
    return 0;
}
