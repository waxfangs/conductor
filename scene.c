/* Conductor - concert hall visuals. Software rendering into SCN_W x SCN_H. */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include "scene.h"

#define W SCN_W
#define H SCN_H
static uint32_t *FB;

/* ------------------------------------------------------------------ */
/* pixels                                                               */
/* ------------------------------------------------------------------ */
static inline int cl8(float v) { return v < 0 ? 0 : v > 255 ? 255 : (int)v; }

static inline void blend(int x, int y, float r, float g, float b, float a)
{
    if ((unsigned)x >= W || (unsigned)y >= H || a <= 0) return;
    if (a > 1) a = 1;
    uint32_t d = FB[y * W + x];
    float dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
    FB[y * W + x] = 0xFF000000u | (cl8(dr + (r - dr) * a) << 16) | (cl8(dg + (g - dg) * a) << 8) | cl8(db + (b - db) * a);
}
static inline void add(int x, int y, float r, float g, float b, float a)
{
    if ((unsigned)x >= W || (unsigned)y >= H || a <= 0) return;
    uint32_t d = FB[y * W + x];
    FB[y * W + x] = 0xFF000000u | (cl8(((d >> 16) & 255) + r * a) << 16) | (cl8(((d >> 8) & 255) + g * a) << 8) | cl8((d & 255) + b * a);
}
static void glow(float cx, float cy, float rad, float r, float g, float b, float a)
{
    if (rad < 1 || a <= 0.002f) return;
    int x0 = (int)(cx - rad), x1 = (int)(cx + rad) + 1, y0 = (int)(cy - rad), y1 = (int)(cy + rad) + 1;
    float inv = 1.f / rad;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        float dx = x - cx, dy = y - cy, d = sqrtf(dx * dx + dy * dy) * inv;
        if (d < 1) { float f = (1 - d); add(x, y, r, g, b, a * f * f); }
    }
}
static void disc(float cx, float cy, float rad, float r, float g, float b, float a)
{
    int x0 = (int)(cx - rad - 1), x1 = (int)(cx + rad + 1), y0 = (int)(cy - rad - 1), y1 = (int)(cy + rad + 1);
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        float dx = x + 0.5f - cx, dy = y + 0.5f - cy, cov = rad - sqrtf(dx * dx + dy * dy) + 0.5f;
        if (cov > 0) blend(x, y, r, g, b, a * (cov > 1 ? 1 : cov));
    }
}
static void ellipse(float cx, float cy, float rx, float ry, float r, float g, float b, float a)
{
    for (int y = (int)(cy - ry - 1); y <= (int)(cy + ry + 1); y++)
        for (int x = (int)(cx - rx - 1); x <= (int)(cx + rx + 1); x++) {
            float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry, d = dx * dx + dy * dy;
            if (d < 1) blend(x, y, r, g, b, a * (d > 0.8f ? (1 - d) * 5 : 1));
        }
}
static void line(float x0, float y0, float x1, float y1, float w, float r, float g, float b, float a)
{
    float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    int n = (int)(len * 1.5f) + 1;
    for (int i = 0; i <= n; i++) { float t = (float)i / n; disc(x0 + dx * t, y0 + dy * t, w * 0.5f, r, g, b, a); }
}
static void rect(int x0, int y0, int w, int h, float r, float g, float b, float a)
{
    for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) blend(x, y, r, g, b, a);
}
/* filled quad, vertices top-left, top-right, bottom-right, bottom-left (top/bottom horizontal) */
static void trapezoid(float ty, float tl, float tr, float by, float bl, float br, float r, float g, float b, float a)
{
    for (int y = (int)ty; y <= (int)by; y++) {
        float t = (y - ty) / (by - ty + 0.001f);
        float l = tl + (bl - tl) * t, rr = tr + (br - tr) * t;
        for (int x = (int)l; x <= (int)rr; x++) blend(x, y, r, g, b, a);
    }
}

