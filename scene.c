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
static void poly(const float *xy, int n, const float *c, float a);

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
    static const unsigned char APO[5] = {0x00,0x05,0x03,0x00,0x00}, TIL[5] = {0x10,0x08,0x10,0x20,0x10};
    c = (char)toupper((unsigned char)c);
    if (c >= 'A' && c <= 'Z') return AZ[c - 'A'];
    if (c >= '0' && c <= '9') return D[c - '0'];
    switch (c) {
    case '#': return HASH; case '-': return DASH; case '.': return DOT; case ':': return COL;
    case '/': return SLH;  case '+': return PLS;  case '>': return GT;  case '!': return EX;
    case '(': return LP;   case ')': return RP;   case '\'': return APO; case '~': return TIL;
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

/* experimental mode: a light touch on the same hall. xw = 0 (off) .. 1 (fully weird) */
static int xp_on; static float xw;
static const float XP_TEAL[3] = { 95, 224, 210 };

/* section colours follow Tonitor's track colours: 1 yellow, 2 cyan, 3 pink, 4 green, 5 orange, 6 lilac */
static const float TONITOR_COL[6][3] = {
    {250,215,70}, {80,215,235}, {245,120,190}, {110,220,110}, {250,150,60}, {185,150,245} };
static float SCOL[NSECT][3] = {
    {250,215,70}, {80,215,235}, {245,120,190}, {110,220,110}, {250,150,60}, {185,150,245} };
static int SCH[NSECT] = { 1, 2, 3, 4, 5, 6 };   /* Tonitor track (MIDI channel) of each section */
void scene_set_channels(const int ch[NSECT])
{
    for (int s = 0; s < NSECT; s++) {
        SCH[s] = ch[s];
        int k = ch[s] >= 1 && ch[s] <= 6 ? ch[s] - 1 : s;
        memcpy(SCOL[s], TONITOR_COL[k], sizeof(SCOL[s]));
    }
}
static const float SPOS[NSECT][2] = { {72,214}, {150,152}, {256,140}, {362,152}, {442,214}, {256,224} };

/* ------------------------------------------------------------------ */
/* backdrops: a static set per programme (cached with the hall) plus a  */
/* light animated layer drawn every frame                               */
/* ------------------------------------------------------------------ */
enum { BD_SUNBEAMS, BD_STARS, BD_MOUNTAINS, BD_INCENSE, BD_MOON, BD_WAVES, BD_SNOW, BD_TEMPLE,
       BD_BLOSSOM, BD_DUNES, BD_RINGS, BD_SYNTHGRID, BD_CITY, BD_DUB, BD_CRYSTALS, BD_RAIN,
       BD_NEON, BD_BEAMS, BD_CATHEDRAL, BD_MOBILE, BD_N };
static const char *BD_NAMES[BD_N] = { "sunbeams", "stars", "mountains", "incense", "moon", "waves", "snow", "temple",
    "blossom", "dunes", "rings", "synthgrid", "city", "dub", "crystals", "rain", "neon", "beams", "cathedral", "mobile" };
static int bd = 0;
static char cur_backdrop[16] = "";

#define NP 90
typedef struct { float x, y, vx, vy, s, ph; } Part;
static Part pt[NP];
static unsigned prs = 99;
static float pr(void) { prs ^= prs << 13; prs ^= prs >> 17; prs ^= prs << 5; return (prs & 0xFFFF) / 65535.f; }
static float hsh(int i) { unsigned x = (unsigned)i * 2654435761u; x ^= x >> 13; x *= 0x5bd1e995u; x ^= x >> 15; return (x & 0xFFFF) / 65535.f; }

static void seed_particles(void)
{
    for (int i = 0; i < NP; i++) {
        Part *p = &pt[i];
        p->x = pr() * W; p->y = pr() * H; p->s = 0.5f + pr(); p->ph = pr() * 6.28f;
        p->vx = (pr() - 0.5f) * 4; p->vy = -2 - pr() * 4;
        switch (bd) {
        case BD_SNOW:    p->vy = 5 + p->s * 12; p->vx = 0; break;
        case BD_RAIN:    p->x = (i % 2 ? 418 : 18) + pr() * 76; p->y = 98 + pr() * 46; p->vy = 70 + pr() * 40; p->vx = -6; break;
        case BD_BLOSSOM: p->vy = 5 + pr() * 6; p->vx = 5 + pr() * 6; break;
        case BD_DUNES:   p->vy = 0; p->vx = 10 + pr() * 16; p->y = 110 + pr() * 60; break;
        case BD_STARS: case BD_MOBILE: p->y = pr() * 175; break;
        case BD_TEMPLE:  p->vy = -4 - pr() * 4; p->y = 120 + pr() * 260; break;
        case BD_DUB: case BD_NEON: p->vx = 3 + pr() * 5; p->vy = -1 - pr() * 2; break;
        }
    }
}

static float mix(float a, float b, float k) { return a + (b - a) * k; }

/* filled silhouette between a curve and a floor line */
static void ridge(float base, float amp, float f1, float f2, float ph, float floor_y, float r, float g, float b, float a)
{
    for (int x = 0; x < W; x++) {
        float y = base - amp * (0.6f * sinf(x * f1 + ph) + 0.4f * sinf(x * f2 + ph * 2.3f)) - amp * 0.3f * fabsf(sinf(x * f1 * 3.1f + ph));
        for (int yy = (int)y; yy < floor_y; yy++) blend(x, yy, r, g, b, a);
        add(x, (int)y, lt[0], lt[1], lt[2], 0.12f);
    }
}

static void branch(float x, float y, float ang, float len, int depth, int seed, int blossoms)
{
    if (depth == 0 || len < 2) {
        if (blossoms) for (int k = 0; k < 3; k++) disc(x + (hsh(seed + k) - 0.5f) * 6, y + (hsh(seed + k + 9) - 0.5f) * 6, 1.6f, 255, 175, 205, 0.85f);
        return;
    }
    float x2 = x + cosf(ang) * len, y2 = y + sinf(ang) * len;
    line(x, y, x2, y2, depth * 0.7f + 0.5f, 52, 32, 30, 1);
    branch(x2, y2, ang - 0.35f - hsh(seed) * 0.3f, len * 0.72f, depth - 1, seed * 3 + 1, blossoms);
    branch(x2, y2, ang + 0.3f + hsh(seed + 5) * 0.3f, len * 0.68f, depth - 1, seed * 3 + 2, blossoms);
}

static void backdrop_static(double t)
{
    float R = lt[0], G = lt[1], B = lt[2];
    float far[3] = { mix(bg[0], R, 0.18f), mix(bg[1], G, 0.18f), mix(bg[2], B, 0.18f) };
    switch (bd) {
    case BD_SUNBEAMS:
        for (int k = 0; k < 3; k++) {
            float x0 = 60 + k * 70, slope = 0.55f, w0 = 8 + k * 4;
            for (int y = 0; y < 230; y++) {
                float cx = x0 + y * slope, w = w0 + y * 0.12f;
                for (int x = (int)(cx - w); x <= (int)(cx + w); x++) add(x, y, 255, 225, 170, 0.08f * (1 - fabsf(x - cx) / w) * (1 - y / 260.f));
            }
        }
        break;
    case BD_STARS:
        for (int i = 0; i < 26; i++) {   /* a faint band of nebula */
            float x = i * 20.f, y = 40 + 60 * sinf(i * 0.25f) + 20 * hsh(i);
            glow(x, y, 34 + 20 * hsh(i + 50), mix(R, 160, 0.4f), mix(G, 140, 0.4f), 255, 0.05f);
        }
        break;
    case BD_MOUNTAINS:
        ridge(118, 22, 0.011f, 0.027f, 0.5f, 176, mix(bg[0], R, 0.22f), mix(bg[1], G, 0.22f), mix(bg[2], B, 0.25f), 0.9f);
        ridge(140, 18, 0.016f, 0.041f, 2.1f, 176, mix(bg[0], R, 0.12f), mix(bg[1], G, 0.12f), mix(bg[2], B, 0.15f), 0.95f);
        ridge(160, 12, 0.022f, 0.053f, 4.0f, 176, bg[0] * 0.9f, bg[1] * 0.9f, bg[2] * 1.0f, 1);
        break;
    case BD_INCENSE:
        for (int k = 0; k < 6; k++) {    /* hanging brass lamps */
            float x = 46 + k * 84, y = 100 + (k % 2) * 12;
            line(x, 0, x, y - 6, 1, 90, 70, 40, 0.6f);
            ellipse(x, y, 7, 3.5f, 170, 120, 50, 1);
            ellipse(x, y - 1, 5, 1.6f, 90, 60, 25, 1);
        }
        break;
    case BD_MOON: {
        glow(402, 106, 60, R, G * 0.9f, B * 0.9f, 0.18f);
        disc(402, 106, 20, mix(R, 255, 0.6f), mix(G, 235, 0.6f), mix(B, 220, 0.6f), 0.95f);
        disc(396, 101, 4, 190, 170, 160, 0.25f); disc(409, 112, 3, 190, 170, 160, 0.2f);
        branch(28, 178, -1.45f, 40, 6, 7, 0);   /* a bare tree on the left */
        break; }
    case BD_WAVES:
        for (int y = 116; y < 176; y++) for (int x = 0; x < W; x++) blend(x, y, mix(bg[0], R, 0.08f), mix(bg[1], G, 0.12f), mix(bg[2], B, 0.15f), 0.7f);
        for (int x = 0; x < W; x++) add(x, 116, R, G, B, 0.25f);
        glow(256, 100, 40, R, G, B, 0.15f);
        disc(256, 104, 10, mix(R, 255, 0.5f), mix(G, 250, 0.5f), mix(B, 240, 0.5f), 0.7f);
        break;
    case BD_SNOW:
        for (int k = 0; k < 16; k++) {   /* pines with snowy tips */
            float x = k * 34 + hsh(k) * 18, h = 30 + hsh(k + 30) * 28, base = 176;
            float tri[6] = { x, base - h, x + h * 0.35f, base, x - h * 0.35f, base };
            poly(tri, 3, far, 1);
            float cap[6] = { x, base - h, x + 5, base - h + 9, x - 5, base - h + 9 };
            poly(cap, 3, (const float[3]){ 225, 232, 245 }, 0.6f);
        }
        break;
    case BD_TEMPLE:
        for (int tier = 0; tier < 4; tier++) {   /* a pagoda behind the stage */
            float w = 80 - tier * 16, y = 165 - tier * 20, cxp = 256;
            for (int x = (int)(cxp - w); x <= (int)(cxp + w); x++) {
                float d = fabsf(x - cxp) / w, curl = d * d * d * 9;
                for (int yy = (int)(y - 4 - curl); yy < (int)(y + 2); yy++) blend(x, yy, far[0], far[1], far[2], 0.6f);
                add(x, (int)(y - 4 - curl), R, G, B, 0.2f);
            }
            rect((int)(cxp - w * 0.6f), (int)y + 2, (int)(w * 1.2f), 16, far[0] * 0.8f, far[1] * 0.8f, far[2] * 0.8f, 0.5f);
        }
        line(256, 80, 256, 100, 1.5f, far[0], far[1], far[2], 1);
        break;
    case BD_BLOSSOM:
        branch(-4, 146, -0.05f, 27, 6, 3, 1);
        branch(W + 4, 140, 3.2f, 26, 6, 11, 1);
        break;
    case BD_DUNES:
        glow(140, 122, 70, R, G * 0.85f, B * 0.6f, 0.2f);
        disc(140, 122, 24, 255, mix(G, 200, 0.5f), mix(B, 120, 0.5f), 0.85f);
        ridge(140, 10, 0.009f, 0.02f, 1.0f, 176, mix(bg[0], R, 0.3f), mix(bg[1], G, 0.25f), mix(bg[2], B, 0.15f), 1);
        ridge(158, 8, 0.013f, 0.03f, 3.0f, 176, mix(bg[0], R, 0.18f), mix(bg[1], G, 0.15f), mix(bg[2], B, 0.1f), 1);
        break;
    case BD_SYNTHGRID:
        for (int y = 86; y < 128; y++) {   /* striped sun on the horizon */
            float dy = (y - 128) / 40.f, w = 40 * sqrtf(1 - dy * dy);
            if (y > 108 && ((y / 3) % 3 == 0)) continue;
            for (int x = (int)(256 - w); x <= (int)(256 + w); x++) blend(x, y, mix(255, R, 0.3f), mix(120, G, 0.5f), mix(170, B, 0.3f), 0.55f);
        }
        for (int x = 0; x < W; x++) add(x, 128, R, G, B, 0.5f);
        break;
    case BD_CITY:
        for (int k = 0; k < 22; k++) {   /* skyline with a few lit windows */
            float x = k * 24 - 6 + hsh(k) * 8, w = 16 + hsh(k + 7) * 14, h = 34 + hsh(k + 13) * 60;
            rect((int)x, (int)(176 - h), (int)w, (int)h, far[0] * 0.7f, far[1] * 0.7f, far[2] * 0.8f, 1);
            for (int wy = (int)(176 - h + 4); wy < 170; wy += 6) for (int wx = (int)x + 3; wx < (int)(x + w - 2); wx += 5)
                if (hsh(wx * 31 + wy) > 0.72f) rect(wx, wy, 2, 2, 255, 200, 120, 0.5f);
        }
        break;
    case BD_CRYSTALS:
        for (int k = 0; k < 9; k++) {
            float x = 30 + k * 56 + hsh(k) * 20, y = 96 + hsh(k + 3) * 50, s = 6 + hsh(k + 9) * 6;
            line(x, 0, x, y - s, 1, R, G, B, 0.15f);
            float d[8] = { x, y - s, x + s * 0.55f, y, x, y + s * 1.3f, x - s * 0.55f, y };
            poly(d, 4, (const float[3]){ mix(bg[0], R, 0.3f), mix(bg[1], G, 0.35f), mix(bg[2], B, 0.4f) }, 0.85f);
            line(x, y - s, x + s * 0.55f, y, 1, R, G, B, 0.5f);
        }
        break;
    case BD_RAIN:
        for (int wdw = 0; wdw < 2; wdw++) {
            int x0 = wdw ? 416 : 16, x1 = x0 + 80, y0 = 98, y1 = 146;
            for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) blend(x, y, mix(bg[0], 60, 0.3f), mix(bg[1], 80, 0.3f), mix(bg[2], 110, 0.3f), 0.6f);
            for (int i = 0; i < 9; i++) glow(x0 + 6 + hsh(i + wdw * 20) * 68, y0 + 20 + hsh(i + 40 + wdw) * 24, 4 + hsh(i + 80) * 4,
                                             i % 3 ? 255 : 120, i % 3 ? 170 : 190, i % 3 ? 100 : 255, 0.3f);   /* city lights through the glass */
            rect(x0 - 3, y0 - 3, 86, 3, 40, 30, 26, 1); rect(x0 - 3, y1, 86, 4, 40, 30, 26, 1);
            rect(x0 - 3, y0 - 3, 3, 52, 40, 30, 26, 1); rect(x1, y0 - 3, 3, 52, 40, 30, 26, 1);
            rect(x0 + 39, y0, 2, 48, 40, 30, 26, 1); rect(x0, y0 + 23, 80, 2, 40, 30, 26, 1);
        }
        glow(256, 150, 70, 255, 180, 100, 0.06f);    /* a warm lamp in the room */
        break;
    case BD_NEON:
        for (int y = 0; y < 180; y += 7) for (int x = 0; x < W; x++)
            if (((x + (y / 7 % 2) * 12) % 24) == 0) { for (int k = 0; k < 7; k++) blend(x, y + k, 0, 0, 0, 0.15f); }
            else blend(x, y, 0, 0, 0, 0.15f);
        break;
    case BD_CATHEDRAL:
        for (int k = 0; k < 2; k++) {   /* tall arched windows with faint stained glass */
            float x = k ? 468 : 44, w = 20, top = 96;
            for (int y = (int)(top - w); y < 150; y++) for (int xx = (int)(x - w); xx <= (int)(x + w); xx++) {
                float dx = xx - x;
                if (y < top && dx * dx + (y - top) * (y - top) * 1.6f > w * w) continue;
                int cell = ((xx - (int)x + 40) / 7 + (y / 9) * 3) % 4;
                float col[4][3] = { {200,60,60}, {60,90,200}, {220,170,60}, {80,160,90} };
                blend(xx, y, col[cell][0], col[cell][1], col[cell][2], 0.2f);
                if (xx == (int)x || y % 18 == 0) blend(xx, y, 20, 16, 14, 0.6f);
            }
        }
        break;
    }
    (void)t;
}

