/* Conductor - replay of kept pieces. See player.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <dirent.h>
#include "player.h"

typedef struct { double t; long tick; int kind, sec, note, vel; int text; } PEv;   /* kind: 0 note, 1 marker, 2 text, 3 tempo, 4 meter */
static PEv *ev; static int nev;
static char *pool; static int pool_n, pool_cap;
static int ppq = 480;
static char programme[48] = "Kept piece";
static double length_s;
static int idx; static double start_t, now_rel;
static int sounding[NSECT][128];
static double activity[NSECT];
static int used[NSECT];
static double last_note_t[NSECT];
static ScoreNote score[SCORE_N]; static int score_head;
static char key_txt[40], chord[16], next_chord[16];
static int movement = 1, movements = 1, meter = 4, free_time;
static double tempo = 120, tempo_t = 0; static long tempo_tick = 0;
static int cue_section = -1; static double cue_t = -10;
static EmitFn emit_fn; static void *emit_ud;
static double intensity;

void player_set_emit(EmitFn emit, void *ud) { emit_fn = emit; emit_ud = ud; }
double player_length(void) { return length_s; }

static int cmp_title(const void *a, const void *b) { return strcmp(((const LibItem *)b)->file, ((const LibItem *)a)->file); }

int player_list(const char *dir, LibItem *items, int max)
{
    /* read every name, sort newest first, then keep the first max */
    DIR *d = opendir(dir);
    if (!d) return 0;
    int n = 0, cap = 64;
    LibItem *all = malloc(sizeof(LibItem) * cap);
    struct dirent *e;
    while (all && (e = readdir(d))) {
        int l = (int)strlen(e->d_name);
        if (l < 5 || strcmp(e->d_name + l - 4, ".mid")) continue;
        if (n == cap) { LibItem *na = realloc(all, sizeof(LibItem) * cap * 2); if (!na) break; all = na; cap *= 2; }
        snprintf(all[n].file, sizeof(all[n].file), "%s", e->d_name);
        snprintf(all[n].title, sizeof(all[n].title), "%.*s", l - 4 > 63 ? 63 : l - 4, e->d_name);
        char *sh = strstr(all[n].title, "sharp");   /* file names spell out sharps; show them as # */
        if (sh) { sh[0] = '#'; memmove(sh + 1, sh + 5, strlen(sh + 5) + 1); }
        n++;
    }
    closedir(d);
    if (!all) return 0;
    qsort(all, n, sizeof(LibItem), cmp_title);
    if (n > max) n = max;
    memcpy(items, all, sizeof(LibItem) * n);
    free(all);
    return n;
}

static int pool_add(const unsigned char *s, int len)
{
    if (pool_n + len + 1 > pool_cap) {
        pool_cap = (pool_cap ? pool_cap * 2 : 4096) + len;
        pool = realloc(pool, pool_cap);
    }
    memcpy(pool + pool_n, s, len); pool[pool_n + len] = 0;
    pool_n += len + 1;
    return pool_n - len - 1;
}

static void add_ev(PEv e)
{
    static int cap;
    if (nev == cap) { cap = cap ? cap * 2 : 4096; ev = realloc(ev, sizeof(PEv) * cap); }
    ev[nev++] = e;
}

