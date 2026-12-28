#include "speech.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lang.h"
#include "net.h"
#include "pcm_out.h"
#include "server.h"
#include "timing.h"

#define HZ 24000
#define QUEUE 48          // les phrases gardées (un anneau)
#define AHEAD_TEXT 12     // les phrases découpées d'avance
#define AHEAD_VOICE 4     // les voix demandées d'avance
#define MAX_TEXT 600      // une phrase plus longue est coupée à un espace
#define GAP_MS 180        // le silence entre deux phrases
#define WAIT_MS 40        // le silence écrit en attendant une voix
#define LATENCY_MS 450    // le son écrit met ce temps à sortir
#define MAX_FAILS 3       // les voix ratées de suite avant d'abandonner
#define TIMELINE 256

enum { EMPTY, QUEUED, FETCHING, READY, FAILED };

struct sentence {
    char text[MAX_TEXT + 8];
    int unit, from, to;
    fz_location page;
    short *pcm;
    long samples;
    int state;
};

static struct {
    pthread_mutex_t lock;
    pthread_cond_t wake;
    pthread_t fetcher, writer;
    int running, stop;
    struct sentence q[QUEUE];
    long made;    // les phrases découpées (seq de la prochaine)
    long first;   // la première de cette lecture
    long writing; // la phrase que le fil d'écriture joue (ou attend)
    int text_done; // le livre est découpé jusqu'au bout
    int finished;  // tout est joué
    // Le découpage : la page et le caractère où reprendre.
    fz_location cursor;
    int cursor_char;
    // Ce qui a été écrit : (échantillon de départ, phrase) ; -1 : du silence d'attente.
    struct { long at, seq; } timeline[TIMELINE];
    long marks;
    long written; // les échantillons écrits
    long first_write_ms;
    char error[160];
} s = {.lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER};

const char *speech_error(void) {
    return s.error;
}

int speech_active(void) {
    return s.running;
}

// ---------------------------------------------------------------------------
// Le découpage en phrases (le fil principal)
// ---------------------------------------------------------------------------

static void add_utf8(char *out, size_t *n, int c) {
    if (*n + 4 >= MAX_TEXT + 4) return;
    if (c < 0x80) out[(*n)++] = (char)c;
    else if (c < 0x800) out[(*n)++] = (char)(0xC0 | c >> 6), out[(*n)++] = (char)(0x80 | (c & 0x3F));
    else if (c < 0x10000) {
        out[(*n)++] = (char)(0xE0 | c >> 12), out[(*n)++] = (char)(0x80 | (c >> 6 & 0x3F));
        out[(*n)++] = (char)(0x80 | (c & 0x3F));
    } else {
        out[(*n)++] = (char)(0xF0 | c >> 18), out[(*n)++] = (char)(0x80 | (c >> 12 & 0x3F));
        out[(*n)++] = (char)(0x80 | (c >> 6 & 0x3F)), out[(*n)++] = (char)(0x80 | (c & 0x3F));
    }
}

// La ligne de i finit loin du bord droit (une fin de paragraphe, un titre, une ligne de code).
static int short_line(const struct doc_text *t, int i, float right) {
    return t->chars[i].box.x1 < right - (right - t->chars[0].box.x0) * 0.25f;
}

// La ligne qui commence à i n'est que du code (une police à chasse fixe) : un bloc de code ou un tableau,
// pas lus (le code dans une phrase, si).
static int code_line(const struct doc_text *t, int i) {
    int any = 0;
    for (int k = i; k < t->count && t->chars[k].line == t->chars[i].line; k++) {
        if (t->chars[k].c == ' ') continue;
        if (!t->chars[k].mono) return 0;
        any = 1;
    }
    return any;
}