static void backdrop_anim(const ComposerView *v, double t, double dt)
{
    float R = lt[0], G = lt[1], B = lt[2], ft = (float)t, pulse = 1 - (float)v->beat_phase;

    switch (bd) {
    case BD_INCENSE:
        for (int k = 0; k < 6; k++) {
            float x = 46 + k * 84, y = 100 + (k % 2) * 12, f = 0.75f + 0.25f * sinf(ft * 7 + k * 2.1f) * sinf(ft * 4.3f + k);
            glow(x, y - 4, 10 * f, 255, 170, 70, 0.4f);
            disc(x, y - 3, 1.3f, 255, 230, 170, 0.95f);
        }
        break;
    case BD_MOON:
        for (int k = 0; k < 3; k++) {   /* slow clouds across the moon */
            float x = fmodf(ft * (4 + k * 2) + k * 190, W + 160) - 80, y = 92 + k * 16;
            for (int j = 0; j < 5; j++) glow(x + j * 14, y + sinf(j + k) * 3, 16, 120, 110, 120, 0.04f);
        }
        break;
    case BD_WAVES:
        for (int k = 0; k < 4; k++) for (int x = 0; x < W; x += 1) {
            float y = 124 + k * 12 + (2 + k) * sinf(x * (0.03f - k * 0.004f) + ft * (0.5f + 0.15f * k) + k) + 2 * sinf(x * 0.07f - ft * 0.4f);
            add(x, (int)y, R, G, B, 0.14f - k * 0.02f);
        }
        for (int y = 112; y < 176; y += 2) {   /* moon on the water */
            float w = 4 + (y - 112) * 0.2f, s = sinf(y * 0.7f + ft * 2.5f);
            for (int x = (int)(256 - w + s * 3); x < (int)(256 + w + s * 3); x += 2) add(x, y, 255, 250, 230, 0.12f);
        }
        break;
    case BD_RINGS:
        for (int c = 0; c < 2; c++) {
            float cx = c ? 360 : 150, cy = 120, ph = c ? 0.5f : 0;
            for (int k = 0; k < 5; k++) {
                float r = fmodf(ft * (c ? 9.0f : 8.0f) + k * 16 + ph * 16, 80);
                float a = 0.12f * (1 - r / 80) + 0.06f * pulse;
                for (int i = 0; i < 90; i++) { float an = i / 90.f * 6.2832f; add((int)(cx + cosf(an) * r), (int)(cy + sinf(an) * r * 0.55f), R, G, B, a); }
            }
        }
        break;
    case BD_SYNTHGRID:
        for (int k = 0; k < 9; k++) {   /* floor grid rolling toward us */
            float z = fmodf(k + ft * 0.8f, 9) / 9, y = 128 + z * z * 48;
            for (int x = 0; x < W; x++) add(x, (int)y, R, G * 0.6f, B, 0.06f + 0.1f * z);
        }
        for (int k = -10; k <= 10; k++) line(256 + k * 6, 128, 256 + k * 46, 176, 1, R, G * 0.6f, B, 0.06f + 0.05f * pulse);
        break;
    case BD_CITY:
        for (int i = 0; i < 6; i++) {   /* a few windows switch on and off */
            int wx = (int)(hsh(i + (int)(ft / 7)) * W), wy = 100 + (int)(hsh(i * 7 + (int)(ft / 7)) * 60);
            rect(wx, wy, 2, 2, 255, 210, 130, 0.5f);
        }
        break;
    case BD_DUB: {
        static float rings[6][3]; static int last_bar = -1;
        if (v->bar != last_bar && v->state == ST_PLAYING) {   /* an echo ripple each bar */
            last_bar = v->bar;
            for (int i = 0; i < 6; i++) if (rings[i][2] <= 0) { rings[i][0] = 80 + pr() * 350; rings[i][1] = 100 + pr() * 60; rings[i][2] = 1; break; }
        }
        for (int i = 0; i < 6; i++) if (rings[i][2] > 0) {
            float age = 1 - rings[i][2], r = 6 + age * 60;
            for (int e = 0; e < 3; e++) {   /* echoes */
                float rr = r - e * 12; if (rr < 2) continue;
                for (int k = 0; k < 80; k++) { float an = k / 80.f * 6.2832f; add((int)(rings[i][0] + cosf(an) * rr), (int)(rings[i][1] + sinf(an) * rr * 0.5f), R, G, B, 0.16f * rings[i][2] / (1 + e)); }
            }
            rings[i][2] -= (float)dt * 0.25f;
        }
        break; }
    case BD_CRYSTALS:
        for (int k = 0; k < 9; k++) {
            float x = 30 + k * 56 + hsh(k) * 20, y = 96 + hsh(k + 3) * 50;
            float g = powf(0.5f + 0.5f * sinf(ft * 1.7f + k * 1.9f), 8) + (k == v->beat_in_bar * 2 ? 0.5f * pulse : 0);
            if (g > 0.05f) {
                glow(x, y, 10, R, G, B, 0.35f * g);
                line(x, y, x + 30, y + 18, 1, 255, 160, 200, 0.1f * g);
                line(x, y, x + 30, y + 22, 1, 160, 220, 255, 0.1f * g);
            }
        }
        break;
    case BD_NEON: {
        float flick = (sinf(ft * 31) > 0.97f) ? 0.4f : 1;   /* the odd flicker */
        glow(400, 104, 46, 255, 80, 150, 0.12f * flick);
        text_c("JAZZ", 400, 94, 3, 255, 120, 180, 0.9f * flick);
        glow(110, 112, 30, 90, 200, 255, 0.08f);
        text_c("LIVE", 110, 106, 2, 120, 210, 255, 0.7f);
        break; }
    case BD_BEAMS:
        for (int k = 0; k < 3; k++) {
            float ang = sinf(ft * 0.12f + k * 2.1f) * 0.5f, x0 = 120 + k * 136;
            for (int i = 0; i < 170; i += 4) glow(x0 + sinf(ang) * i, i, 5 + i * 0.12f, R, G, B, 0.045f);
        }
        break;
    case BD_CATHEDRAL:
        for (int k = 0; k < 14; k++) {
            float x = 40 + k * 33, y = 112 + (k % 2) * 4, f = 0.7f + 0.3f * sinf(ft * 9 + k * 1.7f) * sinf(ft * 5.3f + k);
            rect((int)x - 1, (int)y, 3, 8, 220, 210, 190, 0.8f);
            glow(x, y - 2, 9 * f, 255, 170, 80, 0.35f);
            disc(x, y - 2, 1.2f, 255, 230, 180, 0.9f);
        }
        break;
    case BD_MOBILE:
        for (int k = 0; k < 5; k++) {   /* a slowly turning mobile of stars and a moon */
            float sw = sinf(ft * 0.6f + k * 1.3f) * 10, x = 70 + k * 92 + sw, len = 70 + (k % 2) * 25;
            line(70 + k * 92, 0, x, len, 1, R, G, B, 0.3f);
            if (k == 2) { disc(x, len + 8, 8, 255, 235, 190, 0.85f); disc(x + 4, len + 6, 7, bg[0], bg[1], bg[2], 1); }
            else for (int s = 0; s < 5; s++) {
                float an = s * 1.2566f - 1.5708f + ft * 0.3f;
                line(x, len + 7, x + cosf(an) * 7, len + 7 + sinf(an) * 7, 1.6f, 255, 220, 150, 0.8f);
            }
            glow(x, len + 7, 14, 255, 220, 160, 0.1f);
        }
        break;
    }

    for (int i = 0; i < NP; i++) {
        Part *p = &pt[i];
        p->x += p->vx * (float)dt; p->y += p->vy * (float)dt;
        if (bd == BD_SNOW || bd == BD_BLOSSOM) p->x += sinf(ft + p->ph) * 8 * (float)dt;
        if (bd == BD_DUB || bd == BD_NEON || bd == BD_INCENSE) p->x += sinf(ft * 0.7f + p->ph) * 6 * (float)dt;
        if (bd == BD_RAIN) { if (p->y > 144) { p->y = 98; p->x = (i % 2 ? 418 : 18) + pr() * 76; } }
        if (p->y < -10) { p->y = H + 5; p->x = pr() * W; }
        if (p->y > H + 10) { p->y = -5; p->x = pr() * W; }
        if (p->x < -10) p->x = W + 5;
        if (p->x > W + 10) p->x = -5;
        float tw = 0.5f + 0.5f * sinf(ft * (0.6f + p->s) + p->ph);
        switch (bd) {
        case BD_STARS:    add((int)p->x, (int)p->y, R, G, B, 0.2f + 0.6f * tw * p->s); if (tw > 0.97f && i % 9 == 0) glow(p->x, p->y, 4, R, G, B, 0.4f); break;
        case BD_MOBILE:   add((int)p->x, (int)p->y, 255, 230, 240, 0.2f + 0.4f * tw); break;
        case BD_SUNBEAMS: if (p->y < 230) add((int)p->x, (int)p->y, 255, 230, 180, 0.35f * tw); break;
        case BD_SNOW:     disc(p->x, p->y, 0.5f + p->s * 0.7f, 235, 240, 255, 0.25f + 0.25f * p->s); break;
        case BD_RAIN:     line(p->x, p->y, p->x - 1, p->y - 7, 1, 180, 200, 230, 0.25f); break;
        case BD_BLOSSOM:  ellipse(p->x, p->y, 1.8f, 1.1f, 255, 175, 205, 0.6f); break;
        case BD_TEMPLE:   if (i % 3 == 0) { glow(p->x, p->y, 8, 255, 150, 60, 0.25f); rect((int)p->x - 1, (int)p->y - 2, 3, 4, 255, 190, 110, 0.85f); } break;
        case BD_DUNES:    add((int)p->x, (int)p->y, R, G, B, 0.25f); break;
        case BD_CITY:     if (i % 4 == 0) glow(p->x, 50 + fmodf(p->ph * 30, 60), 9 + 6 * p->s, R, G, B, 0.05f + 0.05f * tw); break;
        case BD_INCENSE: case BD_DUB: case BD_NEON:
            if (i % 5 == 0) glow(p->x, p->y, 20 + 24 * p->s, R, G, B, bd == BD_NEON ? 0.025f : 0.035f);
            break;
        case BD_MOUNTAINS:
            if (i % 8 == 0) glow(p->x, 150 + 20 * sinf(p->ph), 40 + 30 * p->s, R, G, B, 0.03f);
            break;
        case BD_MOON:     if (i % 4 == 0) add((int)p->x, (int)(p->y * 0.4f), R, G, B, 0.3f * tw); break;
        case BD_CATHEDRAL: if (i % 3 == 0 && p->y < 170) add((int)p->x, (int)p->y, 255, 220, 170, 0.2f * tw); break;
        case BD_BEAMS:    if (i % 2 == 0) add((int)p->x, (int)p->y, R, G, B, 0.2f * tw); break;
        default: break;
        }
    }
}

