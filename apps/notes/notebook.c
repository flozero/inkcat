#include "notebook.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "draw.h"
#include "miniz.h"
#include "paths.h"

static const char *root(void) {
    static char path[600];
    if (!path[0]) path_data(path, sizeof path, "notes");
    return path;
}

static char *file(const struct notebook *n, const char *name, char *out, size_t size) {
    snprintf(out, size, "%s/%s/%s", root(), n->id, name);
    return out;
}

char *notebook_page_path(const struct notebook *n, int page, char *out, size_t size) {
    char name[32];
    snprintf(name, sizeof name, "page-%03d.txt", page + 1);
    return file(n, name, out, size);
}

static int count_pages(const struct notebook *n) {
    char path[700];
    int pages = 0;
    while (access(notebook_page_path(n, pages, path, sizeof path), F_OK) == 0) pages++;
    return pages > 0 ? pages : 1;
}

// Lit notebook.txt (« name … », « modified … »). 0 si le dossier est un carnet.
static int load(struct notebook *n) {
    char path[700], line[300];
    FILE *f = fopen(file(n, "notebook.txt", path, sizeof path), "r");
    if (!f) return -1;
    snprintf(n->name, sizeof n->name, "Note");
    n->modified = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        if (!strncmp(line, "name ", 5)) snprintf(n->name, sizeof n->name, "%.127s", line + 5);
        else if (!strncmp(line, "modified ", 9)) n->modified = atol(line + 9);
    }
    fclose(f);
    n->pages = count_pages(n);
    return 0;
}

static int newest_first(const void *a, const void *b) {
    const struct notebook *x = a, *y = b;
    if (x->modified != y->modified) return x->modified < y->modified ? 1 : -1;
    return strcmp(y->id, x->id);
}

int notebook_list(struct notebook **list) {
    *list = NULL;
    DIR *dir = opendir(root());
    if (!dir) return 0;
    int count = 0, capacity = 0;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (entry->d_name[0] == '.') continue;
        struct notebook n = {0};
        if (strlen(entry->d_name) >= sizeof n.id) continue;
        snprintf(n.id, sizeof n.id, "%.31s", entry->d_name);
        if (load(&n) < 0) continue;
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 16;
            *list = realloc(*list, capacity * sizeof **list);
        }
        (*list)[count++] = n;
    }
    closedir(dir);
    qsort(*list, count, sizeof **list, newest_first);
    return count;
}

void notebook_touch(struct notebook *n) {
    char path[700], temporary[710];
    n->modified = time(NULL);
    file(n, "notebook.txt", path, sizeof path);
    snprintf(temporary, sizeof temporary, "%s.tmp", path);
    FILE *f = fopen(temporary, "w");
    if (!f) {
        perror(temporary);
        return;
    }
    fprintf(f, "name %s\nmodified %ld\n", n->name, (long)n->modified);
    fclose(f);
    rename(temporary, path);
}

int notebook_create(struct notebook *n, const char *name) {
    time_t now = time(NULL);
    char path[700];
    *n = (struct notebook){.pages = 1};
    snprintf(n->name, sizeof n->name, "%s", name);
    // L'id : l'heure, avec un numéro en plus si ce dossier existe déjà.
    for (int i = 0; i < 100; i++) {
        char stamp[24];
        strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", localtime(&now));
        if (i == 0) snprintf(n->id, sizeof n->id, "%s", stamp);
        else snprintf(n->id, sizeof n->id, "%s-%d", stamp, i);
        snprintf(path, sizeof path, "%s/%s", root(), n->id);
        if (mkdir(path, 0755) == 0) break;
    }
    struct page empty = {0};
    if (page_save(&empty, notebook_page_path(n, 0, path, sizeof path)) < 0) return -1;
    notebook_touch(n);
    return 0;
}

int notebook_delete(const struct notebook *n) {
    char path[700];
    snprintf(path, sizeof path, "%s/%s", root(), n->id);
    DIR *dir = opendir(path);
    if (!dir) return -1;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (entry->d_name[0] == '.') continue;
        char inside[1000];
        snprintf(inside, sizeof inside, "%s/%s", path, entry->d_name);
        unlink(inside);
    }
    closedir(dir);
    return rmdir(path);
}

// Renomme la page from en to.
static void move_page(const struct notebook *n, int from, int to) {
    char a[700], b[700];
    rename(notebook_page_path(n, from, a, sizeof a), notebook_page_path(n, to, b, sizeof b));
}

void notebook_insert_page(struct notebook *n, int after) {
    for (int i = n->pages - 1; i > after; i--) move_page(n, i, i + 1);
    char path[700];
    struct page empty = {0};
    page_save(&empty, notebook_page_path(n, after + 1, path, sizeof path));
    n->pages++;
}

