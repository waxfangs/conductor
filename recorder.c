/* Conductor - piece recorder and MIDI file writer. See recorder.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include "recorder.h"

enum { R_NOTE, R_TEMPO, R_MARKER, R_TEXT, R_METER };
typedef struct { double t, val; short type, sec, note, vel; int text, order; } RecEv;

struct RecPiece {
    RecEv *ev; int n, cap;
    char *pool; int pool_n, pool_cap;
    char programme[32], keymode[32];
    double t0, t_end;
    int keep, all;
    char keep_path[256], all_path[256];
};

static char base[200] = ".";
static int chan[NSECT] = { 1, 2, 3, 4, 5, 6 };
static RecPiece *cur;
#define NQ 4
static RecPiece *done_q[NQ];
static int record_all;

/* ---------- capture (timing thread) ---------- */

static RecPiece *piece_new(const char *programme, double t)
{
    RecPiece *p = calloc(1, sizeof(RecPiece));
    if (!p) return NULL;
    snprintf(p->programme, sizeof(p->programme), "%s", programme);
    p->t0 = t;
    p->all = record_all;
    return p;
}

void recorder_free(RecPiece *p)
{
    if (!p) return;
    free(p->ev); free(p->pool); free(p);
}

static int pool_add(RecPiece *p, const char *s)
{
    int len = (int)strlen(s) + 1;
    if (p->pool_n + len > p->pool_cap) {
        int nc = p->pool_cap ? p->pool_cap * 2 : 4096;
        while (nc < p->pool_n + len) nc *= 2;
        char *np = realloc(p->pool, nc);
        if (!np) return -1;
        p->pool = np; p->pool_cap = nc;
    }
    memcpy(p->pool + p->pool_n, s, len);
    p->pool_n += len;
    return p->pool_n - len;
}

static void push(RecPiece *p, RecEv e)
{
    if (!p) return;
    if (p->n >= 200000) return;   /* about 3 hours of busy music: plenty */
    if (p->n == p->cap) {
        int nc = p->cap ? p->cap * 2 : 2048;
        RecEv *ne = realloc(p->ev, sizeof(RecEv) * nc);
        if (!ne) return;
        p->ev = ne; p->cap = nc;
    }
    e.order = 0;
    p->ev[p->n++] = e;
}

static void queue_done(RecPiece *p, double t)
{
    if (!p) return;
    p->t_end = t;
    if (!(p->keep || p->all) || p->n == 0) { recorder_free(p); return; }
    for (int i = 0; i < NQ; i++) if (!done_q[i]) { done_q[i] = p; return; }
    recorder_free(p);   /* writer is far behind: drop rather than stall */
}

void recorder_init(const char *dir, const int channels[NSECT])
{
    snprintf(base, sizeof(base), "%s", dir);
    memcpy(chan, channels, sizeof(chan));
    char p[256];
    snprintf(p, sizeof(p), "%s/kept", base); mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/recordings", base); mkdir(p, 0755);
}

void recorder_note(int on, int sec, int note, int vel, double t)
{
    if (!cur) return;
    push(cur, (RecEv){ t, 0, R_NOTE, (short)sec, (short)note, (short)(on ? (vel < 1 ? 1 : vel) : 0), -1, 0 });
}

void recorder_mark(int kind, const char *text, double t)
{
    if (kind == MK_PIECE) {
        queue_done(cur, t);
        cur = piece_new(text, t);
        return;
    }
    if (!cur) cur = piece_new("Conductor", t);
    if (kind == MK_CHORD) {
        push(cur, (RecEv){ t, 0, R_MARKER, 0, 0, 0, pool_add(cur, text), 0 });
        return;
    }
    /* movement: "D lydian|2|3|4|52.00" */
    char km[32] = ""; int mv = 1, of = 1, meter = 4; double tempo = 120;
    if (sscanf(text, "%31[^|]|%d|%d|%d|%lf", km, &mv, &of, &meter, &tempo) < 5) return;
    if (!cur->keymode[0]) snprintf(cur->keymode, sizeof(cur->keymode), "%s", km);
    char buf[48];
    push(cur, (RecEv){ t, tempo, R_TEMPO, 0, 0, 0, -1, 0 });
    push(cur, (RecEv){ t, meter, R_METER, 0, 0, 0, -1, 0 });
    snprintf(buf, sizeof(buf), "key %s", km);
    push(cur, (RecEv){ t, 0, R_TEXT, 0, 0, 0, pool_add(cur, buf), 0 });
    snprintf(buf, sizeof(buf), "movement %d of %d", mv, of);
    push(cur, (RecEv){ t, 0, R_MARKER, 0, 0, 0, pool_add(cur, buf), 0 });
}

static int next_number(const char *dir)
{
    int best = 0;
    DIR *d = opendir(dir);
    if (!d) return 1;
    struct dirent *e;
    while ((e = readdir(d))) { int n = atoi(e->d_name); if (n > best) best = n; }
    closedir(d);
    return best + 1;
}