// Découpe la phrase suivante dans *out (0 : le livre est fini).
static int next_sentence(struct sentence *out) {
    char text[MAX_TEXT + 8];
    size_t n = 0;
    int from = -1, to = -1, unit = -1;
    fz_location page = s.cursor;
    for (;;) {
        const struct doc_text *t = doc_text(s.cursor);
        if (s.cursor_char >= t->count) { // la page suivante, dans le même chapitre
            fz_location next = s.cursor;
            if (!doc_next(&next)) {
                if (n) break;
                return 0;
            }
            int same = doc_unit(next) == doc_unit(s.cursor);
            s.cursor = next, s.cursor_char = 0;
            if (!same && n) break; // une phrase ne passe pas d'un chapitre à l'autre
            if (n && text[n - 1] != ' ') text[n++] = ' ';
            continue;
        }
        static const struct doc_char *measured;
        static float right;
        if (measured != t->chars) { // le bord droit du texte de la page
            right = 0;
            for (int k = 0; k < t->count; k++) right = t->chars[k].box.x1 > right ? t->chars[k].box.x1 : right;
            measured = t->chars;
        }
        int i = s.cursor_char;
        if ((i == 0 || t->chars[i - 1].line != t->chars[i].line) && code_line(t, i)) {
            if (n) break; // la phrase finit avant le code
            while (s.cursor_char < t->count && t->chars[s.cursor_char].line == t->chars[i].line) s.cursor_char++;
            continue;
        }
        s.cursor_char++;
        const struct doc_char *c = &t->chars[i];
        int last_on_line = i + 1 >= t->count || t->chars[i + 1].line != c->line;
        if (c->offset < 0 && c->c == '-' && last_on_line) continue; // la coupure d'un mot : recollé
        if (from < 0 && (c->c == ' ' || c->offset < 0)) continue;  // pas d'espace au début
        if (from < 0) from = c->offset, unit = doc_unit(s.cursor), page = s.cursor;
        add_utf8(text, &n, c->c);
        if (c->offset >= 0) to = c->offset + 1;
        int ends = c->c == '.' || c->c == '!' || c->c == '?' || c->c == ':' || c->c == ';';
        if (ends && (last_on_line || t->chars[i + 1].c == ' ')) break;
        if (last_on_line) {
            int hyphen = c->c == '-' && c->offset < 0;
            if (short_line(t, i, right)) break; // la fin d'un paragraphe ou d'un titre
            if (i + 1 < t->count) { // la ligne d'après dans une autre taille : un titre, avant ou après
                float h0 = c->box.y1 - c->box.y0, h1 = t->chars[i + 1].box.y1 - t->chars[i + 1].box.y0;
                if (h1 > h0 * 1.2f || h0 > h1 * 1.2f) break;
            }
            if (!hyphen) text[n++] = ' ';
        }
        if (n >= MAX_TEXT - 40 && c->c == ' ') break; // trop long : coupé à un espace
    }
    while (n && text[n - 1] == ' ') n--;
    text[n] = 0;
    memcpy(out->text, text, n + 1);
    out->unit = unit, out->from = from, out->to = to, out->page = page;
    return 1;
}

int speech_feed(void) {
    if (!s.running) return s.finished ? 1 : -1;
    for (;;) {
        pthread_mutex_lock(&s.lock);
        int room = !s.text_done && s.made - s.writing < AHEAD_TEXT;
        pthread_mutex_unlock(&s.lock);
        if (!room) break;
        struct sentence next;
        int got = next_sentence(&next);
        pthread_mutex_lock(&s.lock);
        if (!got) {
            s.text_done = 1;
        } else {
            struct sentence *slot = &s.q[s.made % QUEUE];
            free(slot->pcm);
            *slot = next;
            slot->pcm = NULL, slot->samples = 0;
            slot->state = next.text[0] ? QUEUED : READY; // rien à dire (une image) : passé
            s.made++;
        }
        pthread_cond_broadcast(&s.wake);
        pthread_mutex_unlock(&s.lock);
    }
    if (s.finished) return 1;
    return s.stop ? -1 : 0;
}

// ---------------------------------------------------------------------------
// Les voix (le fil qui les demande)
// ---------------------------------------------------------------------------

static void *fetch_loop(void *unused) {
    (void)unused;
    char base[400], auth[460], url[500];
    if (server_address(base, sizeof base, auth, sizeof auth) < 0) {
        snprintf(s.error, sizeof s.error, tr("No server: set its address in Settings"));
        return NULL;
    }
    snprintf(url, sizeof url, "%s/api/tts", base);
    int fails = 0;
    pthread_mutex_lock(&s.lock);
    while (!s.stop) {
        long seq = -1;
        for (long k = s.writing; k < s.made && k < s.writing + AHEAD_VOICE; k++) {
            if (s.q[k % QUEUE].state == QUEUED) {
                seq = k;
                break;
            }
        }
        if (seq < 0) {
            pthread_cond_wait(&s.wake, &s.lock);
            continue;
        }
        struct sentence *slot = &s.q[seq % QUEUE];
        slot->state = FETCHING;
        char text[MAX_TEXT + 8];
        memcpy(text, slot->text, sizeof text);
        pthread_mutex_unlock(&s.lock);

        char headers[600];
        snprintf(headers, sizeof headers, "%s%sContent-Type: text/plain; charset=utf-8\r\n", auth, auth[0] ? "\r\n" : "");
        struct net_response response = {0};
        long start = now_ms();
        int ok = net_request("POST", url, headers, text, 8 << 20, &response) == 0 && response.status == 200;
        printf("voix %ld : %zu octets en %ld ms (%d) « %.60s »\n", seq, response.size, now_ms() - start, response.status, text);
        fflush(stdout);
        short *pcm = NULL;
        long samples = 0;
        if (ok && response.size >= 2) {
            pcm = malloc(response.size);
            if (pcm) memcpy(pcm, response.body, response.size), samples = (long)(response.size / 2);
        }
        if (!ok) {
            if (response.status > 0) snprintf(s.error, sizeof s.error, tr("Voice: HTTP %d"), response.status);
            else snprintf(s.error, sizeof s.error, tr("Voice: %s"), net_error());
        }
        net_free(&response);

        pthread_mutex_lock(&s.lock);
        if (slot->state == FETCHING && !s.stop) {
            slot->pcm = pcm, slot->samples = samples;
            slot->state = pcm ? READY : FAILED;
            pcm = NULL;
        }
        free(pcm);
        fails = ok ? 0 : fails + 1;
        if (fails >= MAX_FAILS) s.stop = 1;
        else if (ok) s.error[0] = 0;
        pthread_cond_broadcast(&s.wake);
    }
    pthread_mutex_unlock(&s.lock);
    return NULL;
}