static unsigned rd32(const unsigned char *p) { return (unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static int cmp_ev(const void *a, const void *b)
{
    const PEv *x = a, *y = b;
    if (x->tick != y->tick) return x->tick < y->tick ? -1 : 1;
    int kx = x->kind ? 0 : x->vel == 0 ? 1 : 2, ky = y->kind ? 0 : y->vel == 0 ? 1 : 2;
    return kx - ky;
}

int player_load(const char *path, const int channels[NSECT])
{
    nev = 0; pool_n = 0; length_s = 0;
    snprintf(programme, sizeof(programme), "Kept piece");
    memset(used, 0, sizeof(used));
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 14 || sz > 8 * 1024 * 1024) { fclose(f); return 0; }
    unsigned char *d = malloc(sz);
    if (!d || fread(d, 1, sz, f) != (size_t)sz) { fclose(f); free(d); return 0; }
    fclose(f);
    if (memcmp(d, "MThd", 4)) { free(d); return 0; }
    int ntr = d[10] << 8 | d[11];
    ppq = d[12] << 8 | d[13];
    if (ppq <= 0 || ppq > 0x7FFF) ppq = 480;
    long i = 8 + rd32(d + 4);
    for (int tr = 0; tr < ntr && i + 8 <= sz; tr++) {
        if (memcmp(d + i, "MTrk", 4)) break;
        long len = rd32(d + i + 4), j = i + 8, end = j + len;
        if (end > sz) end = sz;
        long tick = 0; int run = 0;
        while (j < end) {
            unsigned v = 0; int c;
            do { c = d[j++]; v = (v << 7) | (c & 0x7F); } while ((c & 0x80) && j < end);
            tick += v;
            if (j >= end) break;
            int st = d[j];
            if (st == 0xFF) {
                int type = d[j + 1]; j += 2;
                unsigned l = 0; do { c = d[j++]; l = (l << 7) | (c & 0x7F); } while ((c & 0x80) && j < end);
                if (j + (long)l > end) break;
                const unsigned char *m = d + j;
                if (type == 0x03 && tr == 0 && l > 12 && !memcmp(m, "Conductor - ", 12))
                    snprintf(programme, sizeof(programme), "%.*s", (int)l - 12, m + 12);
                else if (type == 0x06) add_ev((PEv){ 0, tick, 1, 0, 0, 0, pool_add(m, l) });
                else if (type == 0x01) add_ev((PEv){ 0, tick, 2, 0, 0, 0, pool_add(m, l) });
                else if (type == 0x51 && l == 3) add_ev((PEv){ 0, tick, 3, 0, (int)(m[0] << 16 | m[1] << 8 | m[2]), 0, -1 });
                else if (type == 0x58 && l >= 1) add_ev((PEv){ 0, tick, 4, 0, m[0], 0, -1 });
                j += l;
                continue;
            }
            if (st == 0xF0 || st == 0xF7) {   /* sysex: skip */
                j++; unsigned l = 0; do { c = d[j++]; l = (l << 7) | (c & 0x7F); } while ((c & 0x80) && j < end);
                j += l; continue;
            }
            if (st & 0x80) { run = st; j++; }
            int hi = run & 0xF0, ch = (run & 15) + 1;
            int a = d[j], b = (hi == 0xC0 || hi == 0xD0) ? 0 : d[j + 1];
            j += (hi == 0xC0 || hi == 0xD0) ? 1 : 2;
            if (hi == 0x90 || hi == 0x80) {
                int sec = -1;
                for (int s = 0; s < NSECT; s++) if (channels[s] == ch) { sec = s; break; }
                if (sec < 0) sec = tr >= 1 && tr <= NSECT ? tr - 1 : 0;
                int vel = hi == 0x90 ? b : 0;
                add_ev((PEv){ 0, tick, 0, sec, a & 127, vel, -1 });
                if (vel) used[sec] = 1;
            }
        }
        i = 8 + i + len;
    }
    free(d);
    qsort(ev, nev, sizeof(PEv), cmp_ev);
    /* ticks -> seconds */
    double us = 500000, t = 0; long last = 0;
    for (int k = 0; k < nev; k++) {
        t += (ev[k].tick - last) * us / 1e6 / ppq; last = ev[k].tick;
        ev[k].t = t;
        if (ev[k].kind == 3 && ev[k].note > 0) us = ev[k].note;
    }
    length_s = t;
    printf("replay: %s, %d events, %.1f min\n", programme, nev, length_s / 60);
    return nev > 0;
}

static void set_text(const char *s)
{
    if (!strncmp(s, "key ", 4)) snprintf(key_txt, sizeof(key_txt), "%s", s + 4);
    else if (!strcmp(s, "free time")) free_time = 1;
}

static void find_next_chord(int from)
{
    next_chord[0] = 0;
    for (int k = from; k < nev; k++)
        if (ev[k].kind == 1 && strncmp(pool + ev[k].text, "movement", 8)) { snprintf(next_chord, sizeof(next_chord), "%s", pool + ev[k].text); return; }
}

void player_start(double now)
{
    start_t = now; idx = 0; now_rel = 0;
    memset(sounding, 0, sizeof(sounding)); memset(activity, 0, sizeof(activity));
    memset(score, 0, sizeof(score)); score_head = 0;
    key_txt[0] = chord[0] = next_chord[0] = 0;
    movement = movements = 1; meter = 4; free_time = 0;
    tempo = 120; tempo_t = 0; tempo_tick = 0;
    for (int s = 0; s < NSECT; s++) last_note_t[s] = -100;
    intensity = 0.3;
}

int player_update(double now)
{
    double dt = now - start_t - now_rel;
    if (dt < 0) dt = 0;
    now_rel = now - start_t;
    while (idx < nev && ev[idx].t <= now_rel) {
        PEv *e = &ev[idx++];
        switch (e->kind) {
        case 0:
            if (e->vel) {
                if (now_rel - last_note_t[e->sec] > 4) { cue_section = e->sec; cue_t = now; }
                last_note_t[e->sec] = now_rel;
                if (sounding[e->sec][e->note]) emit_fn(emit_ud, 0, e->sec, e->note, 0); else sounding[e->sec][e->note] = 1;
                emit_fn(emit_ud, 1, e->sec, e->note, e->vel);
                activity[e->sec] = fmin(1, activity[e->sec] + 0.35 + 0.6 * e->vel / 127.0);
                score[score_head] = (ScoreNote){ now, e->note, e->sec };
                score_head = (score_head + 1) % SCORE_N;
            } else if (sounding[e->sec][e->note]) {
                sounding[e->sec][e->note] = 0;
                emit_fn(emit_ud, 0, e->sec, e->note, 0);
            }
            break;
        case 1: {
            const char *s = pool + e->text;
            int a, b;
            if (sscanf(s, "movement %d of %d", &a, &b) == 2) { movement = a; movements = b; }
            else { snprintf(chord, sizeof(chord), "%s", s); find_next_chord(idx); }
            break; }
        case 2: set_text(pool + e->text); break;
        case 3: tempo = 60000000.0 / (e->note > 0 ? e->note : 500000); tempo_t = e->t; tempo_tick = e->tick; break;
        case 4: meter = e->note; break;
        }
    }
    double sum = 0;
    for (int s = 0; s < NSECT; s++) { activity[s] *= exp(-dt * 1.2); sum += activity[s]; }
    intensity += (fmin(1, 0.15 + sum / 2.5) - intensity) * fmin(1, dt * 0.5);
    return idx < nev;
}

void player_stop(void)
{
    for (int s = 0; s < NSECT; s++) for (int n = 0; n < 128; n++)
        if (sounding[s][n]) { sounding[s][n] = 0; emit_fn(emit_ud, 0, s, n, 0); }
}

void player_view(ComposerView *v)
{
    memset(v, 0, sizeof(*v));
    int p = composer_find(programme);
    composer_look(p < 0 ? 0 : p, &v->palette, &v->backdrop);
    v->programme = programme;
    v->programme_index = p < 0 ? 0 : p; v->nprogrammes = composer_count();
    /* "D lydian" -> key "D", mode "lydian" */
    static char mode[32];
    const char *sp = strchr(key_txt, ' ');
    if (sp) { snprintf(v->key, sizeof(v->key), "%.*s", (int)(sp - key_txt) > 7 ? 7 : (int)(sp - key_txt), key_txt); snprintf(mode, sizeof(mode), "%s", sp + 1); }
    else { snprintf(v->key, sizeof(v->key), "%.7s", key_txt); mode[0] = 0; }
    v->mode = mode;
    snprintf(v->chord, sizeof(v->chord), "%s", chord);
    snprintf(v->next_chord, sizeof(v->next_chord), "%s", next_chord[0] ? next_chord : chord);
    double beats = (tempo_tick + (now_rel - tempo_t) * tempo / 60.0 * ppq) / (double)ppq;
    if (beats < 0) beats = 0;
    v->beats_per_bar = free_time ? 0 : meter;
    v->beat_phase = beats - floor(beats);
    v->beat_in_bar = (int)beats % (meter > 0 ? meter : 4);
    v->bar = (int)(beats / (meter > 0 ? meter : 4));
    v->tempo = tempo;
    v->movement = movement; v->movements = movements;
    v->arc = length_s > 0 ? fmin(1, now_rel / length_s) : 0;
    v->intensity = intensity;
    int total = 0;
    for (int s = 0; s < NSECT; s++) {
        v->activity[s] = activity[s];
        v->used[s] = used[s];
        for (int n = 0; n < 128; n++) if (sounding[s][n]) { v->sounding[s]++; total++; }
    }
    v->voices = total; v->voice_budget = 12;
    v->cue_section = cue_section; v->cue_t = cue_t;
    v->state = ST_PLAYING;
    v->now = start_t + now_rel;
    memcpy(v->score, score, sizeof(score)); v->score_head = score_head;
}