static void safe_name(char *out, int n, const char *s)
{
    int j = 0;
    for (int i = 0; s[i] && j < n - 6; i++) {
        char c = s[i];
        if (c == '#') { memcpy(out + j, "sharp", 5); j += 5; continue; }
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') c = '-';
        out[j++] = c;
    }
    out[j] = 0;
}

static void make_path(char *out, int n, const char *sub, RecPiece *p)
{
    char dir[230], prog[40], km[40];
    snprintf(dir, sizeof(dir), "%s/%s", base, sub);
    safe_name(prog, sizeof(prog), p->programme);
    safe_name(km, sizeof(km), p->keymode[0] ? p->keymode : "");
    snprintf(out, n, "%.150s/%03d %.36s - %.36s.mid", dir, next_number(dir), prog, km);
}

void recorder_keep(void)
{
    if (!cur || cur->keep) return;
    cur->keep = 1;
    make_path(cur->keep_path, sizeof(cur->keep_path), "kept", cur);
}
int  recorder_is_kept(void) { return cur && cur->keep; }
void recorder_set_all(int on) { record_all = on; if (cur) cur->all = on; }
int  recorder_all(void) { return record_all; }

void recorder_finish(double t)
{
    queue_done(cur, t);
    cur = NULL;
}

RecPiece *recorder_take(void)
{
    for (int i = 0; i < NQ; i++) if (done_q[i]) { RecPiece *p = done_q[i]; done_q[i] = NULL; return p; }
    return NULL;
}

RecPiece *recorder_snapshot(double now)
{
    if (!cur || !cur->keep) return NULL;
    RecPiece *p = malloc(sizeof(RecPiece));
    if (!p) return NULL;
    *p = *cur;
    p->ev = malloc(sizeof(RecEv) * (cur->n ? cur->n : 1));
    p->pool = malloc(cur->pool_n ? cur->pool_n : 1);
    if (!p->ev || !p->pool) { recorder_free(p); return NULL; }
    memcpy(p->ev, cur->ev, sizeof(RecEv) * cur->n);
    memcpy(p->pool, cur->pool, cur->pool_n);
    p->cap = cur->n; p->pool_cap = cur->pool_n;
    p->all = 0;   /* the full piece goes to recordings when it ends */
    p->t_end = now;
    return p;
}

/* ---------- MIDI file writing (main thread) ---------- */

#define PPQ 480
typedef struct { unsigned char *b; int n, cap; } Buf;
static void bput(Buf *b, int c)
{
    if (b->n == b->cap) { b->cap = b->cap ? b->cap * 2 : 4096; b->b = realloc(b->b, b->cap); }
    b->b[b->n++] = (unsigned char)c;
}
static void bvlq(Buf *b, unsigned v)
{
    unsigned char t[5]; int k = 0;
    t[k++] = v & 0x7F;
    while (v >>= 7) t[k++] = 0x80 | (v & 0x7F);
    while (k) bput(b, t[--k]);
}
static void bmeta(Buf *b, unsigned delta, int type, const void *data, int len)
{
    bvlq(b, delta); bput(b, 0xFF); bput(b, type); bvlq(b, len);
    for (int i = 0; i < len; i++) bput(b, ((const unsigned char *)data)[i]);
}

/* seconds -> ticks using the recorded tempo changes */
typedef struct { double t, bpm; long tick; } TMap;
static TMap *tm; static int ntm;
static long to_tick(double t)
{
    int k = 0;
    while (k + 1 < ntm && tm[k + 1].t <= t) k++;
    double dt = t - tm[k].t; if (dt < 0) dt = 0;
    return tm[k].tick + (long)(dt * tm[k].bpm / 60.0 * PPQ + 0.5);
}

static int cmp_ev(const void *a, const void *b)
{
    const RecEv *x = a, *y = b;
    if (x->t < y->t) return -1;
    if (x->t > y->t) return 1;
    /* meta first, then note-offs, then note-ons */
    int kx = x->type != R_NOTE ? 0 : x->vel == 0 ? 1 : 2, ky = y->type != R_NOTE ? 0 : y->vel == 0 ? 1 : 2;
    if (kx != ky) return kx - ky;
    return x->order - y->order;
}

static void write_track(FILE *f, Buf *b)
{
    unsigned char h[8] = { 'M', 'T', 'r', 'k', (unsigned char)(b->n >> 24), (unsigned char)(b->n >> 16), (unsigned char)(b->n >> 8), (unsigned char)b->n };
    fwrite(h, 1, 8, f);
    fwrite(b->b, 1, b->n, f);
}

