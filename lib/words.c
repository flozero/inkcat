#include "words.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_file.h"
#include "paths.h"

#define COPY(field, value) snprintf(field, sizeof field, "%s", value)

static char *file_path(char *out, size_t size) {
    char dir[512];
    snprintf(out, size, "%s/words.json", path_data(dir, sizeof dir, "livres"));
    return out;
}

struct word *words_load(int *count) {
    char path[600];
    cJSON *root = json_read(file_path(path, sizeof path));
    struct word *words = calloc(cJSON_GetArraySize(root) + 1, sizeof *words);
    const cJSON *item;
    *count = 0;
    cJSON_ArrayForEach(item, root) {
        if (!words) break;
        struct word *w = &words[(*count)++];
        COPY(w->word, json_text(item, "word"));
        COPY(w->meaning, json_text(item, "meaning"));
        COPY(w->sentence, json_text(item, "sentence"));
        COPY(w->book, json_text(item, "book"));
        w->known = (int)json_number(item, "known");
    }
    cJSON_Delete(root);
    return words;
}

void words_save(const struct word *words, int count) {
    cJSON *root = cJSON_CreateArray();
    for (int i = 0; i < count; i++) {
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "word", words[i].word);
        cJSON_AddStringToObject(item, "meaning", words[i].meaning);
        cJSON_AddStringToObject(item, "sentence", words[i].sentence);
        cJSON_AddStringToObject(item, "book", words[i].book);
        cJSON_AddNumberToObject(item, "known", words[i].known);
        cJSON_AddItemToArray(root, item);
    }
    char path[600];
    json_write(file_path(path, sizeof path), root);
}

void words_add(const struct word *w) {
    int count;
    struct word *words = words_load(&count); // il a une place de plus
    if (!words) return;
    int i = 0;
    while (i < count && strcmp(words[i].word, w->word)) i++;
    if (i == count) count++;
    memmove(&words[1], &words[0], i * sizeof *words);
    words[0] = *w;
    words_save(words, count);
    free(words);
}