/* ------------------------------------------------------------------ */
/* score, stage, sections, conductor                                    */
/* ------------------------------------------------------------------ */
#define STAFF_X0 36
#define STAFF_X1 476
#define STAFF_Y  34      /* top line */
#define STAFF_SP 9       /* line spacing */
#define NOW_X    404
#define RHY_Y    (STAFF_Y + 4 * STAFF_SP + 17)   /* percussion line */

/* experimental: the staff lines breathe gently */
static float wave(float x, int k, double now)
{
    if (!xp_on) return 0;
    return (1.0f + 1.5f * xw) * sinf(x * 0.035f + k * 0.9f + (float)now * 0.8f);
}

static void score(const ComposerView *v)
{
    /* a soft panel behind the staff so the notes stand out */
    for (int y = STAFF_Y - 14; y < RHY_Y + 8; y++)
        for (int x = STAFF_X0 - 8; x < STAFF_X1 + 8; x++) {
            float ex = x < STAFF_X0 + 30 ? (x - STAFF_X0 + 8) / 38.f : x > STAFF_X1 - 30 ? (STAFF_X1 + 8 - x) / 38.f : 1;
            blend(x, y, 0, 0, 0, 0.22f * ex);
        }
    for (int k = 0; k < 5; k++) for (int x = STAFF_X0; x < STAFF_X1; x++) {
        float edge = x < STAFF_X0 + 34 ? (x - STAFF_X0) / 34.f : x > STAFF_X1 - 34 ? (STAFF_X1 - x) / 34.f : 1;
        blend(x, (int)(STAFF_Y + k * STAFF_SP + wave((float)x, k, v->now) + 0.5f), lt[0] * 0.7f, lt[1] * 0.7f, lt[2] * 0.7f, 0.55f * edge);
    }
    if (v->used[S_RHYTHM])
        for (int x = STAFF_X0 + 40; x < STAFF_X1 - 40; x++) {
            float edge = x < STAFF_X0 + 80 ? (x - STAFF_X0 - 40) / 40.f : x > STAFF_X1 - 80 ? (STAFF_X1 - 40 - x) / 40.f : 1;
            blend(x, RHY_Y, lt[0] * 0.6f, lt[1] * 0.6f, lt[2] * 0.6f, 0.25f * edge);
        }
    /* the "now" line, pulsing with the beat */
    float pulse = 1 - (float)v->beat_phase;
    float flick = xp_on ? 0.6f + 0.4f * sinf((float)v->now * 17.f) * sinf((float)v->now * 5.3f) : 1;
    for (int y = STAFF_Y - 10; y < STAFF_Y + 4 * STAFF_SP + 10; y++) {
        if (xp_on && (y / 3) % 2) continue;   /* experimental: a broken, flickering line */
        add(NOW_X, y, lt[0], lt[1], lt[2], (0.3f + 0.2f * pulse) * flick);
        add(NOW_X - 1, y, lt[0], lt[1], lt[2], 0.08f);
        add(NOW_X + 1, y, lt[0], lt[1], lt[2], 0.08f);
    }
    static const int LET[12] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    float mid = STAFF_Y + 2 * STAFF_SP, half = STAFF_SP / 2.f;
    for (int i = 0; i < SCORE_N; i++) {
        const ScoreNote *n = &v->score[i];
        if (n->t <= 0) continue;
        float age = (float)(v->now - n->t);
        float x = NOW_X - age * 34;
        if (x < STAFF_X0 + 2 || age < 0) continue;
        int step = (n->note / 12) * 7 + LET[n->note % 12];
        while (step < 36) step += 7;
        while (step > 46) step -= 7;
        float y = mid - (step - 41) * half + wave(x, 2, v->now);
        float fade = x < STAFF_X0 + 50 ? (x - STAFF_X0) / 50.f : 1;
        float fresh = age < 0.6f ? 1 - age / 0.6f : 0;
        const float *c = SCOL[n->section];
        /* ledger lines above and below the staff */
        if (y < STAFF_Y - 1) for (float ly = STAFF_Y - STAFF_SP; ly >= y - 1; ly -= STAFF_SP) line(x - 8, ly, x + 8, ly, 1, lt[0] * 0.7f, lt[1] * 0.7f, lt[2] * 0.7f, 0.5f * fade);
        if (y > STAFF_Y + 4 * STAFF_SP + 1) for (float ly = STAFF_Y + 5 * STAFF_SP; ly <= y + 1; ly += STAFF_SP) line(x - 8, ly, x + 8, ly, 1, lt[0] * 0.7f, lt[1] * 0.7f, lt[2] * 0.7f, 0.5f * fade);
        if (n->section == S_RHYTHM) {   /* percussion lives on its own quiet line below */
            float ry = RHY_Y + (n->note < 60 ? 3 : n->note < 84 ? 0 : -3);
            float rr = n->note < 84 ? 1.8f : 1.1f;
            if (fresh > 0) glow(x, ry, 5 + 3 * fresh, c[0], c[1], c[2], 0.35f * fresh);
            disc(x, ry, rr, c[0], c[1], c[2], (n->note < 84 ? 0.6f : 0.35f) * fade);
            continue;
        }
        if (fresh > 0) glow(x, y, 10 + 10 * fresh, c[0], c[1], c[2], 0.7f * fresh);
        /* stem: up for low notes, down for high ones */
        float sx = y > mid ? x + 4.2f : x - 4.2f, sy = y > mid ? y - 20 : y + 20;
        line(sx, y, sx, sy, 1.2f, c[0], c[1], c[2], 0.8f * fade);
        ellipse(x, y, 5.2f, 3.9f, c[0], c[1], c[2], 0.95f * fade);
        if (xp_on && i % 3 == 1) ellipse(x, y, 3.3f, 2.1f, bg[0] * 0.5f, bg[1] * 0.5f, bg[2] * 0.5f, 0.9f * fade);   /* hollow head */
        if (xp_on && i % 4 == 1 && x + 17 < NOW_X) ellipse(x + 11, y - 9, 5.2f, 3.9f, c[0], c[1], c[2], 0.25f * fade);              /* a faint echo */
        if (fresh > 0) ellipse(x, y, 2.6f, 1.8f, 255, 255, 255, 0.6f * fresh);
    }
}