// ---------------------------------------------------------------------------
// Le son (le fil qui écrit)
// ---------------------------------------------------------------------------

static void mark(long seq) {
    long k = s.marks++ % TIMELINE;
    s.timeline[k].at = s.written, s.timeline[k].seq = seq;
}

static int write_samples(struct pcm_out *out, const short *pcm, long count) {
    if (pcm_write(out, pcm, (size_t)count * 2) < 0) return -1;
    if (!s.first_write_ms) s.first_write_ms = now_ms();
    s.written += count;
    return 0;
}

static void *write_loop(void *unused) {
    (void)unused;
    static short silence[HZ * GAP_MS / 1000];
    struct pcm_out out;
    if (pcm_open(&out, HZ, 1) < 0) {
        snprintf(s.error, sizeof s.error, tr("No sound output"));
        s.stop = 1;
        return NULL;
    }
    long waiting = -2; // la phrase attendue déjà marquée comme silence
    while (!s.stop) {
        pthread_mutex_lock(&s.lock);
        long seq = s.writing;
        int state = seq < s.made ? s.q[seq % QUEUE].state : EMPTY;
        int done = s.text_done && seq >= s.made;
        pthread_mutex_unlock(&s.lock);
        if (done) {
            s.finished = 1;
            break;
        }
        if (state == READY || state == FAILED) {
            struct sentence *slot = &s.q[seq % QUEUE];
            mark(seq);
            for (long at = 0; at < slot->samples && !s.stop;) { // par morceaux : l'arrêt reste rapide
                long count = slot->samples - at < 2400 ? slot->samples - at : 2400;
                if (write_samples(&out, slot->pcm + at, count) < 0) s.stop = 1;
                at += count;
            }
            if (slot->samples && !s.stop) write_samples(&out, silence, (long)(sizeof silence / 2));
            pthread_mutex_lock(&s.lock);
            s.writing = seq + 1;
            pthread_cond_broadcast(&s.wake);
            pthread_mutex_unlock(&s.lock);
            continue;
        }
        if (waiting != seq) mark(-1), waiting = seq; // la voix n'est pas là : du silence en attendant
        if (write_samples(&out, silence, HZ * WAIT_MS / 1000) < 0) s.stop = 1;
    }
    pcm_close(&out, s.finished);
    return NULL;
}

// ---------------------------------------------------------------------------
// Commencer, arrêter, où on en est
// ---------------------------------------------------------------------------

int speech_start(fz_location l, int from) {
    if (s.running) speech_stop();
    s.error[0] = 0;
    char base[400], auth[460];
    if (server_address(base, sizeof base, auth, sizeof auth) < 0) {
        snprintf(s.error, sizeof s.error, tr("No server: set its address in Settings"));
        return -1;
    }
    for (int k = 0; k < QUEUE; k++) free(s.q[k].pcm), s.q[k].pcm = NULL, s.q[k].state = EMPTY;
    s.made = s.first = s.writing = 0;
    s.text_done = s.finished = s.stop = 0;
    s.cursor = l, s.cursor_char = 0;
    if (from >= 0) { // la phrase où on s'était arrêté
        const struct doc_text *t = doc_text(l);
        while (s.cursor_char < t->count && (t->chars[s.cursor_char].offset < from)) s.cursor_char++;
    }
    s.marks = 0, s.written = 0, s.first_write_ms = 0;
    s.running = 1;
    speech_feed();
    pthread_create(&s.fetcher, NULL, fetch_loop, NULL);
    pthread_create(&s.writer, NULL, write_loop, NULL);
    return 0;
}

void speech_stop(void) {
    if (!s.running) return;
    pthread_mutex_lock(&s.lock);
    s.stop = 1;
    pthread_cond_broadcast(&s.wake);
    pthread_mutex_unlock(&s.lock);
    pthread_join(s.writer, NULL);
    pthread_join(s.fetcher, NULL); // une demande en cours finit d'abord (au plus le délai du réseau)
    s.running = 0;
}

int speech_current(struct spoken *out) {
    if (!s.running || !s.first_write_ms) return 0;
    long played = (now_ms() - s.first_write_ms - LATENCY_MS) * (HZ / 1000);
    if (played > s.written) played = s.written;
    long seq = -1;
    long oldest = s.marks > TIMELINE ? s.marks - TIMELINE : 0;
    for (long k = s.marks - 1; k >= oldest; k--) {
        if (s.timeline[k % TIMELINE].at <= played) {
            seq = s.timeline[k % TIMELINE].seq;
            if (seq < 0 && k > oldest) seq = s.timeline[(k - 1) % TIMELINE].seq; // l'attente : la phrase d'avant
            break;
        }
    }
    if (seq < 0 || seq < s.made - QUEUE) return 0;
    const struct sentence *q = &s.q[seq % QUEUE];
    out->unit = q->unit, out->from = q->from, out->to = q->to, out->page = q->page, out->seq = seq;
    return 1;
}