/* ------------------------------------------------------------------ */
/* 5x7 font                                                             */
/* ------------------------------------------------------------------ */
static const unsigned char *glyph(char c)
{
    static const unsigned char SP[5] = {0, 0, 0, 0, 0};
    static const unsigned char AZ[26][5] = {
        {0x7C,0x12,0x11,0x12,0x7C},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
        {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},
        {0x3E,0x41,0x49,0x49,0x7A},{0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},
        {0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},{0x7F,0x40,0x40,0x40,0x40},
        {0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
        {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},
        {0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},
        {0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},{0x63,0x14,0x08,0x14,0x63},
        {0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43}};
    static const unsigned char D[10][5] = {
        {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},
        {0x21,0x41,0x45,0x4B,0x31},{0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},
        {0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},
        {0x06,0x49,0x49,0x29,0x1E}};
    static const unsigned char HASH[5] = {0x14,0x7F,0x14,0x7F,0x14}, DASH[5] = {0x08,0x08,0x08,0x08,0x08};
    static const unsigned char DOT[5] = {0x00,0x60,0x60,0x00,0x00}, COL[5] = {0x00,0x36,0x36,0x00,0x00};
    static const unsigned char SLH[5] = {0x20,0x10,0x08,0x04,0x02}, PLS[5] = {0x08,0x08,0x3E,0x08,0x08};
    static const unsigned char GT[5] = {0x00,0x41,0x22,0x14,0x08}, EX[5] = {0x00,0x00,0x5F,0x00,0x00};
    static const unsigned char LP[5] = {0x00,0x1C,0x22,0x41,0x00}, RP[5] = {0x00,0x41,0x22,0x1C,0x00};
    static const unsigned char APO[5] = {0x00,0x05,0x03,0x00,0x00};
    c = (char)toupper((unsigned char)c);
    if (c >= 'A' && c <= 'Z') return AZ[c - 'A'];
    if (c >= '0' && c <= '9') return D[c - '0'];
    switch (c) {
    case '#': return HASH; case '-': return DASH; case '.': return DOT; case ':': return COL;
    case '/': return SLH;  case '+': return PLS;  case '>': return GT;  case '!': return EX;
    case '(': return LP;   case ')': return RP;   case '\'': return APO;
    }
    return SP;
}
static int text_w(const char *s, int sc) { return (int)strlen(s) * 6 * sc - sc; }
static void text(const char *s, int x, int y, int sc, float r, float g, float b, float a)
{
    for (; *s; s++, x += 6 * sc) {
        const unsigned char *gl = glyph(*s);
        for (int cx = 0; cx < 5; cx++) for (int cy = 0; cy < 7; cy++)
            if (gl[cx] & (1 << cy))
                for (int dy = 0; dy < sc; dy++) for (int dx = 0; dx < sc; dx++)
                    blend(x + cx * sc + dx, y + cy * sc + dy, r, g, b, a);
    }
}
static void text_c(const char *s, int cx, int y, int sc, float r, float g, float b, float a) { text(s, cx - text_w(s, sc) / 2, y, sc, r, g, b, a); }
static void text_r(const char *s, int rx, int y, int sc, float r, float g, float b, float a) { text(s, rx - text_w(s, sc), y, sc, r, g, b, a); }

/* ------------------------------------------------------------------ */
/* look                                                                 */
/* ------------------------------------------------------------------ */
static const float PAL[20][6] = {
    {18,14,10, 255,220,170}, {10,10,24, 200,200,255}, {8,12,22, 170,190,230}, {22,12,6, 255,190,110},
    {14,6,8, 200,90,90},     {6,16,20, 140,220,220},  {14,16,22, 230,240,255}, {20,12,6, 255,180,90},
    {20,10,14, 255,190,210}, {22,14,8, 255,200,140},  {14,14,14, 240,235,220}, {8,10,18, 120,220,255},
    {20,10,6, 255,160,90},   {8,16,10, 160,230,150},  {8,14,20, 180,240,255},  {18,12,14, 240,180,170},
    {8,10,20, 255,200,120},  {10,12,14, 255,215,150}, {16,10,6, 255,200,130},  {16,12,18, 255,210,230},
};
static float bg[3] = { 18, 14, 10 }, lt[3] = { 255, 220, 170 };

static const float SCOL[NSECT][3] = {
    {250,200,120}, {120,215,195}, {255,238,205}, {240,150,195}, {160,140,235}, {240,135,105} };
static const float SPOS[NSECT][2] = { {119,178}, {176,143}, {256,132}, {336,143}, {393,178}, {256,198} };

/* ------------------------------------------------------------------ */
/* particles for the backdrop                                           */
/* ------------------------------------------------------------------ */
#define NP 90
typedef struct { float x, y, vx, vy, s, ph; } Part;
static Part pt[NP];
static char cur_backdrop[16] = "";
static unsigned prs = 99;
static float pr(void) { prs ^= prs << 13; prs ^= prs >> 17; prs ^= prs << 5; return (prs & 0xFFFF) / 65535.f; }

static void seed_particles(const char *b)
{
    snprintf(cur_backdrop, sizeof(cur_backdrop), "%s", b);
    for (int i = 0; i < NP; i++) {
        Part *p = &pt[i];
        p->x = pr() * W; p->y = pr() * H; p->s = 0.5f + pr(); p->ph = pr() * 6.28f;
        p->vx = (pr() - 0.5f) * 4; p->vy = -2 - pr() * 4;
        if (!strcmp(b, "snow"))  { p->vy = 6 + pr() * 10; p->vx = 0; }
        if (!strcmp(b, "rain"))  { p->vy = 120 + pr() * 60; p->vx = -30; }
        if (!strcmp(b, "petals")){ p->vy = 6 + pr() * 6; p->vx = 6 + pr() * 6; }
        if (!strcmp(b, "dunes")) { p->vy = 0; p->vx = 8 + pr() * 14; p->y = 90 + pr() * 70; }
        if (!strcmp(b, "stars")) { p->y = pr() * 150; }
        if (!strcmp(b, "lanterns")) { p->vy = -3 - pr() * 4; }
        if (!strcmp(b, "smoke")) { p->vx = 4 + pr() * 6; p->vy = -1 - pr() * 2; }
    }
}

static void backdrop(const ComposerView *v, double t, double dt)
{
    const char *b = v->backdrop;
    if (strcmp(b, cur_backdrop)) seed_particles(b);
    float R = lt[0], G = lt[1], B = lt[2];

    if (!strcmp(b, "waves")) {
        for (int k = 0; k < 3; k++) for (int x = 0; x < W; x += 1) {
            float y = 118 + k * 12 + 5 * sinf(x * 0.025f + t * (0.4f + 0.15f * k) + k) + 3 * sinf(x * 0.061f - t * 0.3f);
            add(x, (int)y, R, G, B, 0.10f - k * 0.025f);
        }
    }
    if (!strcmp(b, "grid")) {
        float pulse = 1 - (float)v->beat_phase;
        for (int k = 0; k <= 12; k++) {
            float x = 256 + (k - 6) * 44;
            line(256 + (k - 6) * 10, 92, x, 165, 1, R, G, B, 0.05f + 0.05f * pulse);
        }
        for (int k = 0; k < 5; k++) { float y = 92 + k * k * 4.5f; for (int x = 0; x < W; x++) add(x, (int)y, R, G, B, 0.04f + 0.04f * pulse); }
    }
    if (!strcmp(b, "beams")) {
        for (int k = 0; k < 3; k++) {
            float ang = sinf(t * 0.12f + k * 2.1f) * 0.5f, x0 = 120 + k * 136;
            for (int i = 0; i < 160; i += 5) glow(x0 + sinf(ang) * i, i, 6 + i * 0.12f, R, G, B, 0.04f);
        }
    }
    if (!strcmp(b, "candles")) {
        for (int k = 0; k < 14; k++) {
            float x = 40 + k * 33, y = 104 + (k % 2) * 6, f = 0.7f + 0.3f * sinf(t * 9 + k * 1.7f) * sinf(t * 5.3f + k);
            rect((int)x - 1, (int)y, 3, 8, 60, 50, 40, 0.8f);
            glow(x, y - 2, 9 * f, 255, 170, 80, 0.35f);
            disc(x, y - 2, 1.2f, 255, 230, 180, 0.9f);
        }
    }

    for (int i = 0; i < NP; i++) {
        Part *p = &pt[i];
        p->x += p->vx * (float)dt; p->y += p->vy * (float)dt;
        if (!strcmp(b, "incense") || !strcmp(b, "smoke")) p->x += sinf((float)t * 0.7f + p->ph) * 6 * (float)dt;
        if (!strcmp(b, "snow") || !strcmp(b, "petals")) p->x += sinf((float)t + p->ph) * 8 * (float)dt;
        if (p->y < -10) { p->y = H + 5; p->x = pr() * W; }
        if (p->y > H + 10) { p->y = -5; p->x = pr() * W; }
        if (p->x < -10) p->x = W + 5;
        if (p->x > W + 10) p->x = -5;
        float tw = 0.5f + 0.5f * sinf((float)t * (0.6f + p->s) + p->ph);
        if (!strcmp(b, "stars"))        add((int)p->x, (int)p->y, R, G, B, 0.15f + 0.5f * tw * p->s);
        else if (!strcmp(b, "dust"))    add((int)p->x, (int)p->y, R, G, B, 0.25f * tw);
        else if (!strcmp(b, "snow"))    disc(p->x, p->y, 0.6f + p->s * 0.6f, 235, 240, 255, 0.35f);
        else if (!strcmp(b, "rain"))    { if (i % 2 == 0) line(p->x, p->y, p->x + 3, p->y - 9, 1, R, G, B, 0.09f); }
        else if (!strcmp(b, "petals"))  ellipse(p->x, p->y, 1.8f, 1.1f, 255, 175, 200, 0.5f);
        else if (!strcmp(b, "lanterns")){ if (i % 3 == 0) { glow(p->x, p->y, 7, 255, 160, 70, 0.25f); disc(p->x, p->y, 1.3f, 255, 210, 150, 0.8f); } }
        else if (!strcmp(b, "dunes"))   add((int)p->x, (int)p->y, R, G, B, 0.2f);
        else if (!strcmp(b, "city"))    { if (i % 4 == 0) glow(p->x, 60 + fmodf(p->ph * 30, 90), 10 + 6 * p->s, R, G, B, 0.05f + 0.05f * tw); }
        else if (!strcmp(b, "crystals")){ if (i % 3 == 0 && tw > 0.8f) { float a = (tw - 0.8f) * 3; line(p->x - 3, p->y, p->x + 3, p->y, 1, R, G, B, a); line(p->x, p->y - 3, p->x, p->y + 3, 1, R, G, B, a); } }
        else if (!strcmp(b, "incense") || !strcmp(b, "smoke") || !strcmp(b, "fog")) {
            if (i % 6 == 0) glow(p->x, p->y, 30 + 30 * p->s, R, G, B, 0.03f);
        }
    }
}

/* ------------------------------------------------------------------ */
/* score, stage, sections, conductor                                    */
/* ------------------------------------------------------------------ */
static void score(const ComposerView *v)
{
    for (int k = 0; k < 5; k++) for (int x = 70; x < 442; x++) {
        float edge = x < 100 ? (x - 70) / 30.f : x > 412 ? (442 - x) / 30.f : 1;
        blend(x, 36 + k * 6, lt[0] * 0.5f, lt[1] * 0.5f, lt[2] * 0.5f, 0.35f * edge);
    }
    int nowx = 380;
    for (int y = 30; y < 68; y++) add(nowx, y, lt[0], lt[1], lt[2], 0.18f);
    static const int LET[12] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    for (int i = 0; i < SCORE_N; i++) {
        const ScoreNote *n = &v->score[i];
        if (n->t <= 0) continue;
        float age = (float)(v->now - n->t);
        float x = nowx - age * 26;
        if (x < 72 || age < 0) continue;
        int step = (n->note / 12) * 7 + LET[n->note % 12];
        while (step < 35) step += 7;
        while (step > 47) step -= 7;
        float y = 48 - (step - 41) * 3;
        float fade = x < 110 ? (x - 72) / 38.f : 1;
        float fresh = age < 0.4f ? 1 - age / 0.4f : 0;
        const float *c = SCOL[n->section];
        ellipse(x, y, 3.2f, 2.4f, c[0], c[1], c[2], 0.85f * fade);
        if (y < 33 || y > 61) line(x - 5, y, x + 5, y, 1, lt[0] * 0.5f, lt[1] * 0.5f, lt[2] * 0.5f, 0.4f * fade);
        if (fresh > 0) glow(x, y, 8, c[0], c[1], c[2], 0.5f * fresh);
    }
}

static void spotlight(float strength)
{
    for (int y = 0; y < H; y++) {
        float w = 10 + y * 0.24f, a = (0.015f + 0.055f * y / H) * strength;
        for (int x = (int)(256 - w - 10); x <= (int)(256 + w + 10); x++) {
            float e = (w + 10 - fabsf(x - 256.f)) / 10.f;
            add(x, y, lt[0], lt[1] * 0.92f, lt[2] * 0.8f, a * (e > 1 ? 1 : e));
        }
    }
}

static void stage(void)
{
    /* floor */
    for (int y = 120; y < H; y++) {
        float k = (y - 150) / (float)(H - 150);
        float in = y < 170 ? (y - 120) / 50.f : 1;
        if (k < 0) k = 0;
        for (int x = 0; x < W; x++) {
            float dx = (x - 256) / 300.f, d = 1 - dx * dx;
            if (d > 0) blend(x, y, bg[0] * 2.2f + 14, bg[1] * 2.0f + 10, bg[2] * 1.8f + 8, 0.55f * d * (1 - k * 0.6f) * in);
        }
    }
    /* risers */
    for (int k = 0; k < 2; k++) {
        float cx = 256, cy = 212 + k * 26, rx = 165 - k * 45, ry = 80 - k * 22;
        for (int x = (int)(cx - rx); x <= (int)(cx + rx); x++) {
            float dx = (x - cx) / rx, y = cy - ry * sqrtf(1 - dx * dx);
            for (int t = 0; t < 4; t++) blend(x, (int)y + t, 30, 24, 20, 0.7f);
        }
    }
}

typedef struct { float x, y, vy, life; int s; } Spark;
#define NSP 40
static Spark sp[NSP];
static float prev_act[NSECT];

static void section(const ComposerView *v, int s, int selected, double t)
{
    float cx = SPOS[s][0], cy = SPOS[s][1];
    const float *c = SCOL[s];
    int used = v->used[s], hush = v->hushed[s];
    float act = (float)v->activity[s];
    int seats = s == S_SOLOIST ? 1 : s == S_BASS || s == S_RHYTHM ? 2 : 3;

    if (used && !hush) glow(cx, cy - 4, 16 + 26 * act, c[0], c[1], c[2], 0.2f + 0.55f * act);
    /* musicians: small seated silhouettes, rim-lit by their own glow */
    for (int i = 0; i < seats; i++) {
        float ox = (i - (seats - 1) / 2.f) * 13, sway = used && !hush ? sinf((float)t * 1.3f + i + s) * 0.6f * (0.3f + act) : 0;
        float hx = cx + ox + sway, hy = cy - 2;
        if (!used) { ellipse(hx, hy + 6, 4, 2, 60, 50, 45, 0.5f); continue; }   /* empty chair */
        ellipse(hx, hy + 7, 6, 4.5f, 14, 11, 10, 0.95f);
        disc(hx, hy, 3.6f, 14, 11, 10, 0.95f);
        float rim = hush ? 0.1f : 0.25f + 0.6f * act;
        add((int)hx, (int)(hy - 3), c[0], c[1], c[2], rim * 0.6f);
        add((int)hx - 2, (int)(hy - 2), c[0], c[1], c[2], rim * 0.4f);
        add((int)hx + 2, (int)(hy - 2), c[0], c[1], c[2], rim * 0.4f);
    }
    if (used && !hush && act > prev_act[s] + 0.2f)
        for (int k = 0; k < NSP; k++) if (sp[k].life <= 0) {
            sp[k] = (Spark){ cx + (pr() - 0.5f) * 16, cy - 8, -12 - pr() * 12, 1.f, s }; break;
        }
    prev_act[s] = act;

    char label[24];
    snprintf(label, sizeof(label), "%s", hush ? "rest" : SECTION_NAMES[s]);
    float la = !used ? 0.15f : selected ? 0.95f : 0.45f;
    float lr = hush ? 130 : c[0], lg = hush ? 130 : c[1], lb = hush ? 130 : c[2];
    text_c(label, (int)cx, (int)cy + 12, 1, lr, lg, lb, la);
    if (selected && used) {
        float a = 0.6f + 0.3f * sinf((float)t * 4);
        line(cx - 14, cy + 22, cx + 14, cy + 22, 1, c[0], c[1], c[2], a);
    }
}

#define NTRAIL 14
static float trail[NTRAIL][2]; static int trail_i;
static float hand_x = 300, hand_y = 262;

static void conductor(const ComposerView *v, double t, double dt, int selected)
{
    float bow = 0;
    if (v->state == ST_BOW) {
        float k = (float)(v->now - v->state_t);
        bow = k < 1.2f ? k / 1.2f : k < 3.2f ? 1 : k < 4.4f ? 1 - (k - 3.2f) / 1.2f : 0;
    }
    /* podium */
    rect(222, 346, 68, 38, 26, 20, 17, 1);
    rect(216, 342, 80, 6, 44, 34, 28, 1);
    float sil[3] = { 7, 6, 6 };
    float by = 300 + bow * 10;
    /* tailcoat body */
    trapezoid(by, 239, 273, 346, 236, 276, sil[0], sil[1], sil[2], 1);
    trapezoid(by - 4, 244, 268, by + 2, 238, 274, sil[0], sil[1], sil[2], 1);
    /* head turns a little toward the section in view */
    float look = selected >= 0 ? (SPOS[selected][0] - 256) / 140.f * 3 : 0;
    float hx = 256 + look, hy = 284 + bow * 18;
    disc(hx, hy, 10, sil[0], sil[1], sil[2], 1);
    /* rim light from the stage */
    for (int a = 0; a < 40; a++) {
        float ang = 3.14159f + a / 40.f * 3.14159f;
        add((int)(hx + cosf(ang) * 10), (int)(hy + sinf(ang) * 10), lt[0], lt[1], lt[2], 0.35f);
    }

    /* baton hand: beat pattern, free arcs, or pointing at a cue */
    float amp = 0.55f + 0.65f * (float)v->intensity;
    float gx, gy;
    double ph = v->beat_phase;
    int beat = v->beat_in_bar;
    if (v->beats_per_bar > 0 && v->state == ST_PLAYING) {
        static const float P4[4][2] = { {0,20}, {-24,13}, {26,13}, {4,-7} };
        static const float P3[3][2] = { {0,20}, {24,13}, {4,-7} };
        static const float P2[2][2] = { {0,20}, {4,-5} };
        const float (*P)[2] = v->beats_per_bar == 3 ? P3 : v->beats_per_bar == 2 ? P2 : P4;
        int n = v->beats_per_bar == 3 ? 3 : v->beats_per_bar == 2 ? 2 : 4;
        int a = beat % n, b = (a + 1) % n;
        /* fast fall into the beat, rebound, glide to the next */
        float e = (float)(ph < 0.15 ? ph / 0.15 * 0.2 : 0.2 + 0.8 * (ph - 0.15) / 0.85);
        e = e * e * (3 - 2 * e);
        gx = P[a][0] + (P[b][0] - P[a][0]) * e;
        gy = P[a][1] + (P[b][1] - P[a][1]) * e - 16 * sinf(3.14159f * e);
    } else {
        gx = 26 * sinf((float)t * 0.45f); gy = 10 * sinf((float)t * 0.9f) + 4;
    }
    float tx = 300 + gx * amp, ty = 255 + gy * amp;
    float since_cue = (float)(v->now - v->cue_t);
    if (v->cue_section >= 0 && since_cue >= 0 && since_cue < 1.6f && v->state == ST_PLAYING) {
        float k = since_cue < 0.3f ? since_cue / 0.3f : since_cue > 1.1f ? (1.6f - since_cue) / 0.5f : 1;
        float px = 256 + (SPOS[v->cue_section][0] - 256) * 0.3f + 30, py = 230 + (SPOS[v->cue_section][1] - 230) * 0.3f;
        tx += (px - tx) * k; ty += (py - ty) * k;
    }
    if (v->state == ST_BOW) { tx = 296; ty = 300 + bow * 20; }
    float follow = (float)(dt * 14); if (follow > 1) follow = 1;
    hand_x += (tx - hand_x) * follow; hand_y += (ty - hand_y) * follow;

    float sx = 272, sy = by + 2;
    float ex = (sx + hand_x) / 2 + 9, ey = (sy + hand_y) / 2 + 7;
    line(sx, sy, ex, ey, 6, sil[0], sil[1], sil[2], 1);
    line(ex, ey, hand_x, hand_y, 5, sil[0], sil[1], sil[2], 1);
    /* baton */
    float dx = hand_x - sx, dy = hand_y - sy - 25, l = sqrtf(dx * dx + dy * dy) + 0.001f;
    float bx = hand_x + dx / l * 26, byy = hand_y + dy / l * 26;
    line(hand_x, hand_y, bx, byy, 1.4f, 235, 228, 210, 1);
    trail[trail_i][0] = bx; trail[trail_i][1] = byy; trail_i = (trail_i + 1) % NTRAIL;
    for (int i = 0; i < NTRAIL; i++) {
        int k = (trail_i + i) % NTRAIL;
        glow(trail[k][0], trail[k][1], 3 + i * 0.3f, lt[0], lt[1], lt[2], 0.02f + 0.025f * i / NTRAIL);
    }
    glow(bx, byy, 6, lt[0], lt[1], lt[2], 0.35f);

    /* left hand: rises with the music, calms it when quiet */
    float lift = (float)v->intensity * 34 + 4 * sinf((float)t * 0.8f);
    float lx = 212 - 4 * sinf((float)t * 0.5f), ly = 312 - lift + bow * 30;
    float lsx = 240, lsy = by + 2;
    float lex = (lsx + lx) / 2 - 9, ley = (lsy + ly) / 2 + 8;
    line(lsx, lsy, lex, ley, 6, sil[0], sil[1], sil[2], 1);
    line(lex, ley, lx, ly, 5, sil[0], sil[1], sil[2], 1);
    disc(lx, ly, 3.2f, sil[0], sil[1], sil[2], 1);
}

/* ------------------------------------------------------------------ */
void scene_init(void) { memset(sp, 0, sizeof(sp)); for (int i = 0; i < NTRAIL; i++) { trail[i][0] = 326; trail[i][1] = 240; } }

static const char *ROMAN[] = { "I", "II", "III", "IV", "V", "VI" };

void scene_draw(uint32_t *fb, const ComposerView *v, double t, double dt, int selected,
                int connected, const char *toast, float toast_a)
{
    FB = fb;
    const float *p = PAL[v->palette % 20];
    float k = (float)(dt * 0.6); if (k > 1) k = 1;
    for (int i = 0; i < 3; i++) { bg[i] += (p[i] - bg[i]) * k; lt[i] += (p[3 + i] - lt[i]) * k; }

    /* the hall itself changes slowly: redraw it a few times a second only */
    static uint32_t hall[W * H];
    static int hall_frames = 0;
    if (hall_frames-- <= 0) {
        hall_frames = 6;
        FB = hall;
        for (int y = 0; y < H; y++) {
            float f = 1 - 0.55f * y / H;
            uint32_t c = 0xFF000000u | (cl8(bg[0] * f) << 16) | (cl8(bg[1] * f) << 8) | cl8(bg[2] * f);
            for (int x = 0; x < W; x++) hall[y * W + x] = c;
        }
        spotlight(0.6f + 0.5f * (float)v->intensity);
        stage();
        FB = fb;
    }
    memcpy(fb, hall, sizeof(hall));
    backdrop(v, t, dt);
    score(v);

    for (int s = 0; s < NSECT; s++) section(v, s, s == selected, t);
    for (int i = 0; i < NSP; i++) if (sp[i].life > 0) {
        sp[i].y += sp[i].vy * (float)dt; sp[i].life -= (float)dt * 0.5f;
        const float *c = SCOL[sp[i].s];
        glow(sp[i].x, sp[i].y, 3, c[0], c[1], c[2], 0.5f * sp[i].life);
    }
    conductor(v, t, dt, selected);

    /* titles */
    text("CONDUCTOR", 12, 10, 1, lt[0], lt[1], lt[2], 0.55f);
    text_r(v->programme, W - 12, 8, 2, lt[0], lt[1], lt[2], 0.9f);
    char buf[64];
    snprintf(buf, sizeof(buf), "%d/%d%s", v->programme_index + 1, v->nprogrammes, v->concert ? "  CONCERT" : "");
    text(buf, 12, 20, 1, lt[0], lt[1], lt[2], 0.3f);

    /* key and chords, bottom left */
    snprintf(buf, sizeof(buf), "%s %s", v->key, v->mode);
    text(buf, 12, 350, 1, lt[0], lt[1], lt[2], 0.6f);
    if (v->chord[0]) {
        snprintf(buf, sizeof(buf), "%s > %s", v->chord, v->next_chord);
        text(buf, 12, 362, 1, lt[0], lt[1], lt[2], 0.85f);
    }
    /* movement, bottom right */
    snprintf(buf, sizeof(buf), "MVT %s OF %s", ROMAN[(v->movement - 1) % 6], ROMAN[(v->movements - 1) % 6]);
    text_r(buf, W - 12, 350, 1, lt[0], lt[1], lt[2], 0.6f);
    const char *arc = v->arc < 0.3 ? "rising" : v->arc < 0.72 ? "full" : "fading";
    if (v->density > 0.05) arc = "fuller"; else if (v->density < -0.05) arc = "sparser";
    text_r(arc, W - 12, 362, 1, lt[0], lt[1], lt[2], 0.85f);
    /* arc line */
    for (int x = 0; x < 80; x++) {
        float a = x / 80.f, y = 376 - 5 * powf(sinf(3.14159f * a), 0.7f);
        blend(W - 92 + x, (int)y, lt[0], lt[1], lt[2], 0.25f);
    }
    disc(W - 92 + (float)v->arc * 80, 376 - 5 * powf(sinf(3.14159f * (float)v->arc), 0.7f), 2, lt[0], lt[1], lt[2], 0.9f);
    snprintf(buf, sizeof(buf), "VOICES %d/%d", v->voices, v->voice_budget);
    text(buf, 12, 374, 1, lt[0], lt[1], lt[2], 0.25f);

    /* status overlays */
    if (v->state == ST_BOW) {
        float a = (float)fmin(1, (v->now - v->state_t) / 1.5);
        text_c("BRAVO", 256, 214, 3, lt[0], lt[1], lt[2], a * 0.9f);
        text_c("the next piece begins soon", 256, 242, 1, lt[0], lt[1], lt[2], a * 0.5f);
    } else if (v->state == ST_CHANGING) {
        text_c("changing programme", 256, 220, 1, lt[0], lt[1], lt[2], 0.7f);
    }
    if (!connected) {
        float a = 0.6f + 0.3f * sinf((float)t * 2.5f);
        rect(126, 206, 260, 34, 0, 0, 0, 0.6f);
        text_c("WAITING FOR THE ENSEMBLE", 256, 212, 1, 255, 190, 90, a);
        text_c("plug the FM-1 into the brick", 256, 226, 1, 220, 200, 170, 0.6f);
    }
    disc(W - 8, 26, 2.2f, connected ? 110 : 255, connected ? 230 : 160, connected ? 140 : 60, 0.9f);

    if (toast && toast[0] && toast_a > 0) {
        int w = text_w(toast, 1) + 16;
        rect(256 - w / 2, 72, w, 14, 0, 0, 0, 0.55f * toast_a);
        text_c(toast, 256, 76, 1, lt[0], lt[1], lt[2], toast_a);
    }
}