static int write_file(RecPiece *p, const char *path)
{
    for (int i = 0; i < p->n; i++) p->ev[i].order = i;
    qsort(p->ev, p->n, sizeof(RecEv), cmp_ev);
    double t0 = p->t0;
    for (int i = 0; i < p->n; i++) if (p->ev[i].t < t0) t0 = p->ev[i].t;

    /* tempo map */
    ntm = 0; tm = malloc(sizeof(TMap) * (p->n + 1));
    if (!tm) return 0;
    tm[ntm++] = (TMap){ t0, 120, 0 };
    for (int i = 0; i < p->n; i++) if (p->ev[i].type == R_TEMPO && p->ev[i].val > 1) {
        TMap m = { p->ev[i].t, p->ev[i].val, 0 };
        if (ntm == 1 && m.t - t0 < 0.5) { tm[0].bpm = m.bpm; continue; }
        m.tick = to_tick(m.t);
        tm[ntm++] = m;
    }

    Buf tr[NSECT + 1]; memset(tr, 0, sizeof(tr));
    long last[NSECT + 1]; for (int i = 0; i <= NSECT; i++) last[i] = 0;
    char name[96];
    snprintf(name, sizeof(name), "Conductor - %s", p->programme);
    bmeta(&tr[0], 0, 0x03, name, (int)strlen(name));
    for (int s = 0; s < NSECT; s++) {
        snprintf(name, sizeof(name), "%s (Tonitor track %d)", SECTION_NAMES[s], chan[s]);
        bmeta(&tr[s + 1], 0, 0x03, name, (int)strlen(name));
    }

    int open_[NSECT][128]; memset(open_, 0, sizeof(open_));
    double t_last = t0;
    for (int i = 0; i < p->n; i++) {
        RecEv *e = &p->ev[i];
        long tk = to_tick(e->t);
        if (e->t > t_last) t_last = e->t;
        if (e->type == R_NOTE) {
            int s = e->sec, ch = (chan[s] - 1) & 15;
            if (e->vel == 0) { if (!open_[s][e->note]) continue; open_[s][e->note]--; }
            else open_[s][e->note]++;
            Buf *b = &tr[s + 1];
            bvlq(b, (unsigned)(tk - last[s + 1])); last[s + 1] = tk;
            bput(b, (e->vel ? 0x90 : 0x80) | ch); bput(b, e->note & 127); bput(b, e->vel & 127);
            continue;
        }
        Buf *b = &tr[0];
        unsigned d = (unsigned)(tk - last[0]);
        if (e->type == R_TEMPO) {
            unsigned us = (unsigned)(60000000.0 / e->val);
            unsigned char x[3] = { (unsigned char)(us >> 16), (unsigned char)(us >> 8), (unsigned char)us };
            bmeta(b, d, 0x51, x, 3);
        } else if (e->type == R_METER) {
            int m = (int)e->val; if (m < 1) m = 4;
            unsigned char x[4] = { (unsigned char)m, 2, 24, 8 };
            bmeta(b, d, 0x58, x, 4);
            if ((int)e->val == 0) bmeta(b, 0, 0x01, "free time", 9);
        } else if (e->text >= 0) {
            const char *s = p->pool + e->text;
            bmeta(b, d, e->type == R_MARKER ? 0x06 : 0x01, s, (int)strlen(s));
        }
        last[0] = tk;
    }
    /* close anything still sounding */
    long end = to_tick((p->t_end > t_last ? p->t_end : t_last) + 0.5);
    for (int s = 0; s < NSECT; s++) for (int n = 0; n < 128; n++) while (open_[s][n]-- > 0) {
        Buf *b = &tr[s + 1];
        bvlq(b, (unsigned)(end - last[s + 1])); last[s + 1] = end;
        bput(b, 0x80 | ((chan[s] - 1) & 15)); bput(b, n); bput(b, 0);
    }
    for (int i = 0; i <= NSECT; i++) { bvlq(&tr[i], 0); bput(&tr[i], 0xFF); bput(&tr[i], 0x2F); bput(&tr[i], 0); }
    free(tm); tm = NULL;

    char tmp[270];
    snprintf(tmp, sizeof(tmp), "%s.part", path);
    FILE *f = fopen(tmp, "wb");
    int ok = 0;
    if (f) {
        unsigned char hd[14] = { 'M','T','h','d', 0,0,0,6, 0,1, 0,NSECT + 1, PPQ >> 8, PPQ & 255 };
        fwrite(hd, 1, 14, f);
        for (int i = 0; i <= NSECT; i++) write_track(f, &tr[i]);
        ok = fclose(f) == 0;
        if (ok) ok = rename(tmp, path) == 0;
    }
    for (int i = 0; i <= NSECT; i++) free(tr[i].b);
    return ok;
}

const char *recorder_write(RecPiece *p)
{
    static char last_written[256];
    last_written[0] = 0;
    if (!p || p->n == 0) return NULL;
    if (p->keep && p->keep_path[0] && write_file(p, p->keep_path)) {
        printf("kept: %s\n", p->keep_path);
        snprintf(last_written, sizeof(last_written), "%s", p->keep_path);
    }
    if (p->all) {
        make_path(p->all_path, sizeof(p->all_path), "recordings", p);
        if (write_file(p, p->all_path)) {
            printf("recorded: %s\n", p->all_path);
            if (!last_written[0]) snprintf(last_written, sizeof(last_written), "%s", p->all_path);
        }
    }
    return last_written[0] ? last_written : NULL;
}