void notebook_delete_page(struct notebook *n, int page) {
    char path[700];
    if (n->pages <= 1) {
        struct page empty = {0};
        page_save(&empty, notebook_page_path(n, 0, path, sizeof path));
        return;
    }
    unlink(notebook_page_path(n, page, path, sizeof path));
    for (int i = page + 1; i < n->pages; i++) move_page(n, i, i - 1);
    n->pages--;
}

// La luminosité d'un pixel (0xAABBGGRR) : le surligneur devient un gris clair.
static uint8_t luma(uint32_t c) {
    return (uint8_t)((77 * (c & 0xFF) + 150 * ((c >> 8) & 0xFF) + 29 * ((c >> 16) & 0xFF)) >> 8);
}

// La page dessinée dans des pixels neufs, à l'échelle donnée (à libérer avec free).
static uint32_t *render(const struct page *p, int width, int height) {
    uint32_t *pixels = malloc((size_t)width * height * 4);
    if (!pixels) return NULL;
    struct target t = {pixels, width, width, height, (float)width / PAGE_WIDTH};
    draw_page(&t, p, (struct ui_rect){0, 0, PAGE_WIDTH, PAGE_HEIGHT});
    return pixels;
}

void notebook_save_thumb(const struct notebook *n, const struct page *first) {
    uint32_t *pixels = render(first, THUMB_WIDTH, THUMB_HEIGHT);
    if (!pixels) return;
    char path[700];
    FILE *f = fopen(file(n, "thumb.pgm", path, sizeof path), "wb");
    if (f) {
        fprintf(f, "P5\n%d %d\n255\n", THUMB_WIDTH, THUMB_HEIGHT);
        for (int i = 0; i < THUMB_WIDTH * THUMB_HEIGHT; i++) fputc(luma(pixels[i]), f);
        fclose(f);
    }
    free(pixels);
}

uint8_t *notebook_load_thumb(const struct notebook *n) {
    char path[700];
    FILE *f = fopen(file(n, "thumb.pgm", path, sizeof path), "rb");
    if (!f) return NULL;
    int w = 0, h = 0, max = 0;
    uint8_t *gray = NULL;
    if (fscanf(f, "P5 %d %d %d", &w, &h, &max) == 3 && w == THUMB_WIDTH && h == THUMB_HEIGHT) {
        fgetc(f); // le blanc après l'en-tête
        gray = malloc((size_t)w * h);
        if (gray && fread(gray, 1, (size_t)w * h, f) != (size_t)w * h) {
            free(gray);
            gray = NULL;
        }
    }
    fclose(f);
    return gray;
}

// Le dossier d'export : /mnt/onboard/Notes (sur le PC : à côté de data/, Notes/).
static void export_folder(char *out, size_t size) {
    const char *r = path_root();
    if (!strncmp(r, "/mnt/onboard/", 13)) snprintf(out, size, "/mnt/onboard/Notes");
    else snprintf(out, size, "%s/Notes", r);
    mkdir(out, 0755);
}

int notebook_export(const struct notebook *n, int index, const struct page *p, char *out, size_t size) {
    // Le nom du carnet, sans les caractères qu'un dossier n'accepte pas partout.
    char name[128], folder[600];
    snprintf(name, sizeof name, "%s", n->name);
    for (char *c = name; *c; c++) {
        if (strchr("/\\:*?\"<>|", *c)) *c = '-';
    }
    export_folder(folder, sizeof folder);
    snprintf(out, size, "%s/%s", folder, name);
    mkdir(out, 0755);
    size_t length = strlen(out);
    snprintf(out + length, size - length, "/page-%d.png", index + 1);

    uint32_t *pixels = render(p, PAGE_WIDTH, PAGE_HEIGHT);
    if (!pixels) return -1;
    uint8_t *rgb = (uint8_t *)pixels; // en place : trois octets par pixel (le surligneur en couleur)
    for (int i = 0; i < PAGE_WIDTH * PAGE_HEIGHT; i++) {
        uint32_t c = pixels[i];
        rgb[3 * i] = c & 0xFF, rgb[3 * i + 1] = (c >> 8) & 0xFF, rgb[3 * i + 2] = (c >> 16) & 0xFF;
    }
    size_t png_size = 0;
    void *png = tdefl_write_image_to_png_file_in_memory(rgb, PAGE_WIDTH, PAGE_HEIGHT, 3, &png_size);
    free(pixels);
    if (!png) return -1;
    FILE *f = fopen(out, "wb");
    int ok = f && fwrite(png, 1, png_size, f) == png_size;
    if (f) ok = fclose(f) == 0 && ok;
    mz_free(png);
    return ok ? 0 : -1;
}