static void spotlight(float strength)
{
    for (int y = 0; y < H; y++) {
        float w = 10 + y * 0.24f, a = (0.025f + 0.08f * y / H) * strength;
        for (int x = (int)(256 - w - 10); x <= (int)(256 + w + 10); x++) {
            float e = (w + 10 - fabsf(x - 256.f)) / 10.f;
            if (xp_on) add(x, y, mix(lt[0], XP_TEAL[0], 0.65f), mix(lt[1], XP_TEAL[1], 0.65f), mix(lt[2], XP_TEAL[2], 0.65f), a * (e > 1 ? 1 : e));
            else add(x, y, lt[0], lt[1] * 0.92f, lt[2] * 0.8f, a * (e > 1 ? 1 : e));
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
        float cx = 256, cy = 252 + k * 34, rx = 232 - k * 70, ry = 100 - k * 40;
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

/* the ensemble is drawn at this scale (1 = the original compact size) */
#define K 1.75f

/* one seated (or standing) player, rim-lit by the section's light */
static void player(float x, float y, int standing, const float *c, float rim)
{
    const float sk[3] = { 16, 13, 13 };
    if (standing) {
        float body[8] = { x - 4.5f * K, y + 3 * K, x + 4.5f * K, y + 3 * K, x + 4 * K, y + 16 * K, x - 4 * K, y + 16 * K };
        poly(body, 4, sk, 1);
    } else {
        ellipse(x, y + 7 * K, 5.5f * K, 4.5f * K, sk[0], sk[1], sk[2], 1);
        rect((int)(x - 5 * K), (int)(y + 10 * K), (int)(10 * K), 3, 40, 32, 28, 0.9f);    /* chair */
    }
    disc(x, y, 3.4f * K, sk[0], sk[1], sk[2], 1);
    for (int k = -3; k <= 3; k++) add((int)x + k, (int)(y - 3.4f * K + (k * k) / 3.5f), c[0], c[1], c[2], rim * (1 - fabsf((float)k) / 4));
}

/* a small music stand with a reading lamp, between player and conductor */
static void stand(float x, float y, float lamp)
{
    line(x, y + 2 * K, x, y + 8 * K, 1.2f, 34, 28, 25, 1);
    line(x - 3.5f * K, y, x + 3.5f * K, y - 1 * K, 1.8f, 40, 34, 30, 1);
    if (lamp > 0) { add((int)x, (int)(y - 1), 255, 215, 150, 0.6f * lamp); glow(x, y, 5 * K, 255, 210, 140, 0.15f * lamp); }
}

static void section(const ComposerView *v, int s, int selected, double t)
{
    float cx = SPOS[s][0], cy = SPOS[s][1];
    if (xp_on) {   /* experimental: each section drifts a little off its seats */
        cx += (1.5f + 3.f * xw) * sinf((float)t * 0.55f + s * 1.9f);
        cy += (1.f + 2.f * xw) * sinf((float)t * 0.43f + s * 2.7f);
    }
    const float *c = SCOL[s];
    int used = v->used[s], hush = v->hushed[s];
    float act = (float)v->activity[s];
    int live = used && !hush;
    float rim = !used ? 0 : hush ? 0.12f : 0.3f + 0.6f * act;
    float lamp = !used ? 0 : hush ? 0.3f : 1;
    const float wood[3] = { 92, 56, 34 }, brass[3] = { 205, 165, 85 }, silver[3] = { 185, 188, 198 };
    float tt = (float)t;

    /* a pool of light on the floor under the section */
    if (live) {
        float rx = 30 * K, ry = 10 * K;
        for (int y = (int)(cy - 2 * K); y <= (int)(cy + 18 * K); y++) for (int x = (int)(cx - rx); x <= (int)(cx + rx); x++) {
            float dx = (x - cx) / rx, dy = (y - cy - 8 * K) / ry, d = dx * dx + dy * dy;
            if (d < 1) add(x, y, c[0], c[1], c[2], (0.06f + 0.22f * act) * (1 - d));
        }
        glow(cx, cy - 6 * K, (14 + 18 * act) * K, c[0], c[1], c[2], 0.12f + 0.35f * act);
    }
    if (!used) {   /* empty chairs and dark stands */
        int n = s == S_SOLOIST ? 1 : s == S_BASS || s == S_RHYTHM ? 2 : 3;
        for (int i = 0; i < n; i++) {
            float x = cx + (i - (n - 1) / 2.f) * 13 * K;
            rect((int)(x - 4 * K), (int)(cy + 6 * K), (int)(8 * K), 3, 40, 33, 29, 0.7f);
            line(x - 3 * K, cy - 1 * K, x - 3 * K, cy + 7 * K, 1.2f, 40, 33, 29, 0.7f);
        }
    }
    float mv = live ? (0.3f + act) : 0;   /* gentle movement while playing */

    if (used) switch (s) {
    case S_STRINGS:   /* violins under the chin, bows moving */
        for (int i = 0; i < 3; i++) {
            float x = cx + (i - 1) * 14 * K, y = cy - 4 * K + (i == 1 ? -2 * K : 0);
            player(x, y, 0, c, rim);
            ellipse(x - 3 * K, y + 4 * K, 3.5f * K, 1.8f * K, wood[0], wood[1], wood[2], 1);
            float bow = sinf(tt * 2.2f + i * 1.7f) * 4 * K * mv;
            line(x - 1 * K + bow, y + 1 * K, x + 7 * K + bow, y + 6 * K, 1.2f, 225, 215, 195, 0.8f);
            stand(x, y + 15 * K, lamp);
        }
        break;
    case S_WINDS:     /* flutes and clarinets */
        for (int i = 0; i < 3; i++) {
            float x = cx + (i - 1) * 14 * K, y = cy - 4 * K + (i == 1 ? -2 * K : 0);
            player(x, y, 0, c, rim);
            if (i == 1) line(x - 1 * K, y + 2 * K, x + 9 * K, y + 1 * K - mv * K, 1.5f, silver[0], silver[1], silver[2], 0.9f);   /* flute */
            else line(x, y + 3 * K, x + 1 * K, y + 11 * K, 2, 40, 30, 26, 1);                                                    /* clarinet */
            stand(x, y + 15 * K, lamp);
        }
        break;
    case S_SOLOIST: { /* stands alone in a narrow spotlight */
        float y = cy - 10 * K - mv * 0.6f * K * sinf(tt * 1.1f);
        if (live) for (int yy = 92; yy < (int)(cy + 8 * K); yy++) {
            float w = 2 + (yy - 92) * 0.18f;
            for (int x = (int)(cx - w); x <= (int)(cx + w); x++) add(x, yy, c[0], c[1], c[2], (0.03f + 0.08f * act) * (1 - fabsf(x - cx) / (w + 1)));
        }
        player(cx, y, 1, c, rim);
        line(cx + 2 * K, y + 3 * K, cx + 9 * K, y + 9 * K - mv * K, 1.8f, brass[0], brass[1], brass[2], 0.9f);   /* horn-like instrument */
        disc(cx + 9.5f * K, y + 9.5f * K - mv * K, 1.8f * K, brass[0], brass[1], brass[2], 0.9f);
        stand(cx - 6 * K, cy + 8 * K, lamp);
        break; }
    case S_BELLS: {   /* a rack of tubular bells and a player */
        float x0 = cx - 12 * K, y0 = cy - 14 * K;
        line(x0, y0, x0, y0 + 24 * K, 1.8f, 50, 40, 32, 1);
        line(x0 + 20 * K, y0, x0 + 20 * K, y0 + 24 * K, 1.8f, 50, 40, 32, 1);
        line(x0, y0, x0 + 20 * K, y0, 1.8f, 50, 40, 32, 1);
        for (int k = 0; k < 5; k++) {
            float bx = x0 + (3.5f + k * 3.3f) * K, len = (18 - k * 2.2f) * K;
            float shim = live ? act * (0.5f + 0.5f * sinf(tt * 9 + k * 1.3f)) : 0;
            line(bx, y0 + 1 * K, bx, y0 + 1 * K + len, 2.1f, brass[0] * 0.75f, brass[1] * 0.75f, brass[2] * 0.75f, 1);
            if (shim > 0.05f) line(bx, y0 + 2 * K, bx, y0 + 1 * K + len, 1.2f, 255, 240, 200, 0.5f * shim);
        }
        player(cx + 15 * K, cy - 4 * K, 0, c, rim);
        float mallet = live ? sinf(tt * 3) * 3 * K * act : 0;
        line(cx + 12 * K, cy, cx + 6 * K, cy - 7 * K + mallet, 1.2f, 200, 190, 170, 0.8f);
        stand(cx + 15 * K, cy + 11 * K, lamp);
        break; }
    case S_BASS:      /* double basses, taller than their players */
        for (int i = 0; i < 2; i++) {
            float x = cx + (i ? 9 : -9) * K, y = cy - 6 * K;
            player(x - 4 * K, y + 2 * K, 1, c, rim);
            ellipse(x + 2 * K, y + 6 * K, 3.6f * K, 4.2f * K, wood[0], wood[1], wood[2], 1);
            ellipse(x + 2 * K, y + 12 * K, 4.6f * K, 5.2f * K, wood[0], wood[1], wood[2], 1);
            line(x + 2 * K, y + 6 * K, x + 2 * K, y - 9 * K, 1.5f, 40, 26, 18, 1);
            float bow = sinf(tt * 1.6f + i) * 3 * K * mv;
            line(x - 4 * K + bow, y + 9 * K, x + 7 * K + bow, y + 12 * K, 1.2f, 225, 215, 195, 0.8f);
        }
        stand(cx, cy + 15 * K, lamp);
        break;
    case S_RHYTHM: {  /* a pair of drums whose skins flash with each hit */
        float y = cy + 2 * K;
        player(cx, cy - 8 * K, 0, c, rim);
        for (int i = 0; i < 2; i++) {
            float x = cx + (i ? 9 : -9) * K;
            ellipse(x, y + 4 * K, 7 * K, 4.5f * K, 120, 70, 40, 1);                     /* shell */
            ellipse(x, y, 7 * K, 2.6f * K, 150, 138, 120, 0.9f);                        /* skin */
            if (live) ellipse(x, y, 6 * K, 2 * K, 255, 240, 210, 0.45f * act * act);
        }
        float stick = live ? sinf(tt * 6) * 2 * K * act : 0;
        line(cx - 3 * K, cy - 2 * K, cx - 8 * K, y - 1 * K + stick, 1.2f, 200, 190, 170, 0.8f);
        line(cx + 3 * K, cy - 2 * K, cx + 8 * K, y - 1 * K - stick, 1.2f, 200, 190, 170, 0.8f);
        break; }
    }

    if (xp_on && used && s % 2 == 0) {   /* a faint echo of the section, slightly out of place */
        float ex = cx + 7 * K, ey = cy - 13 * K, r = 4.2f * K;
        float ea = (0.12f + 0.25f * act) * (hush ? 0.4f : 1);
        for (int a = 0; a < 40; a++) {
            float ang = a / 40.f * 6.2832f;
            add((int)(ex + cosf(ang) * r), (int)(ey + sinf(ang) * r), c[0], c[1], c[2], ea);
        }
    }
    if (live && act > prev_act[s] + 0.2f)
        for (int k = 0; k < NSP; k++) if (sp[k].life <= 0) {
            sp[k] = (Spark){ cx + (pr() - 0.5f) * 16 * K, cy - 12 * K, -12 - pr() * 12, 1.f, s }; break;
        }
    prev_act[s] = act;

    char label[24];
    snprintf(label, sizeof(label), "%s", hush ? "rest" : SECTION_NAMES[s]);
    float la = !used ? 0.3f : selected ? 1.0f : 0.75f;
    float lr = hush ? 130 : c[0], lg = hush ? 130 : c[1], lb = hush ? 130 : c[2];
    /* labels and seat numbers stay put even when the players drift */
    int ly = (int)(SPOS[s][1] + (s == S_RHYTHM ? 12 : 20) * K);
    int tw = text_w(label, 2), bx = (int)SPOS[s][0] - (tw + 21) / 2;
    /* the Tonitor track number, in that track's colour, like a seat number */
    float ba = !used ? 0.35f : hush ? 0.5f : 1.f;
    disc(bx + 7.5f, ly + 6.5f, 8.5f, c[0], c[1], c[2], ba);
    char num[4]; snprintf(num, sizeof(num), "%d", SCH[s] < 1 || SCH[s] > 9 ? (s + 1) % 10 : SCH[s]);
    text_c(num, bx + 8, ly, 2, 12, 10, 10, ba);
    text(label, bx + 21, ly, 2, lr, lg, lb, la);
    if (selected && used) {
        float a = 0.6f + 0.3f * sinf((float)t * 4);
        line(bx - 2, ly + 17, bx + tw + 23, ly + 17, 1.5f, c[0], c[1], c[2], a);
    }
}

#define NTRAIL 14
static float trail[NTRAIL][2]; static int trail_i;
static float hand_x = 300, hand_y = 262;

/* tapered stroke (sleeves), with an optional rim light along its upper edge */
static void limb(float x0, float y0, float x1, float y1, float w0, float w1, const float *c, float rim)
{
    float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy) + 0.001f;
    int n = (int)(len * 1.5f) + 1;
    float nx = -dy / len, ny = dx / len;          /* normal; flip it to point upward */
    if (ny > 0) { nx = -nx; ny = -ny; }
    for (int i = 0; i <= n; i++) {
        float t = (float)i / n, w = w0 + (w1 - w0) * t;
        float px = x0 + dx * t, py = y0 + dy * t;
        disc(px, py, w * 0.5f, c[0], c[1], c[2], 1);
        if (rim > 0) add((int)(px + nx * w * 0.5f), (int)(py + ny * w * 0.5f), lt[0], lt[1], lt[2], rim);
    }
}
/* convex polygon fill (body shapes) */
static void poly(const float *xy, int n, const float *c, float a)
{
    float y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < n; i++) { if (xy[2 * i + 1] < y0) y0 = xy[2 * i + 1]; if (xy[2 * i + 1] > y1) y1 = xy[2 * i + 1]; }
    for (int y = (int)y0; y <= (int)y1; y++) {
        float fy = y + 0.5f, lo = 1e9f, hi = -1e9f;
        for (int i = 0; i < n; i++) {
            float ax = xy[2 * i], ay = xy[2 * i + 1], bx = xy[2 * ((i + 1) % n)], by = xy[2 * ((i + 1) % n) + 1];
            if ((ay <= fy && by > fy) || (by <= fy && ay > fy)) {
                float x = ax + (fy - ay) / (by - ay) * (bx - ax);
                if (x < lo) lo = x;
                if (x > hi) hi = x;
            }
        }
        for (int x = (int)lo; x <= (int)hi; x++) blend(x, y, c[0], c[1], c[2], a);
    }
}

static void conductor(const ComposerView *v, double t, double dt, int selected)
{
    float bow = 0;
    if (v->state == ST_BOW) {
        float k = (float)(v->now - v->state_t);
        bow = k < 1.2f ? k / 1.2f : k < 3.2f ? 1 : k < 4.4f ? 1 - (k - 3.2f) / 1.2f : 0;
    }
    const float sil[3] = { 9, 8, 9 };
    const float coat[3] = { 14, 12, 13 };

    /* music stand, just in front of the conductor */
    line(222, 344, 222, 304, 1.6f, 30, 26, 24, 1);
    {
        float desk[8] = { 205, 296, 240, 293, 242, 303, 207, 306 };
        poly(desk, 4, (const float[3]){ 34, 29, 26 }, 1);
        glow(223, 296, 16, 255, 220, 160, 0.12f);   /* a little lamp on the score */
        line(208, 296, 239, 293, 1, 230, 215, 185, 0.55f);
    }

    /* podium with a lit front edge and the conductor's shadow */
    rect(222, 346, 68, 38, 30, 24, 20, 1);
    rect(216, 342, 80, 6, 52, 42, 34, 1);
    for (int x = 216; x < 296; x++) add(x, 342, lt[0], lt[1], lt[2], 0.25f);
    ellipse(256, 345, 26, 3, 10, 8, 8, 0.7f);

    /* a small dip on each beat, a lean when the music swells */
    float ph = (float)v->beat_phase;
    float dip = v->beats_per_bar > 0 && v->state == ST_PLAYING ? 1.4f * powf(1 - ph, 4) * (0.4f + (float)v->intensity) : 0;
    float lean = ((float)v->intensity - 0.5f) * 3;
    float cx = 256, by = 300 + bow * 10 + dip;
    float sway = sinf((float)t * 0.9f) * 1.2f;

    /* tails of the coat, with a vent in the middle */
    float tl[8] = { cx - 15, by + 26, cx - 1, by + 27, cx - 2 + sway * 0.4f, 347, cx - 15 + sway, 351 };
    float tr[8] = { cx + 1, by + 27, cx + 15, by + 26, cx + 15 + sway, 351, cx + 2 + sway * 0.4f, 347 };
    poly(tl, 4, coat, 1);
    poly(tr, 4, coat, 1);
    /* back of the jacket: broad at the shoulders, narrow at the waist */
    float back[12] = { cx - 19 + lean, by + 1, cx + 19 + lean, by + 1, cx + 17, by + 12, cx + 15, by + 29, cx - 15, by + 29, cx - 17, by + 12 };
    poly(back, 6, coat, 1);
    line(cx + lean * 0.5f, by + 6, cx, by + 28, 1, 26, 22, 22, 0.8f);   /* centre seam */
    disc(cx - 15 + lean, by + 4, 6.5f, coat[0], coat[1], coat[2], 1);
    disc(cx + 15 + lean, by + 4, 6.5f, coat[0], coat[1], coat[2], 1);
    /* rim light across the shoulders */
    for (int x = -20; x <= 20; x++) {
        float yy = by - 2 + (x * x) / 70.f;
        add((int)(cx + x + lean), (int)yy, lt[0], lt[1], lt[2], 0.32f * (1 - fabsf((float)x) / 22.f));
    }

    /* head turns a little toward the section in view */
    float look = selected >= 0 ? (SPOS[selected][0] - 256) / 140.f * 3 : 0;
    float hx = cx + look + lean, hy = by - 16 + bow * 8;
    rect((int)(cx - 4 + lean), (int)(hy + 6), 8, 8, sil[0], sil[1], sil[2], 1);                 /* neck */
    line(cx - 6 + lean, by - 3, cx + 6 + lean, by - 3, 1.6f, 225, 220, 210, 0.85f);           /* shirt collar */
    disc(hx - 9, hy + 1, 2, sil[0], sil[1], sil[2], 1);                                        /* ears */
    disc(hx + 9, hy + 1, 2, sil[0], sil[1], sil[2], 1);
    ellipse(hx, hy, 9.5f, 10.5f, sil[0], sil[1], sil[2], 1);
    ellipse(hx, hy - 3, 10, 8.5f, 5, 4, 5, 1);                                                /* hair */
    for (int a = 0; a < 48; a++) {
        float ang = 3.3f + a / 48.f * 2.8f;
        add((int)(hx + cosf(ang) * 10.4f), (int)(hy - 3 + sinf(ang) * 9.2f), lt[0], lt[1], lt[2], 0.4f);
    }

    /* baton hand: beat pattern, free arcs, or pointing at a cue */
    float amp = 0.55f + 0.65f * (float)v->intensity;
    float gx, gy;
    int beat = v->beat_in_bar;
    if (v->beats_per_bar > 0 && v->state == ST_PLAYING) {
        static const float P4[4][2] = { {0,20}, {-24,13}, {26,13}, {4,-7} };
        static const float P3[3][2] = { {0,20}, {24,13}, {4,-7} };
        static const float P2[2][2] = { {0,20}, {4,-5} };
        const float (*P)[2] = v->beats_per_bar == 3 ? P3 : v->beats_per_bar == 2 ? P2 : P4;
        int n = v->beats_per_bar == 3 ? 3 : v->beats_per_bar == 2 ? 2 : 4;
        int a = beat % n, b = (a + 1) % n;
        /* fast fall into the beat, rebound, glide to the next */
        float e = ph < 0.15f ? ph / 0.15f * 0.2f : 0.2f + 0.8f * (ph - 0.15f) / 0.85f;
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
    if (v->state == ST_BOW) { tx = 292; ty = 304 + bow * 18; }
    if (v->state == ST_PAUSED) { tx = 304; ty = 232; }
    float follow = (float)(dt * 14); if (follow > 1) follow = 1;
    hand_x += (tx - hand_x) * follow; hand_y += (ty - hand_y) * follow;

    /* right arm: sleeve tapers to a white cuff, then the hand and baton */
    float sx = cx + 16 + lean, sy = by + 3;
    float ex = (sx + hand_x) / 2 + 10, ey = (sy + hand_y) / 2 + 8;
    limb(sx, sy, ex, ey, 9, 7, coat, 0.3f);
    limb(ex, ey, hand_x, hand_y, 7, 5, coat, 0.3f);
    float ux = hand_x - ex, uy = hand_y - ey, ul = sqrtf(ux * ux + uy * uy) + 0.001f;
    disc(hand_x - ux / ul * 2, hand_y - uy / ul * 2, 2.6f, 215, 210, 200, 0.9f);   /* cuff */
    disc(hand_x + ux / ul * 1.5f, hand_y + uy / ul * 1.5f, 2.8f, 40, 30, 28, 1);    /* hand */
    float dx = hand_x - sx, dy = hand_y - sy - 25, l = sqrtf(dx * dx + dy * dy) + 0.001f;
    float bx = hand_x + dx / l * 28, byy = hand_y + dy / l * 28;
    line(hand_x, hand_y, bx, byy, 1.5f, 240, 234, 218, 1);
    trail[trail_i][0] = bx; trail[trail_i][1] = byy; trail_i = (trail_i + 1) % NTRAIL;
    for (int i = 0; i < NTRAIL; i++) {
        int k = (trail_i + i) % NTRAIL;
        if (xp_on) glow(trail[k][0], trail[k][1], 4 + i * 0.4f, XP_TEAL[0], XP_TEAL[1], XP_TEAL[2], 0.04f + 0.05f * i / NTRAIL);
        else glow(trail[k][0], trail[k][1], 3 + i * 0.3f, lt[0], lt[1], lt[2], 0.02f + 0.03f * i / NTRAIL);
    }
    if (xp_on) glow(bx, byy, 8, XP_TEAL[0], XP_TEAL[1], XP_TEAL[2], 0.45f);
    else glow(bx, byy, 7, lt[0], lt[1], lt[2], 0.4f);

    /* left hand: rises with the music, palm calming it when quiet */
    float lift = v->state == ST_PAUSED ? 40 : (float)v->intensity * 34 + 4 * sinf((float)t * 0.8f);
    float lx = 211 - 4 * sinf((float)t * 0.5f), ly = 312 - lift + bow * 28;
    float lsx = cx - 16 + lean, lsy = by + 3;
    float lex = (lsx + lx) / 2 - 10, ley = (lsy + ly) / 2 + 9;
    limb(lsx, lsy, lex, ley, 9, 7, coat, 0.3f);
    limb(lex, ley, lx, ly, 7, 5, coat, 0.3f);
    float wx = lx - lex, wy = ly - ley, wl = sqrtf(wx * wx + wy * wy) + 0.001f;
    disc(lx - wx / wl * 2, ly - wy / wl * 2, 2.6f, 215, 210, 200, 0.9f);
    ellipse(lx + wx / wl * 2, ly + wy / wl * 2 - 1, 3.2f, 3.8f, 40, 30, 28, 1);
}

/* ------------------------------------------------------------------ */
/* recording badges and the kept-pieces list                            */
static int badge_keep, badge_rec, badge_replay;
void scene_set_badges(int keep, int rec, int replay) { badge_keep = keep; badge_rec = rec; badge_replay = replay; }

static int help_open;
void scene_set_help(int on) { help_open = on; }

static void draw_help(void)
{
    static const char *rows[][2] = {
        { "LEFT/RIGHT", "CHOOSE SECTION" }, { "A", "CUE SECTION" }, { "B", "HUSH SECTION" },
        { "Y HOLD", "CRESCENDO" }, { "X", "NEXT PROGRAMME" }, { "L1/R1", "SPARSER/FULLER" },
        { "L2/R2", "ENSEMBLE SIZE" }, { "START", "STOP ALL" }, { "SELECT", "NEW KEY" },
        { "SEL+A", "KEEP PIECE" }, { "SEL+Y", "RECORD ALL" }, { "SEL+X", "KEPT PIECES" },
        { "SEL+B", "CONCERT MODE" }, { "SEL+R1", "EXPERIMENTAL" }, { "SEL+LEFT/RT", "WEIRDNESS" },
        { "SEL+UP/DN", "BRIGHTNESS" }, { "SEL+START", "QUIT" } };
    int n = (int)(sizeof(rows) / sizeof(rows[0]));
    rect(0, 0, W, H, 0, 0, 0, 0.45f);
    int x0 = 60, y0 = 12, w = 392, h = 32 + n * 19 + 6;
    rect(x0, y0, w, h, 8, 7, 9, 0.96f);
    for (int x = x0; x < x0 + w; x++) { blend(x, y0, lt[0], lt[1], lt[2], 0.5f); blend(x, y0 + h - 1, lt[0], lt[1], lt[2], 0.5f); }
    text("CONTROLS", x0 + 12, y0 + 9, 2, lt[0], lt[1], lt[2], 0.95f);
    for (int i = 0; i < n; i++) {
        int y = y0 + 34 + i * 19;
        text(rows[i][0], x0 + 12, y, 2, lt[0], lt[1], lt[2], 1.0f);
        text(rows[i][1], x0 + 146, y, 2, lt[0], lt[1], lt[2], 0.7f);
    }
}

static const char **lib_titles; static int lib_n, lib_sel, lib_open;
void scene_set_library(int open, const char **titles, int n, int sel) { lib_open = open; lib_titles = titles; lib_n = n; lib_sel = sel; }

static void draw_library(const char **titles, int n, int sel, double t)
{
    rect(0, 0, W, H, 0, 0, 0, 0.45f);
    int x0 = 28, y0 = 58, w = 456, h = 272;
    rect(x0, y0, w, h, 8, 7, 9, 0.97f);
    for (int x = x0; x < x0 + w; x++) { blend(x, y0, lt[0], lt[1], lt[2], 0.5f); blend(x, y0 + h - 1, lt[0], lt[1], lt[2], 0.5f); }
    text("KEPT PIECES", x0 + 12, y0 + 10, 2, lt[0], lt[1], lt[2], 0.95f);
    if (n == 0) {
        text("NOTHING KEPT YET", x0 + 12, y0 + 48, 2, lt[0], lt[1], lt[2], 0.85f);
        text("WHILE A PIECE PLAYS,", x0 + 12, y0 + 78, 2, lt[0], lt[1], lt[2], 0.7f);
        text("PRESS SELECT + A", x0 + 12, y0 + 96, 2, lt[0], lt[1], lt[2], 0.7f);
    }
    int rows = 10, top = sel - rows / 2;
    if (top > n - rows) top = n - rows;
    if (top < 0) top = 0;
    for (int i = top; i < n && i < top + rows; i++) {
        int y = y0 + 38 + (i - top) * 19;
        if (i == sel) {
            float a = 0.25f + 0.1f * sinf((float)t * 4);
            rect(x0 + 6, y - 3, w - 12, 19, lt[0], lt[1], lt[2], a);
        }
        char line_[48];
        if ((int)strlen(titles[i]) > 36) snprintf(line_, sizeof(line_), "%.35s.", titles[i]);
        else snprintf(line_, sizeof(line_), "%s", titles[i]);
        text(line_, x0 + 12, y, 2, lt[0], lt[1], lt[2], i == sel ? 1.f : 0.7f);
    }
    text("A PLAY  B CLOSE", x0 + 12, y0 + h - 22, 2, lt[0], lt[1], lt[2], 0.6f);
}

/* ------------------------------------------------------------------ */
/* brightness: lifts the dark parts of the picture for small handheld screens */
static unsigned char LUT[256];
static int bright_level = -1;
void scene_set_brightness(int level)
{
    if (level < 0) level = 0;
    if (level > 4) level = 4;
    if (level == bright_level) return;
    bright_level = level;
    static const float gam[5] = { 1.0f, 1.35f, 1.65f, 1.95f, 2.3f };
    static const float lift[5] = { 0, 6, 12, 18, 24 };
    for (int i = 0; i < 256; i++) {
        float v = 255.f * powf(i / 255.f, 1.f / gam[level]);
        v = lift[level] + v * (255 - lift[level]) / 255.f;
        LUT[i] = (unsigned char)cl8(v);
    }
}
int scene_get_brightness(void) { return bright_level; }

static void apply_brightness(uint32_t *fb)
{
    if (bright_level <= 0) return;
    for (int i = 0; i < W * H; i++) {
        uint32_t c = fb[i];
        fb[i] = 0xFF000000u | ((uint32_t)LUT[(c >> 16) & 255] << 16) | ((uint32_t)LUT[(c >> 8) & 255] << 8) | LUT[c & 255];
    }
}

void scene_init(void) { if (bright_level < 0) scene_set_brightness(2); memset(sp, 0, sizeof(sp)); for (int i = 0; i < NTRAIL; i++) { trail[i][0] = 326; trail[i][1] = 240; } }

static int hall_dirty;
static const char *ROMAN[] = { "I", "II", "III", "IV", "V", "VI" };

void scene_draw(uint32_t *fb, const ComposerView *v, double t, double dt, int selected,
                int connected, const char *toast, float toast_a)
{
    FB = fb;
    if (v->experimental != xp_on) hall_dirty = 1;
    xp_on = v->experimental; xw = v->weird / 10.f;
    const float *p = PAL[v->palette % 20];
    float k = (float)(dt * 0.6); if (k > 1) k = 1;
    for (int i = 0; i < 3; i++) { bg[i] += (p[i] - bg[i]) * k; lt[i] += (p[3 + i] - lt[i]) * k; }

    /* the hall itself changes slowly: redraw it a few times a second only */
    static uint32_t hall[W * H];
    static int hall_frames = 0;
    if (strcmp(v->backdrop, cur_backdrop)) {   /* new programme: new set */
        snprintf(cur_backdrop, sizeof(cur_backdrop), "%s", v->backdrop);
        bd = 0;
        for (int i = 0; i < BD_N; i++) if (!strcmp(BD_NAMES[i], v->backdrop)) bd = i;
        seed_particles();
        hall_frames = 0;
    }
    if (hall_dirty) { hall_frames = 0; hall_dirty = 0; }
    if (hall_frames-- <= 0) {
        hall_frames = 6;
        FB = hall;
        for (int y = 0; y < H; y++) {
            float f = 1 - 0.55f * y / H;
            uint32_t c = 0xFF000000u | (cl8(bg[0] * f) << 16) | (cl8(bg[1] * f) << 8) | cl8(bg[2] * f);
            for (int x = 0; x < W; x++) hall[y * W + x] = c;
        }
        backdrop_static(t);
        spotlight(0.6f + 0.5f * (float)v->intensity);
        stage();
        FB = fb;
    }
    memcpy(fb, hall, sizeof(hall));
    backdrop_anim(v, t, dt);
    score(v);

    for (int s = 0; s < NSECT; s++) section(v, s, s == selected, t);
    for (int i = 0; i < NSP; i++) if (sp[i].life > 0) {
        sp[i].y += sp[i].vy * (float)dt; sp[i].life -= (float)dt * 0.5f;
        const float *c = SCOL[sp[i].s];
        glow(sp[i].x, sp[i].y, 3, c[0], c[1], c[2], 0.5f * sp[i].life);
    }
    conductor(v, t, dt, selected);

    /* top: programme number and badges on the left, programme name on the right */
    char buf[64];
    float L0 = lt[0], L1 = lt[1], L2 = lt[2];
    if (badge_replay) snprintf(buf, sizeof(buf), "REPLAY");
    else snprintf(buf, sizeof(buf), "%d/%d%s", v->programme_index + 1, v->nprogrammes, v->concert ? " CONCERT" : "");
    text(buf, 8, 4, 2, L0, L1, L2, 0.8f);
    {
        int bx = 8 + text_w(buf, 2) + 10;
        float blink = 0.6f + 0.4f * sinf((float)t * 3);
        if (xp_on && (badge_keep || badge_rec)) {   /* short form, to leave room for KEEP and REC */
            char wb[8]; snprintf(wb, sizeof(wb), "~%d", v->weird);
            text(wb, bx, 4, 2, XP_TEAL[0], XP_TEAL[1], XP_TEAL[2], 0.95f);
            bx += text_w(wb, 2) + 10;
        } else if (xp_on) {   /* experimental badge and weirdness dots */
            text("~EXP", bx, 4, 2, XP_TEAL[0], XP_TEAL[1], XP_TEAL[2], 0.95f);
            bx += text_w("~EXP", 2) + 6;
            int lit = (v->weird + 1) / 2;
            for (int k = 0; k < 5; k++) {
                float dx = bx + 3 + k * 8;
                if (k < lit) disc(dx, 11, 2.6f, XP_TEAL[0], XP_TEAL[1], XP_TEAL[2], 0.95f);
                else for (int a = 0; a < 16; a++) add((int)(dx + cosf(a * 0.3927f) * 2.6f), (int)(11 + sinf(a * 0.3927f) * 2.6f), XP_TEAL[0], XP_TEAL[1], XP_TEAL[2], 0.6f);
            }
            bx += 5 * 8 + 8;
        }
        /* if the words would run into the programme name, keep just the red dots */
        int need = (badge_keep ? 12 + text_w("KEEP", 2) + 10 : 0) + (badge_rec ? 12 + text_w("REC", 2) : 0);
        int words = bx + need < W - 16 - text_w(v->programme, 2) - 8;
        if (badge_keep) {
            disc(bx + 4, 11, 4, 255, 90, 80, blink);
            if (words) { text("KEEP", bx + 12, 4, 2, 255, 140, 120, 0.95f); bx += 12 + text_w("KEEP", 2) + 10; } else bx += 14;
        }
        if (badge_rec) {
            disc(bx + 4, 11, 4, 255, 60, 60, 0.95f);
            if (words) text("REC", bx + 12, 4, 2, 255, 120, 110, 0.95f);
        }
    }
    text_r(v->programme, W - 16, 4, 2, L0, L1, L2, 0.95f);
    disc(W - 7, 11, 3, connected ? 110 : 255, connected ? 230 : 160, connected ? 140 : 60, 0.95f);

    /* bottom left: key, chords, voices */
    snprintf(buf, sizeof(buf), "%s %s", v->key, v->mode);
    text(buf, 8, 334, 2, L0, L1, L2, 0.85f);
    if (v->chord[0]) {
        snprintf(buf, sizeof(buf), "%s > %s", v->chord, v->next_chord);
        if (text_w(buf, 2) > 200) snprintf(buf, sizeof(buf), "%s", v->chord);   /* keep clear of the podium */
        text(buf, 8, 351, 2, L0, L1, L2, 1.0f);
    }
    snprintf(buf, sizeof(buf), "VOICES %d/%d", v->voices, v->voice_budget);
    text(buf, 8, 368, 2, L0, L1, L2, 0.55f);

    /* bottom right: movement, where it is in its arc */
    if (badge_replay) snprintf(buf, sizeof(buf), "B STOP X NEXT");
    else snprintf(buf, sizeof(buf), "MVT %s OF %s", ROMAN[(v->movement - 1) % 6], ROMAN[(v->movements - 1) % 6]);
    text_r(buf, W - 8, 334, 2, L0, L1, L2, 0.85f);
    const char *arc = v->arc < 0.3 ? "rising" : v->arc < 0.72 ? "full" : "fading";
    if (v->density > 0.05) arc = "fuller"; else if (v->density < -0.05) arc = "sparser";
    text_r(arc, W - 8, 351, 2, L0, L1, L2, 1.0f);
    for (int x = 0; x < 96; x++) {
        float aa = x / 96.f, y = 378 - 6 * powf(sinf(3.14159f * aa), 0.7f);
        blend(W - 104 + x, (int)y, L0, L1, L2, 0.3f);
    }
    disc(W - 104 + (float)v->arc * 96, 378 - 6 * powf(sinf(3.14159f * (float)v->arc), 0.7f), 2.5f, L0, L1, L2, 0.95f);

    /* status overlays */
    if (v->state == ST_BOW) {
        float a = (float)fmin(1, (v->now - v->state_t) / 1.5);
        text_c("BRAVO", 256, 100, 3, L0, L1, L2, a * 0.9f);
        text_c("NEXT PIECE SOON", 256, 126, 2, L0, L1, L2, a * 0.6f);
    } else if (v->state == ST_PAUSED) {
        rect(146, 97, 220, 40, 0, 0, 0, 0.65f);
        text_c("FERMATA", 256, 101, 2, L0, L1, L2, 0.95f);
        text_c("START TO RESUME", 256, 119, 2, L0, L1, L2, 0.7f);
    } else if (v->state == ST_CHANGING) {
        text_c(v->change_same ? "INTO EXPERIMENTAL" : "CHANGING PROGRAMME", 256, 101, 2, L0, L1, L2, 0.75f);
    }
    if (!connected) {
        float a = 0.6f + 0.3f * sinf((float)t * 2.5f);
        rect(78, 97, 356, 40, 0, 0, 0, 0.7f);
        text_c("WAITING FOR THE ENSEMBLE", 256, 101, 2, 255, 190, 90, a);
        text_c("PLUG THE FM-1 INTO THE BRICK", 256, 119, 2, 220, 200, 170, 0.7f);
    }

    if (toast && toast[0] && toast_a > 0 && connected && v->state != ST_PAUSED) {
        char tb[42]; snprintf(tb, sizeof(tb), "%s", toast);
        int w = text_w(tb, 2) + 16;
        rect(256 - w / 2, 97, w, 20, 0, 0, 0, 0.6f * toast_a);
        text_c(tb, 256, 100, 2, L0, L1, L2, toast_a);
    }
    if (lib_open) draw_library(lib_titles, lib_n, lib_sel, t);
    if (help_open) draw_help();
    apply_brightness(fb);
}
