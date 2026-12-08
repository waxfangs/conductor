/* Conductor - generative composing engine. See composer.h. */
#include <math.h>
#include <string.h>
#include <stdio.h>
#include "composer.h"

const char *SECTION_NAMES[NSECT] = { "strings", "winds", "soloist", "bells", "bass", "rhythm" };

/* ------------------------------------------------------------------ */
/* random                                                               */
/* ------------------------------------------------------------------ */
static unsigned rs = 12345u;
static unsigned rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static double frand(void) { return (rnd() & 0xFFFFFF) / 16777216.0; }
static int irand(int lo, int hi) { return hi <= lo ? lo : lo + (int)(rnd() % (unsigned)(hi - lo + 1)); }
static int chance(double p) { return frand() < p; }
static double clampd(double x, double a, double b) { return x < a ? a : x > b ? b : x; }

/* ------------------------------------------------------------------ */
/* scales                                                               */
/* ------------------------------------------------------------------ */
typedef struct { const char *name; int n; int iv[7]; } Mode;
enum { M_MAJOR, M_DORIAN, M_PHRYG, M_LYDIAN, M_MIXO, M_MINOR, M_HARMMIN, M_HIJAZ, M_BHAIRAV,
       M_MAJPENT, M_MINPENT, M_HIRA, M_INSEN, M_PELOG, M_SLENDRO, M_WHOLE };
static const Mode MODES[] = {
    { "major",      7, {0,2,4,5,7,9,11} },
    { "dorian",     7, {0,2,3,5,7,9,10} },
    { "phrygian",   7, {0,1,3,5,7,8,10} },
    { "lydian",     7, {0,2,4,6,7,9,11} },
    { "mixolydian", 7, {0,2,4,5,7,9,10} },
    { "minor",      7, {0,2,3,5,7,8,10} },
    { "harm minor", 7, {0,2,3,5,7,8,11} },
    { "hijaz",      7, {0,1,4,5,7,8,10} },
    { "bhairav",    7, {0,1,4,5,7,8,11} },
    { "major pent", 5, {0,2,4,7,9} },
    { "minor pent", 5, {0,3,5,7,10} },
    { "hirajoshi",  5, {0,2,3,7,8} },
    { "in sen",     5, {0,1,5,7,10} },
    { "pelog",      5, {0,1,3,7,8} },
    { "slendro",    5, {0,2,5,7,9} },
    { "whole tone", 6, {0,2,4,6,8,10} },
};

/* experimental mode draws on these less usual colours */
static const int XP_MODES[] = { M_LYDIAN, M_PHRYG, M_HIRA, M_INSEN, M_PELOG, M_BHAIRAV, M_HIJAZ, M_WHOLE, M_DORIAN };
#define N_XP_MODES (int)(sizeof(XP_MODES) / sizeof(XP_MODES[0]))
/* the church modes from brightest to darkest: neighbours differ by one note */
static const int LADDER[] = { M_LYDIAN, M_MAJOR, M_MIXO, M_DORIAN, M_MINOR, M_PHRYG };
#define N_LADDER 6
static const char *NOTE_NAMES[12] = { "C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B" };

/* ------------------------------------------------------------------ */
/* programmes                                                           */
/* ------------------------------------------------------------------ */
enum { X_OFF, X_DRONE, X_PEDAL, X_PAD, X_STAB, X_MELODY, X_SPARKLE, X_ARP,
       X_BASS_LONG, X_BASS_PULSE, X_BASS_WALK, X_RHYTHM };
enum { E_TRIAD, E_SEVENTH, E_NINTH, E_SUS, E_QUARTAL, E_FIFTHS };

typedef struct {
    int style;
    float dens, enter;      /* how busy (0-1), intensity needed to play */
    int lo, hi;             /* register (MIDI notes) */
    int vlo, vhi;           /* velocity range */
    int llo, lhi;           /* note length in 16th steps */
    int rate;               /* arp/melody grid in steps; pad restrike bars; sparkle notes per 10 bars */
    int pat;                /* pattern / contour / voicing size */
} Sect;

typedef struct {
    const char *name, *backdrop;
    int palette;
    int modes[4], nmodes;
    int bpm_lo, bpm_hi;
    int meter;              /* beats per bar, 0 = free time */
    float swing, human;     /* swing as fraction of an 8th; timing looseness in seconds */
    int prog[3][8];         /* chord degree loops, -1 ends */
    int bars_lo, bars_hi;   /* bars per chord */
    int ext;                /* chord colour */
    int movements;
    float min_lo, min_hi;   /* minutes per movement */
    int voices;
    Sect s[NSECT];
} Programme;

#define SD(st,d,e,lo,hi,vlo,vhi,llo,lhi,rate,pat) { st,d,e,lo,hi,vlo,vhi,llo,lhi,rate,pat }
#define SOFF { X_OFF, 0,0, 0,0, 0,0, 0,0, 0,0 }

static const Programme PROGS[] = {
  { "Stillness", "sunbeams", 0, {M_MAJOR, M_LYDIAN, M_MAJPENT}, 3, 40, 50, 0, 0, 0.09f,
    { {0,3,-1}, {0,5,3,-1}, {0,4,5,3,-1} }, 4, 8, E_NINTH, 2, 4, 6, 7,
    { SD(X_DRONE,  .9f, 0,   38,55, 45,65, 0,0, 0,0),
      SD(X_PAD,    .8f, .15f,55,74, 40,60, 0,0, 0,3),
      SD(X_MELODY, .35f,.35f,64,81, 45,70, 8,24, 4,0),
      SD(X_SPARKLE,.4f, .25f,76,96, 35,60, 8,16, 5,0),
      SOFF, SOFF } },

  { "Celestial", "stars", 1, {M_LYDIAN, M_MAJOR}, 2, 46, 56, 0, 0, 0.07f,
    { {0,1,-1}, {0,1,5,4,-1}, {0,4,1,-1} }, 2, 4, E_NINTH, 2, 4, 6, 8,
    { SD(X_DRONE,  .8f, 0,   36,52, 45,65, 0,0, 0,0),
      SD(X_PAD,    .9f, .1f, 55,79, 40,65, 0,0, 0,4),
      SD(X_MELODY, .3f, .45f,67,88, 45,70, 6,20, 2,3),
      SD(X_SPARKLE,.7f, .15f,79,100,35,62, 6,16, 10,0),
      SOFF, SOFF } },

  { "Vast", "mountains", 2, {M_MINOR, M_DORIAN, M_MIXO}, 3, 36, 44, 0, 0, 0.1f,
    { {0,5,3,-1}, {0,3,-1}, {5,3,0,4,-1} }, 3, 6, E_FIFTHS, 2, 5, 7, 8,
    { SD(X_DRONE,  .9f, 0,   31,48, 50,70, 0,0, 0,0),
      SD(X_PAD,    .9f, .2f, 48,72, 40,65, 0,0, 0,4),
      SD(X_MELODY, .2f, .6f, 60,79, 40,62, 16,32, 4,3),
      SD(X_SPARKLE,.25f,.4f, 72,91, 30,55, 12,24, 3,0),
      SD(X_BASS_LONG,.8f,.3f,28,40, 50,70, 0,0, 0,0),
      SD(X_RHYTHM, .5f, .7f, 0,0,   40,60, 24,32, 0,4) } },

  { "Drone Raga", "incense", 3, {M_LYDIAN, M_BHAIRAV, M_DORIAN, M_PHRYG}, 4, 50, 60, 0, 0, 0.06f,
    { {0,-1}, {0,-1}, {0,-1} }, 8, 8, E_FIFTHS, 3, 3, 5, 6,
    { SD(X_PEDAL,  .95f,0,   36,55, 50,65, 0,0, 0,0),
      SD(X_ARP,    .9f, 0,   43,67, 35,55, 10,14, 4,4),
      SD(X_MELODY, .6f, .1f, 60,79, 50,80, 6,20, 2,1),
      SD(X_SPARKLE,.15f,.6f, 72,88, 30,50, 8,16, 2,0),
      SOFF, SOFF } },

  { "Night", "moon", 4, {M_PHRYG, M_MINOR, M_HARMMIN, M_INSEN}, 4, 36, 44, 0, 0, 0.12f,
    { {0,1,-1}, {0,5,1,-1}, {0,3,-1} }, 4, 8, E_TRIAD, 2, 4, 6, 6,
    { SD(X_DRONE,  .9f, 0,   30,46, 45,62, 0,0, 0,0),
      SD(X_PAD,    .5f, .35f,50,67, 35,55, 0,0, 0,2),
      SD(X_MELODY, .2f, .5f, 55,72, 35,58, 16,32, 4,2),
      SD(X_SPARKLE,.2f, .3f, 74,92, 25,50, 12,24, 2,0),
      SD(X_BASS_LONG,.5f,.6f,26,38, 45,62, 0,0, 0,0),
      SD(X_RHYTHM, .4f, .75f,0,0,   30,50, 2,3, 0,5) } },

  { "Tidal", "waves", 5, {M_MAJOR, M_MIXO, M_DORIAN}, 3, 40, 48, 0, 0, 0.08f,
    { {0,4,5,3,-1}, {0,3,-1}, {0,5,-1} }, 2, 4, E_NINTH, 2, 4, 6, 8,
    { SD(X_DRONE,  .7f, 0,   36,50, 45,62, 0,0, 0,0),
      SD(X_PAD,    .9f, .1f, 52,76, 30,75, 0,0, 2,4),
      SD(X_MELODY, .2f, .6f, 64,81, 40,62, 8,24, 4,3),
      SD(X_SPARKLE,.35f,.3f, 76,93, 30,55, 8,16, 4,0),
      SD(X_BASS_LONG,.6f,.4f,31,43, 45,65, 0,0, 0,0),
      SOFF } },

  { "Snowfall", "snow", 6, {M_MAJPENT, M_MINPENT, M_LYDIAN}, 3, 44, 52, 0, 0, 0.08f,
    { {0,3,-1}, {0,5,-1}, {5,3,0,-1} }, 4, 8, E_NINTH, 2, 4, 6, 7,
    { SD(X_DRONE,  .6f, .15f,43,55, 40,58, 0,0, 0,0),
      SD(X_PAD,    .5f, .4f, 55,72, 35,55, 0,0, 0,3),
      SD(X_MELODY, .3f, .3f, 67,86, 40,62, 6,16, 2,2),
      SD(X_SPARKLE,.8f, 0,   76,98, 30,60, 12,24, 15,0),
      SOFF, SOFF } },

  { "Temple Bells", "temple", 7, {M_PELOG, M_SLENDRO}, 2, 60, 76, 4, 0, 0.01f,
    { {0,-1}, {0,3,-1}, {0,2,-1} }, 4, 8, E_FIFTHS, 3, 3, 5, 8,
    { SOFF,
      SD(X_ARP,    .9f, .1f, 60,72, 50,70, 3,4, 4,2),
      SD(X_MELODY, .3f, .5f, 67,84, 45,65, 4,12, 2,1),
      SD(X_ARP,    .8f, .3f, 72,86, 40,62, 1,2, 2,2),
      SD(X_BASS_PULSE,.6f,.3f,36,48, 55,72, 6,8, 0,6),
      SD(X_RHYTHM, .9f, 0,   0,0,   65,88, 24,32, 0,4) } },

  { "Koto Garden", "blossom", 8, {M_HIRA, M_INSEN}, 2, 52, 64, 0, 0, 0.05f,
    { {0,-1}, {0,3,-1}, {0,2,-1} }, 4, 8, E_FIFTHS, 3, 3, 5, 6,
    { SD(X_PEDAL,  .6f, .3f, 38,50, 40,58, 0,0, 0,0),
      SD(X_PAD,    .3f, .5f, 55,70, 35,52, 0,0, 0,2),
      SD(X_MELODY, .5f, .1f, 60,79, 55,85, 2,8, 2,1),
      SD(X_SPARKLE,.5f, .2f, 66,86, 45,72, 2,6, 6,1),
      SOFF, SOFF } },

  { "Desert Modes", "dunes", 9, {M_HIJAZ, M_HARMMIN, M_PHRYG}, 3, 60, 72, 4, 0, 0.02f,
    { {0,1,-1}, {0,-1}, {0,6,1,-1} }, 2, 4, E_TRIAD, 3, 3, 5, 7,
    { SD(X_PEDAL,  .9f, 0,   38,50, 45,62, 0,0, 0,0),
      SD(X_PAD,    .3f, .5f, 55,69, 35,55, 0,0, 0,2),
      SD(X_MELODY, .6f, .15f,62,81, 55,85, 2,8, 2,1),
      SD(X_SPARKLE,.2f, .6f, 74,89, 35,55, 4,10, 3,0),
      SOFF,
      SD(X_RHYTHM, .6f, .4f, 0,0,   50,80, 1,2, 0,7) } },

  { "Minimal", "rings", 10, {M_MAJOR, M_MIXO, M_DORIAN}, 3, 96, 112, 4, 0, 0.004f,
    { {0,5,3,4,-1}, {0,3,-1}, {5,3,0,4,-1} }, 2, 4, E_NINTH, 3, 3, 5, 9,
    { SD(X_PAD,    .6f, .3f, 48,67, 40,58, 0,0, 0,3),
      SD(X_ARP,    .9f, 0,   52,72, 50,70, 2,3, 2,3),
      SD(X_MELODY, .15f,.7f, 67,79, 45,65, 16,32, 8,3),
      SD(X_ARP,    .9f, .2f, 64,84, 40,65, 1,2, 2,3),
      SD(X_BASS_PULSE,.6f,.45f,36,48,55,72, 3,3, 0,4),
      SOFF } },

  { "Kosmische", "synthgrid", 11, {M_MINOR, M_DORIAN, M_PHRYG}, 3, 100, 120, 4, 0, 0.003f,
    { {0,-1}, {0,5,-1}, {0,3,5,-1} }, 4, 8, E_SEVENTH, 3, 3, 5, 9,
    { SD(X_DRONE,  .5f, .2f, 36,48, 40,58, 0,0, 0,0),
      SD(X_PAD,    .5f, .5f, 52,72, 35,55, 0,0, 0,3),
      SD(X_MELODY, .25f,.65f,64,84, 45,70, 4,12, 2,0),
      SD(X_ARP,    .9f, .3f, 60,84, 40,70, 1,1, 1,1),
      SD(X_BASS_PULSE,.9f,0, 33,48, 60,88, 1,2, 0,2),
      SD(X_RHYTHM, .5f, .55f,0,0,   30,60, 1,1, 0,3) } },

  { "Downtempo", "city", 12, {M_DORIAN, M_MINOR, M_MIXO}, 3, 78, 90, 4, 0.12f, 0.012f,
    { {0,3,-1}, {0,5,3,4,-1}, {0,6,5,-1} }, 2, 2, E_SEVENTH, 3, 3, 5, 9,
    { SD(X_DRONE,  .5f, .3f, 43,55, 40,58, 0,0, 0,0),
      SD(X_PAD,    .8f, 0,   52,72, 40,62, 0,0, 0,3),
      SD(X_MELODY, .4f, .4f, 62,81, 50,78, 2,6, 2,0),
      SD(X_SPARKLE,.3f, .5f, 76,91, 35,58, 4,8, 4,0),
      SD(X_BASS_PULSE,.8f,.15f,33,47,60,85, 2,4, 0,1),
      SD(X_RHYTHM, .8f, .25f,0,0,   55,95, 1,2, 0,1) } },

  { "Dub Haze", "dub", 13, {M_MINOR, M_DORIAN}, 2, 66, 76, 4, 0.08f, 0.01f,
    { {0,3,-1}, {0,6,-1}, {0,5,-1} }, 2, 4, E_SEVENTH, 3, 3, 5, 8,
    { SD(X_DRONE,  .3f, .7f, 36,48, 35,52, 0,0, 0,0),
      SD(X_STAB,   .8f, .1f, 55,70, 55,80, 1,2, 0,0),
      SD(X_MELODY, .25f,.55f,60,76, 50,75, 2,8, 2,0),
      SD(X_SPARKLE,.2f, .5f, 72,88, 35,58, 2,6, 2,0),
      SD(X_BASS_PULSE,.9f,0, 31,45, 65,90, 3,6, 0,0),
      SD(X_RHYTHM, .8f, .2f, 0,0,   55,90, 1,2, 0,2) } },

  { "Glass Pulse", "crystals", 14, {M_LYDIAN, M_MAJOR, M_MAJPENT}, 3, 84, 100, 4, 0, 0.004f,
    { {0,1,-1}, {0,4,5,3,-1}, {0,3,-1} }, 2, 4, E_NINTH, 3, 3, 5, 9,
    { SD(X_PAD,    .6f, .2f, 50,67, 38,56, 0,0, 0,3),
      SD(X_ARP,    .8f, .35f,60,79, 40,62, 2,2, 2,0),
      SD(X_MELODY, .2f, .6f, 67,84, 45,65, 12,24, 4,3),
      SD(X_ARP,    .9f, 0,   72,96, 40,70, 1,1, 1,2),
      SD(X_BASS_LONG,.5f,.5f,36,48, 45,65, 0,0, 0,0),
      SOFF } },

  { "Lo-fi", "rain", 15, {M_DORIAN, M_MINOR, M_MAJOR}, 3, 70, 82, 4, 0.3f, 0.02f,
    { {1,4,0,5,-1}, {0,3,-1}, {0,5,1,4,-1} }, 1, 2, E_NINTH, 3, 3, 5, 9,
    { SD(X_PAD,    .4f, .6f, 48,64, 35,52, 0,0, 0,3),
      SD(X_STAB,   .7f, .1f, 55,72, 45,70, 3,8, 0,1),
      SD(X_MELODY, .4f, .35f,62,81, 50,75, 2,6, 2,0),
      SD(X_SPARKLE,.2f, .4f, 76,91, 30,50, 2,4, 3,0),
      SD(X_BASS_PULSE,.8f,.1f,33,47, 60,85, 3,6, 0,3),
      SD(X_RHYTHM, .85f,.15f,0,0,   50,90, 1,2, 0,0) } },

  { "Late Night Jazz", "neon", 16, {M_MAJOR, M_DORIAN}, 2, 56, 68, 4, 0.3f, 0.02f,
    { {1,4,0,5,-1}, {0,5,1,4,-1}, {2,5,1,4,-1} }, 1, 2, E_SEVENTH, 3, 3, 5, 9,
    { SOFF,
      SD(X_PAD,    .7f, .1f, 52,70, 40,62, 0,0, 0,4),
      SD(X_MELODY, .45f,.3f, 62,82, 50,78, 2,8, 2,0),
      SD(X_SPARKLE,.15f,.7f, 76,91, 30,50, 4,8, 2,0),
      SD(X_BASS_WALK,.85f,.2f,31,48, 55,80, 3,4, 4,0),
      SD(X_RHYTHM, .6f, .3f, 0,0,   30,60, 1,2, 0,6) } },

  { "Cinematic", "beams", 17, {M_MINOR, M_DORIAN, M_HARMMIN}, 3, 60, 72, 4, 0, 0.015f,
    { {0,5,2,6,-1}, {5,3,0,4,-1}, {0,3,5,4,-1} }, 2, 4, E_SUS, 3, 3, 5, 9,
    { SD(X_DRONE,  .8f, 0,   36,55, 45,75, 0,0, 0,0),
      SD(X_PAD,    .9f, .15f,52,76, 40,80, 0,0, 0,4),
      SD(X_MELODY, .35f,.45f,64,84, 50,85, 8,16, 4,3),
      SD(X_ARP,    .7f, .55f,67,84, 40,70, 1,2, 2,1),
      SD(X_BASS_LONG,.8f,.3f,28,43, 50,80, 0,0, 0,0),
      SD(X_RHYTHM, .6f, .75f,0,0,   60,100, 8,16, 0,4) } },

  { "Requiem", "cathedral", 18, {M_MINOR, M_DORIAN, M_PHRYG}, 3, 40, 50, 0, 0, 0.07f,
    { {0,3,0,4,-1}, {0,5,3,4,-1}, {0,6,3,-1} }, 2, 4, E_TRIAD, 3, 3, 5, 8,
    { SD(X_DRONE,  .7f, .2f, 36,50, 40,60, 0,0, 0,0),
      SD(X_PAD,    .95f,0,   52,72, 40,68, 0,0, 0,4),
      SD(X_MELODY, .3f, .5f, 64,79, 45,70, 12,24, 4,3),
      SD(X_SPARKLE,.15f,.6f, 72,84, 30,50, 16,24, 1,0),
      SD(X_BASS_LONG,.6f,.35f,31,43,45,65, 0,0, 0,0),
      SD(X_RHYTHM, .3f, .8f, 0,0,   40,60, 24,32, 0,4) } },

  { "Music Box", "mobile", 19, {M_MAJOR, M_LYDIAN, M_MAJPENT}, 3, 72, 88, 3, 0, 0.01f,
    { {0,3,4,0,-1}, {0,5,3,4,-1}, {0,4,5,3,-1} }, 1, 2, E_TRIAD, 3, 3, 5, 8,
    { SD(X_PAD,    .4f, .5f, 55,67, 35,52, 0,0, 0,3),
      SOFF,
      SD(X_MELODY, .8f, 0,   72,91, 50,75, 2,6, 2,3),
      SD(X_ARP,    .6f, .2f, 64,84, 35,58, 2,2, 2,1),
      SD(X_BASS_PULSE,.7f,.3f,45,57,45,65, 4,8, 0,5),
      SOFF } },
};
#define NPROGS (int)(sizeof(PROGS) / sizeof(PROGS[0]))

/* rhythm patterns: kick (low), snare (mid), hat (high). x = always, o = sometimes */
typedef struct { const char *k, *s, *h; } Groove;
static const Groove GROOVES[] = {
    { "x......o..x.....", "....x.......x...", "x.x.x.x.x.x.x.x." },   /* 0 lo-fi */
    { "x.......o..o....", "....x.......x...", "..x...x...x...x." },   /* 1 downtempo */
    { "........x.......", "........x.......", "..o...o...o...o." },   /* 2 dub one-drop */
    { "x.......x.......", "................", "xoxoxoxoxoxoxoxo" },   /* 3 kosmische hats */
    { "x...............", "................", "................" },   /* 4 gong / timpani */
    { "x.x.............", "................", "................" },   /* 5 heartbeat */
    { "x...............", "....x.......x...", "x...x.x.x...x.x." },   /* 6 brushes */
    { "x.......x.......", "..x...x.....x...", "....o.......o..." },   /* 7 maqsum */
};

/* ------------------------------------------------------------------ */
/* state                                                                */
/* ------------------------------------------------------------------ */
#define NEV 512
typedef struct { double t; int on, sec, note, vel, id, used; } Ev;
static Ev ev[NEV];
int composer_dropped = 0;

#define NACT 48
typedef struct { int used, sec, note, id; double t; } Act;
static Act act[NACT];
static int next_id = 1;

static EmitFn emit_fn; static void *emit_ud;
static MarkFn mark_fn; static void *mark_ud;
static double fire_t;
void composer_set_marker(MarkFn fn, void *ud) { mark_fn = fn; mark_ud = ud; }
double composer_event_time(void) { return fire_t; }
static void mark(int kind, const char *text, double t) { if (mark_fn) mark_fn(mark_ud, kind, text, t); }
static const Programme *P;
static int prog_i;
static int state = ST_PLAYING; static double state_t;
static int change_to = -1, change_same = 0;   /* programme that follows a change */
static int concert = 1;
static double user_density = 0, cresc = 0, cresc_s = 0;
static int user_voices = 8;
static int hushed[NSECT];
static double cue_until[NSECT];
static int was_playing[NSECT];
static double activity[NSECT];
static int cue_section = -1; static double cue_t = -10;
static ScoreNote score[SCORE_N]; static int score_head;
static double last_update = -1, now_t;

/* musical position */
static int key, mode_i, prog_row;
static double tempo, step_dur, next_step_t;
static int steps_per_bar, meter_eff;
static long gstep; static int step_in_bar, bar;
static int chord_i = -1, chord_bars_left = 0;
static int chord_deg, next_chord_deg;
static double chord_end_t;
static int movement, movements;
static double mov_start, mov_len, peak;
static double intensity = 0.1;
static double resume_t = -100;   /* after a fermata the ensemble eases back in */

/* section memory */
static int pad_prev[NSECT][6], pad_prev_n[NSECT];
static int mel_deg[NSECT] = {0};
typedef struct { int n, i; int deg[12], dur[12], vel[12]; long next; long rest_until; } Phrase;
static Phrase phr[NSECT];
static int arp_seq[NSECT][8], arp_len[NSECT]; static long arp_pos[NSECT];
static int walk_prev = 0;

/* experimental mode */
static int xp = 0, weird = 5;
static unsigned piece_seed = 0;
static int ext_now = E_TRIAD;          /* chord colour of the chord now playing */
static int key_home = -1, away = 0;    /* a short side-trip to a related key */
static int xp_grid3[NSECT];            /* section plays on a 3-step grid against the beat */
typedef struct { int n; int deg[12], dur[12]; } Motif;
static Motif last_motif[NSECT];        /* last phrase, to answer it reversed or inverted */
static double XW(void) { return xp ? weird / 10.0 : 0; }
static const char *piece_title(void);

/* ------------------------------------------------------------------ */
/* helpers                                                              */
/* ------------------------------------------------------------------ */
static const Mode *M(void) { return &MODES[mode_i]; }
/* a perfect fifth above the root, or the octave in a scale without one (whole tone) */
static int fifth_or_octave(void)
{
    for (int i = 0; i < M()->n; i++) if (M()->iv[i] == 7) return 7;
    return 12;
}

/* absolute scale degree -> MIDI note. degree 0 = key root in octave -1 */
static int deg_note(int d)
{
    const Mode *m = M();
    int o = d >= 0 ? d / m->n : -((-d + m->n - 1) / m->n);
    int r = d - o * m->n;
    return key + 12 * o + m->iv[r];
}
/* lowest degree whose note >= midi */
static int note_deg(int midi)
{
    int d = (midi - key) / 12 * M()->n - M()->n;
    while (deg_note(d) < midi) d++;
    return d;
}

/* chord tones as scale-degree offsets from the chord root */
static int chord_offsets(int *out)
{
    switch (ext_now) {
    case E_TRIAD:   out[0] = 0; out[1] = 2; out[2] = 4; return 3;
    case E_SEVENTH: out[0] = 0; out[1] = 2; out[2] = 4; out[3] = 6; return 4;
    case E_NINTH:   out[0] = 0; out[1] = 2; out[2] = 4; out[3] = 6; out[4] = 8; return 5;
    case E_SUS:     out[0] = 0; out[1] = (chord_deg & 1) ? 3 : 1; out[2] = 4; out[3] = 7; return 4;
    case E_QUARTAL: out[0] = 0; out[1] = 3; out[2] = 6; return 3;
    default:        /* open fifths */
        if (M()->n == 5) { out[0] = 0; out[1] = 3; out[2] = 5; return 3; }
        out[0] = 0; out[1] = 4; out[2] = 7; return 3;
    }
}
static int is_chord_pc(int midi)
{
    int off[6], n = chord_offsets(off);
    for (int i = 0; i < n; i++) if (((deg_note(chord_deg + off[i]) - midi) % 12 + 12) % 12 == 0) return 1;
    return 0;
}
static int fit_register(int note, int lo, int hi)
{
    while (note < lo) note += 12;
    while (note > hi) note -= 12;
    if (note < lo) note += 12;   /* range narrower than an octave */
    return note;
}

static void chord_name(int deg, char *out, int n)
{
    int root = deg_note(deg) % 12;
    int third = (deg_note(deg + 2) - deg_note(deg) + 24) % 12;
    int fifth = (deg_note(deg + 4) - deg_note(deg) + 24) % 12;
    const char *q = third == 3 ? "m" : "";
    if (fifth == 6 && third == 3) q = "dim";
    const char *ext = "";
    switch (ext_now) {
    case E_SEVENTH: ext = (deg_note(deg + 6) - deg_note(deg) + 24) % 12 == 11 ? "maj7" : "7"; break;
    case E_NINTH:   ext = "add9"; break;
    case E_SUS:     ext = (deg & 1) ? "sus4" : "sus2"; q = ""; break;
    case E_QUARTAL: ext = " 4ths"; q = ""; break;
    case E_FIFTHS:  ext = "5"; q = ""; break;
    }
    if (M()->n == 5) { ext = ext_now == E_FIFTHS ? "5" : ""; }
    snprintf(out, n, "%s%s%s", NOTE_NAMES[root], q, ext);
}

/* ------------------------------------------------------------------ */
/* event queue + voice budget                                           */
/* ------------------------------------------------------------------ */
static void push(double t, int on, int sec, int note, int vel, int id)
{
    for (int i = 0; i < NEV; i++) if (!ev[i].used) {
        ev[i] = (Ev){ t, on, sec, note, vel, id, 1 };
        return;
    }
    composer_dropped++;   /* queue full: should never happen */
}

/* schedule a note: on at t, off after len seconds */
static void play(double t, int sec, int note, int vel, double len)
{
    if (note < 0 || note > 127) return;
    if (P->human > 0) t += frand() * P->human;
    vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
    int id = next_id++;
    push(t, 1, sec, note, vel, id);
    push(t + (len < 0.05 ? 0.05 : len), 0, sec, note, 0, id);
}

static const int PRIORITY[NSECT] = { 2, 1, 2, 0, 2, 1 };
static const int SECT_CAP[NSECT] = { 2, 4, 2, 3, 2, 3 };

static int budget(void)
{
    int b = P->voices < user_voices ? P->voices : user_voices;
    return b < 3 ? 3 : b;
}

static void emit_off(int a)
{
    if (fire_t < now_t - 1) fire_t = now_t;
    emit_fn(emit_ud, 0, act[a].sec, act[a].note, 0);
    act[a].used = 0;
}

static void fire(Ev *e)
{
    fire_t = e->t;
    if (!e->on) {
        for (int a = 0; a < NACT; a++)
            if (act[a].used && act[a].id == e->id) { emit_off(a); break; }
        return;
    }
    if (state != ST_PLAYING || hushed[e->sec]) return;
    int total = 0, mine = 0;
    for (int a = 0; a < NACT; a++) if (act[a].used) {
        total++;
        if (act[a].sec == e->sec) mine++;
        /* same note already sounding in this section: restart it */
        if (act[a].sec == e->sec && act[a].note == e->note) { emit_off(a); total--; mine--; }
    }
    int cap = SECT_CAP[e->sec];
    if (mine >= cap) {   /* drop this section's oldest note */
        int o = -1;
        for (int a = 0; a < NACT; a++) if (act[a].used && act[a].sec == e->sec && (o < 0 || act[a].t < act[o].t)) o = a;
        if (o >= 0) { emit_off(o); total--; }
    }
    if (total >= budget()) {
        /* steal the oldest note of a less important section, or give up */
        int o = -1;
        for (int a = 0; a < NACT; a++)
            if (act[a].used && PRIORITY[act[a].sec] < PRIORITY[e->sec] && (o < 0 || act[a].t < act[o].t)) o = a;
        if (o < 0) return;
        emit_off(o);
    }
    for (int a = 0; a < NACT; a++) if (!act[a].used) {
        act[a] = (Act){ 1, e->sec, e->note, e->id, e->t };
        emit_fn(emit_ud, 1, e->sec, e->note, e->vel);
        activity[e->sec] = clampd(activity[e->sec] + 0.35 + 0.6 * e->vel / 127.0, 0, 1);
        score[score_head] = (ScoreNote){ e->t, e->note, e->sec };
        score_head = (score_head + 1) % SCORE_N;
        return;
    }
}

static void silence_section(int s)
{
    for (int a = 0; a < NACT; a++) if (act[a].used && act[a].sec == s) emit_off(a);
    for (int i = 0; i < NEV; i++) if (ev[i].used && ev[i].on && ev[i].sec == s) ev[i].used = 0;
}

void composer_all_off(void)
{
    fire_t = now_t;
    for (int a = 0; a < NACT; a++) if (act[a].used) emit_off(a);
    for (int i = 0; i < NEV; i++) ev[i].used = 0;
}

/* ------------------------------------------------------------------ */
/* movements and harmony                                                */
/* ------------------------------------------------------------------ */
static int prog_len(void) { int n = 0; while (n < 8 && P->prog[prog_row][n] >= 0) n++; return n ? n : 1; }

static void make_arp(int s)
{
    const Sect *c = &P->s[s];
    if (c->pat == 4) {   /* tanpura: fifth, octave, octave, root */
        int t[4] = { 1, 2, 2, 0 }; memcpy(arp_seq[s], t, sizeof(t)); arp_len[s] = 4; return;
    }
    if (c->pat == 3) {   /* phasing ostinato: different lengths per section */
        arp_len[s] = s == S_BELLS ? 7 : 6;
        for (int i = 0; i < arp_len[s]; i++) arp_seq[s][i] = irand(0, 5);
        return;
    }
    if (xp && c->pat != 4 && chance(0.25 + 0.6 * XW())) {   /* experimental: 5 or 7 note cycles drift against the bar */
        arp_len[s] = chance(0.5) ? 5 : 7;
        for (int i = 0; i < arp_len[s]; i++) arp_seq[s][i] = irand(0, 6);
        return;
    }
    if (c->pat == 2) {   /* fixed random figure */
        arp_len[s] = 8;
        for (int i = 0; i < 8; i++) arp_seq[s][i] = irand(0, 6);
        return;
    }
    arp_len[s] = 0;      /* 0 = up, 1 = up-down: computed live */
}

static void start_movement(double t, int first)
{
    double w = XW();
    if (key_home >= 0) { key = key_home; key_home = -1; away = 0; }
    if (first) {
        key = irand(0, 11);
        mode_i = P->modes[irand(0, P->nmodes - 1)];
        if (xp && chance(0.4 + 0.6 * w)) mode_i = XP_MODES[irand(0, N_XP_MODES - 1)];
    } else {
        int r = irand(0, 5);
        if (r == 0) key = (key + 7) % 12;
        else if (r == 1) key = (key + 5) % 12;
        else if (r == 2 && P->nmodes > 1) mode_i = P->modes[irand(0, P->nmodes - 1)];
        if (xp && chance(0.3 + 0.6 * w)) mode_i = XP_MODES[irand(0, N_XP_MODES - 1)];
    }
    ext_now = P->ext;
    for (int s = 0; s < NSECT; s++) {
        xp_grid3[s] = xp && weird >= 5 && chance(0.6 * w);
        last_motif[s].n = 0;
    }
    prog_row = irand(0, 2);
    if (P->prog[prog_row][0] < 0) prog_row = 0;
    tempo = P->bpm_lo + frand() * (P->bpm_hi - P->bpm_lo);
    meter_eff = P->meter ? P->meter : 4;
    steps_per_bar = meter_eff * 4;
    step_dur = 60.0 / tempo / 4.0;
    next_step_t = t;
    step_in_bar = 0;
    chord_i = -1; chord_bars_left = 0;
    mov_start = t;
    mov_len = 60.0 * (P->min_lo + frand() * (P->min_hi - P->min_lo));
    peak = 0.72 + frand() * 0.28;
    {
        char m[64];
        snprintf(m, sizeof(m), "%s %s|%d|%d|%d|%.2f", NOTE_NAMES[key], M()->name, movement + 1, movements, P->meter, tempo);
        mark(MK_MOVEMENT, m, t);
    }
    for (int s = 0; s < NSECT; s++) {
        make_arp(s); arp_pos[s] = 0;
        phr[s].n = 0; phr[s].rest_until = gstep + irand(steps_per_bar, steps_per_bar * 3);
        pad_prev_n[s] = 0;
    }
}

static const char *piece_title(void)
{
    static char title[32];
    if (!xp || !piece_seed) return P->name;
    snprintf(title, sizeof(title), "%s exp%d seed%u", P->name, weird, piece_seed);
    return title;
}

void composer_select(int p, double t)
{
    composer_all_off();
    prog_i = ((p % NPROGS) + NPROGS) % NPROGS;
    P = &PROGS[prog_i];
    movements = P->movements;
    movement = 0;
    state = ST_PLAYING; state_t = t;
    for (int s = 0; s < NSECT; s++) { was_playing[s] = 0; cue_until[s] = 0; }
    intensity = 0.08;
    key_home = -1; away = 0;
    if (xp) {
        /* a fresh seed per piece: it names the take in recordings and kept pieces */
        piece_seed = 1000 + rnd() % 9000;
        rs = piece_seed * 2654435761u ^ (unsigned)(prog_i * 40503 + weird * 977);
        if (!rs) rs = 1;
        for (int i = 0; i < 8; i++) rnd();
        mark(MK_PIECE, piece_title(), t + 0.3);
    } else {
        piece_seed = 0;
        mark(MK_PIECE, P->name, t + 0.3);
    }
    start_movement(t + 0.3, 1);
}

void composer_init(unsigned seed, EmitFn emit, void *ud)
{
    rs = seed ? seed : 1u;
    for (int i = 0; i < 8; i++) rnd();
    emit_fn = emit; emit_ud = ud;
    memset(ev, 0, sizeof(ev)); memset(act, 0, sizeof(act));
    P = &PROGS[0];
}

int composer_count(void) { return NPROGS; }
int composer_find(const char *name)
{
    for (int i = 0; i < NPROGS; i++) if (!strcmp(PROGS[i].name, name)) return i;
    /* experimental pieces are titled "Night exp6 seed4817" */
    for (int i = 0; i < NPROGS; i++) {
        size_t l = strlen(PROGS[i].name);
        if (!strncmp(PROGS[i].name, name, l) && name[l] == ' ') return i;
    }
    return -1;
}
void composer_look(int i, int *palette, const char **backdrop)
{
    if (i < 0 || i >= NPROGS) i = 0;
    *palette = PROGS[i].palette; *backdrop = PROGS[i].backdrop;
}
const char *composer_name(int i) { return PROGS[((i % NPROGS) + NPROGS) % NPROGS].name; }

void composer_next(double t)
{
    if (state != ST_PLAYING) { composer_select(prog_i + 1, t); return; }
    state = ST_CHANGING; state_t = t;
    change_to = prog_i + 1; change_same = 0;
    for (int i = 0; i < NEV; i++) if (ev[i].used && ev[i].on) ev[i].used = 0;
    /* let held notes ring briefly, then the next programme starts */
    for (int a = 0; a < NACT; a++) if (act[a].used) push(t + 1.5 + frand(), 0, act[a].sec, act[a].note, 0, act[a].id);
}

/* begin this programme again: held notes ring out, then a fresh piece starts */
void composer_restart(double t)
{
    if (state != ST_PLAYING) return;   /* a new piece is on its way anyway */
    composer_next(t);
    change_to = prog_i; change_same = 1;
}

void composer_new_key(double t)
{
    composer_all_off();
    key_home = -1; away = 0;
    key = (key + irand(1, 11)) % 12;
    if (P->nmodes > 1 && chance(0.5)) mode_i = P->modes[irand(0, P->nmodes - 1)];
    chord_i = -1; chord_bars_left = 0;
    next_step_t = t + 0.2; step_in_bar = 0;
    {
        char m[64];
        snprintf(m, sizeof(m), "%s %s|%d|%d|%d|%.2f", NOTE_NAMES[key], M()->name, movement + 1, movements, P->meter, tempo);
        mark(MK_MOVEMENT, m, t + 0.2);
    }
    for (int s = 0; s < NSECT; s++) pad_prev_n[s] = 0;
}

/* ------------------------------------------------------------------ */
/* section writers                                                      */
/* ------------------------------------------------------------------ */
static double dens_eff(int s)
{
    double d = P->s[s].dens * (0.35 + 0.85 * intensity);
    return clampd(d, 0, 1);
}
static int vel_for(int s, double extra)
{
    const Sect *c = &P->s[s];
    double spread = 0.15 + 0.45 * XW();   /* experimental: wider soft-to-loud contrast */
    double v = c->vlo + (c->vhi - c->vlo) * clampd(0.25 + 0.75 * intensity + extra + spread * (frand() - 0.5), 0, 1);
    return (int)v;
}
static double hold_len(double t) { double l = chord_end_t - t - 0.03; return l < 0.2 ? 0.2 : l; }

static int voicing(int s, int k, int skip_root, int *out)
{
    const Sect *c = &P->s[s];
    int off[6], n = chord_offsets(off), m = 0;
    double center = (c->lo + c->hi) / 2.0;
    if (pad_prev_n[s]) { center = 0; for (int i = 0; i < pad_prev_n[s]; i++) center += pad_prev[s][i]; center /= pad_prev_n[s]; }
    for (int i = skip_root ? 1 : 0; i < n && m < k; i++) {
        int note = deg_note(chord_deg + off[i]);
        /* octave closest to the previous voicing */
        while (note < center - 6) note += 12;
        while (note > center + 6) note -= 12;
        note = fit_register(note, c->lo, c->hi);
        int dup = 0;
        for (int j = 0; j < m; j++) if (out[j] == note) dup = 1;
        if (!dup) out[m++] = note;
    }
    /* keep low notes apart: anything below F3 needs a 5th of room */
    for (int i = 0; i < m; i++) for (int j = 0; j < m; j++)
        if (i != j && out[i] < 53 && out[j] < 53 && out[i] > out[j] && out[i] - out[j] < 7 && out[i] + 12 <= c->hi) out[i] += 12;
    memcpy(pad_prev[s], out, sizeof(int) * m); pad_prev_n[s] = m;
    return m;
}

static void write_held(int s, double t)
{
    const Sect *c = &P->s[s];
    switch (c->style) {
    case X_DRONE: {
        int root = fit_register(deg_note(chord_deg), c->lo, c->lo + 11);
        play(t, s, root, vel_for(s, 0), hold_len(t));
        if (ext_now == E_FIFTHS || (intensity > 0.4 && dens_eff(s) > 0.5))
            play(t + 0.15, s, fit_register(deg_note(chord_deg + (M()->n == 5 ? 3 : 4)), root + 1, c->hi), vel_for(s, -0.1), hold_len(t) - 0.15);
        break; }
    case X_PEDAL: {
        int root = fit_register(key, c->lo, c->lo + 11);
        play(t, s, root, vel_for(s, 0), hold_len(t));
        play(t + 0.25, s, root + fifth_or_octave(), vel_for(s, -0.1), hold_len(t) - 0.25);
        break; }
    case X_BASS_LONG:
        play(t, s, fit_register(deg_note(chord_deg), c->lo, c->lo + 11), vel_for(s, 0), hold_len(t));
        break;
    case X_PAD: {
        if (!chance(0.35 + 0.65 * dens_eff(s)) && s != cue_section) break;
        int k = c->pat < 2 ? 2 : c->pat;
        k = 2 + (int)((k - 2) * clampd(intensity * 1.3, 0, 1) + 0.5);
        int v[6], n = voicing(s, k, c->pat == 4 && P->s[S_BASS].style != X_OFF && P->ext >= E_SEVENTH, v);
        double strum = 0.04 + frand() * 0.1;
        double len = c->rate ? c->rate * steps_per_bar * step_dur * 0.95 : hold_len(t);
        if (len > hold_len(t)) len = hold_len(t);
        for (int i = 0; i < n; i++) play(t + i * strum, s, v[i], vel_for(s, -0.05 * i), len - i * strum);
        break; }
    }
}

static void new_phrase(int s)
{
    const Sect *c = &P->s[s];
    Phrase *p = &phr[s];
    int lo = note_deg(c->lo), hi = note_deg(c->hi) - 1;
    int d = mel_deg[s];
    if (d < lo || d > hi) d = note_deg(fit_register(deg_note(chord_deg + 2 * irand(0, 2)), c->lo + 4, c->hi - 4));
    p->n = 3 + irand(0, 2 + (int)(intensity * 4));
    if (p->n > 12) p->n = 12;
    int grid = c->rate > 0 ? c->rate : 1;
    int dir = chance(0.5) ? 1 : -1;
    for (int i = 0; i < p->n; i++) {
        int step;
        switch (c->pat) {
        case 2: step = chance(0.7) ? -irand(1, 2) : irand(0, 2); break;         /* falling */
        case 3: step = (i < p->n / 2 ? 1 : -1) * irand(0, 2); break;           /* arch */
        default: step = chance(0.15) ? dir * irand(2, 4) : dir * irand(0, 1); if (chance(0.35)) dir = -dir;
        }
        d += step;
        if (d < lo) d = lo + irand(0, 2);
        if (d > hi) d = hi - irand(0, 2);
        p->deg[i] = d;
        int dur = c->llo + irand(0, c->lhi - c->llo);
        dur = (dur + grid - 1) / grid * grid;
        if (i == p->n - 1) dur = dur * 3 / 2;
        p->dur[i] = dur < 1 ? 1 : dur;
        double arch = sin(3.14159 * (i + 0.5) / p->n);
        p->vel[i] = vel_for(s, 0.15 * arch - 0.08);
    }
    if (xp) {
        double w = XW();
        Motif *m = &last_motif[s];
        int span = M()->n;
        if (m->n >= 3 && chance(0.3 + 0.35 * w)) {
            /* answer the last phrase: backwards, upside down, or both */
            int kind = irand(0, 2), pivot = m->deg[0];
            p->n = m->n;
            for (int i = 0; i < p->n; i++) {
                int src = kind == 1 ? i : p->n - 1 - i;
                int dg = m->deg[src];
                if (kind >= 1) dg = 2 * pivot - dg;
                p->deg[i] = dg;
                p->dur[i] = m->dur[src];
                p->vel[i] = vel_for(s, 0.15 * sin(3.14159 * (i + 0.5) / p->n) - 0.08);
            }
            int shift = d - p->deg[0];
            for (int i = 0; i < p->n; i++) {
                p->deg[i] += shift;
                while (p->deg[i] < lo) p->deg[i] += span;
                while (p->deg[i] > hi) p->deg[i] -= span;
            }
        } else {
            /* wide leaps that land on a chord tone */
            for (int i = 1; i < p->n - 1; i++) if (chance(0.2 * w)) {
                int dg = p->deg[i] + (chance(0.5) ? 1 : -1) * irand(3, 5);
                for (int k = 0; k < 4 && !is_chord_pc(deg_note(dg)); k++) dg += (k & 1) ? -k - 1 : k + 1;
                if (dg >= lo && dg <= hi) p->deg[i] = dg;
            }
        }
    }
    /* settle on a chord tone */
    int last = p->deg[p->n - 1];
    for (int k = 0; k < 4 && !is_chord_pc(deg_note(last)); k++) last += (k & 1) ? -k - 1 : k + 1;
    if (last >= lo && last <= hi) p->deg[p->n - 1] = last;
    if (xp) {
        Motif *m = &last_motif[s];
        m->n = p->n;
        memcpy(m->deg, p->deg, sizeof(int) * p->n);
        memcpy(m->dur, p->dur, sizeof(int) * p->n);
    }
    p->i = 0;
    p->next = gstep;
}

static void write_melody(int s, double t, int cue)
{
    const Sect *c = &P->s[s];
    Phrase *p = &phr[s];
    if (cue) { p->rest_until = gstep; p->n = 0; }
    if (p->n == 0 || p->i >= p->n) {
        if (p->n && p->i >= p->n) {   /* phrase done: rest */
            double bars = (1 + frand() * 3) / (dens_eff(s) + 0.25) * (1 + 1.5 * XW());   /* longer silences */
            p->rest_until = gstep + (long)(bars * steps_per_bar * 0.5);
            p->n = 0;
        }
        if (gstep < p->rest_until) return;
        new_phrase(s);
    }
    if (gstep < p->next) return;
    int note = deg_note(p->deg[p->i]);
    double len = p->dur[p->i] * step_dur * 0.95;
    if (c->pat == 1 && chance(0.3)) {   /* ornament: quick grace note from above */
        play(t, s, deg_note(p->deg[p->i] + 1), p->vel[p->i] - 10, 0.09);
        t += 0.1; len -= 0.1;
    }
    play(t, s, note, p->vel[p->i], len);
    mel_deg[s] = p->deg[p->i];
    p->next = gstep + p->dur[p->i];
    p->i++;
}

static void chime(int s, double t)
{
    const Sect *c = &P->s[s];
    int n = chance(0.25) ? irand(2, 3) : 1;
    int d = note_deg(fit_register(deg_note(chord_deg + 2 * irand(0, 3)), c->lo, c->hi));
    if (!chance(0.7)) d += irand(-2, 2);
    int dir = chance(0.5) ? 1 : -1;
    for (int i = 0; i < n; i++) {
        int note = fit_register(deg_note(d + i * dir * irand(1, 2)), c->lo, c->hi);
        double len = (c->llo + irand(0, c->lhi - c->llo)) * step_dur;
        play(t + i * (0.09 + frand() * 0.13), s, note, vel_for(s, -0.1 * i), len);
    }
}

static int arp_tones(int s, int *out)
{
    const Sect *c = &P->s[s];
    int off[6], n = chord_offsets(off), m = 0;
    for (int o = 0; o <= 10 && m < 12; o++)
        for (int i = 0; i < n && m < 12; i++) {
            int note = deg_note(chord_deg + off[i] + o * M()->n);
            if (note >= c->lo && note <= c->hi) {
                int dup = 0; for (int j = 0; j < m; j++) if (out[j] == note) dup = 1;
                if (!dup) out[m++] = note;
            }
        }
    /* sort */
    for (int i = 1; i < m; i++) for (int j = i; j > 0 && out[j] < out[j - 1]; j--) { int x = out[j]; out[j] = out[j - 1]; out[j - 1] = x; }
    return m;
}

static void write_arp(int s, double t, int force)
{
    const Sect *c = &P->s[s];
    int rate = c->rate > 0 ? c->rate : 2;
    if (xp_grid3[s] && c->pat != 4 && rate <= 2) rate = 3;   /* experimental: a 3-step grid against the beat */
    if (gstep % rate) return;
    if (!force && !chance(0.5 + 0.5 * dens_eff(s))) { arp_pos[s]++; return; }
    int tones[12], m = arp_tones(s, tones);
    if (m == 0) return;
    int idx;
    if (c->pat == 4) {   /* tanpura cycle uses the key, not the chord: fifth, high root x2, low root */
        int base = fit_register(key, c->lo, c->lo + 11);
        int k = arp_seq[s][arp_pos[s] % 4];
        int note = k == 0 ? base : k == 1 ? base + fifth_or_octave() : base + 12;
        arp_pos[s]++;
        play(t, s, note, vel_for(s, k == 0 ? 0.05 : -0.05), (c->llo + irand(0, c->lhi - c->llo)) * step_dur);
        return;
    }
    if (arp_len[s] > 0) idx = arp_seq[s][arp_pos[s] % arp_len[s]] % m;
    else if (c->pat == 1) { int per = m > 1 ? 2 * (m - 1) : 1; int k = (int)(arp_pos[s] % per); idx = k < m ? k : per - k; }
    else idx = (int)(arp_pos[s] % m);
    arp_pos[s]++;
    double accent = (gstep % steps_per_bar == 0) ? 0.1 : 0;
    play(t, s, tones[idx], vel_for(s, accent), (c->llo + irand(0, c->lhi - c->llo)) * step_dur * 0.9);
}

static void write_stab(int s, double t)
{
    static const char *pats[3] = { "....x.......x...", "x.....o...o.....", "x......o........" };
    const Sect *c = &P->s[s];
    const char *p = pats[c->pat % 3];
    char ch = p[step_in_bar % 16];
    if (ch == '.' || (ch == 'o' && !chance(0.5)) || !chance(0.4 + 0.6 * dens_eff(s))) return;
    int v[6], n = voicing(s, 3, P->s[S_BASS].style != X_OFF, v);
    double len = (c->llo + irand(0, c->lhi - c->llo)) * step_dur;
    for (int i = 0; i < n; i++) play(t + i * 0.012, s, v[i], vel_for(s, 0), len);
}

static void write_bass(int s, double t)
{
    const Sect *c = &P->s[s];
    int root = fit_register(deg_note(chord_deg), c->lo, c->lo + 11);
    int fifth = fit_register(deg_note(chord_deg + (M()->n == 5 ? 3 : 4)), root + 1, root + 12);
    int sib = step_in_bar;
    double len = (c->llo + irand(0, c->lhi - c->llo)) * step_dur;
    int note = -1;
    switch (c->pat) {
    case 0: if (sib == 0) note = root; else if (sib == 6 && chance(0.5)) note = root; else if (sib == 10 && chance(0.6)) note = chance(0.5) ? fifth : root + 12; break;
    case 1: if (sib == 0) note = root; else if (sib == 6 && chance(0.6)) note = root; else if (sib == 8 && chance(0.4)) note = root + 12; else if (sib == 11 && chance(0.3)) note = fifth; break;
    case 2: if (sib % 2 == 0) { static const int seq[8] = { 0, 0, 12, 0, 7, 0, 12, 0 }; int k = seq[(sib / 2) % 8]; note = k == 7 ? fifth : root + k; } break;
    case 3: if (sib == 0) note = root; else if (sib == 7 && chance(0.5)) note = fifth; else if (sib == 10 && chance(0.7)) note = root; break;
    case 4: if (sib % 4 == 0) note = root; break;
    case 5: if (sib == 0) note = root; break;
    case 6: if (sib == 0) note = root; else if (sib == 8 && chance(0.4)) note = fifth; break;
    }
    if (note >= 0 && (sib == 0 || chance(0.45 + 0.55 * dens_eff(s)))) play(t, s, note, vel_for(s, sib == 0 ? 0.1 : -0.05), len);
}

static void write_walk(int s, double t)
{
    const Sect *c = &P->s[s];
    if (step_in_bar % 4) return;
    int beat = step_in_bar / 4;
    int root = fit_register(deg_note(chord_deg), c->lo, c->lo + 11);
    int note;
    if (beat == 0) note = root;
    else if (beat == meter_eff - 1 && chord_bars_left <= 1) {
        int target = fit_register(deg_note(next_chord_deg), c->lo, c->lo + 11);
        note = target + (chance(0.5) ? 1 : -1);
    } else {
        int d = note_deg(walk_prev ? walk_prev : root) + (chance(0.5) ? 1 : -1) * (chance(0.7) ? 1 : 2);
        note = deg_note(d);
        if (chance(0.4)) note = fit_register(deg_note(chord_deg + 2 * irand(1, 2)), c->lo, c->hi);
    }
    note = fit_register(note, c->lo, c->hi);
    walk_prev = note;
    play(t, s, note, vel_for(s, beat == 0 ? 0.1 : 0), step_dur * 4 * 0.9);
}

static void write_rhythm(int s, double t)
{
    const Sect *c = &P->s[s];
    const Groove *g = &GROOVES[c->pat % 8];
    int i = step_in_bar % 16;
    if (c->pat == 4 && (bar % 2)) return;   /* gong every other bar */
    int kick = fit_register(key + 36, 36, 47), snare = kick + 19, hat = fit_register(key + 84, 84, 95);
    double d = dens_eff(s);
    struct { char ch; int note; double gain; } hits[3] = { { g->k[i], kick, 0.1 }, { g->s[i], snare, 0 }, { g->h[i], hat, -0.2 } };
    for (int h = 0; h < 3; h++) {
        char ch = hits[h].ch;
        if (ch == '.') continue;
        if (ch == 'o' && !chance(0.3 + 0.5 * d)) continue;
        if (h == 2 && !chance(0.5 + 0.5 * d)) continue;          /* hats thin out when quiet */
        if (c->pat == 3 && h == 0 && intensity < 0.8) continue;  /* kosmische: kick only at the peak */
        double len = (h == 0 ? c->lhi : c->llo) * step_dur;
        play(t, s, hits[h].note, vel_for(s, hits[h].gain + (i % 4 == 0 ? 0.05 : -0.05)), len);
    }
}

/* ------------------------------------------------------------------ */
/* the clock                                                            */
/* ------------------------------------------------------------------ */
static double target_intensity(double t)
{
    double a = clampd((t - mov_start) / mov_len, 0, 1);
    double s = pow(sin(3.14159265 * a), 0.7);
    double x = 0.1 + (peak - 0.1) * s;
    double ramp = clampd((t - resume_t) / 8.0, 0.12, 1);
    return clampd((x + user_density + 0.35 * cresc_s) * ramp, 0.04, 1);
}

static int section_on(int s, double t)
{
    const Sect *c = &P->s[s];
    if (c->style == X_OFF || hushed[s]) return 0;
    double hyst = was_playing[s] ? -0.05 : 0.05;
    return intensity >= c->enter + hyst || t < cue_until[s];
}

static void advance_chord(double t)
{
    int n = prog_len();
    chord_i = (chord_i + 1) % n;
    chord_deg = P->prog[prog_row][chord_i];
    /* now and then a borrowed chord for colour */
    double w = XW();
    if (n > 1 && chance(0.12 + 0.25 * w)) chord_deg = P->prog[prog_row][irand(0, n - 1)];
    next_chord_deg = P->prog[prog_row][(chord_i + 1) % n];
    ext_now = P->ext;
    if (!xp) {   /* after experimental mode: back to the programme's own scales */
        int own = 0;
        for (int i = 0; i < P->nmodes; i++) if (P->modes[i] == mode_i) own = 1;
        if (!own) mode_i = P->modes[irand(0, P->nmodes - 1)];
    }
    if (xp) {
        /* an unexpected chord now and then, always from inside the scale */
        if (chance(0.2 * w)) chord_deg = irand(1, M()->n - 1);
        /* open, unresolved colours: stacked fourths or suspensions */
        if (chance(0.15 + 0.45 * w)) ext_now = chance(0.5) ? E_QUARTAL : E_SUS;
        /* a short trip to a neighbouring key, which always comes home */
        if (key_home >= 0) {
            if (--away <= 0) { key = key_home; key_home = -1; chord_deg = 0; }
        } else if (chance(0.1 * w)) {
            key_home = key; key = (key + (chance(0.5) ? 7 : 5)) % 12; away = irand(2, 4);
        }
        /* drift one note brighter or darker through the modes */
        if (chance(0.12 * w)) {
            for (int i = 0; i < N_LADDER; i++) if (LADDER[i] == mode_i) {
                int j = i + (chance(0.5) ? 1 : -1);
                if (j >= 0 && j < N_LADDER) mode_i = LADDER[j];
                break;
            }
        }
    }
    chord_bars_left = irand(P->bars_lo, P->bars_hi);
    chord_end_t = t + chord_bars_left * steps_per_bar * step_dur;
    { char nm[16]; chord_name(chord_deg, nm, sizeof(nm)); mark(MK_CHORD, nm, t); }
    for (int s = 0; s < NSECT; s++) {
        if (!section_on(s, t)) continue;
        int st = P->s[s].style;
        if (st == X_DRONE || st == X_PEDAL || st == X_BASS_LONG || st == X_PAD) write_held(s, t);
        if (!was_playing[s]) { was_playing[s] = 1; cue_section = s; cue_t = t; }
    }
}

static void end_of_movement(double t)
{
    movement++;
    if (movement < movements) { start_movement(t, 0); return; }
    if (concert) {
        state = ST_BOW; state_t = t;
        for (int i = 0; i < NEV; i++) if (ev[i].used && ev[i].on) ev[i].used = 0;
        return;
    }
    movement = 0;
    mark(MK_PIECE, piece_title(), t);
    start_movement(t, 0);
}

static void do_step(double t)
{
    double swing_delay = 0;
    if (P->swing > 0 && step_in_bar % 4 == 2) swing_delay = P->swing * 2 * step_dur;
    double ts = t + swing_delay;

    if (step_in_bar == 0) {
        if (t >= mov_start + mov_len && chord_i >= 0) { end_of_movement(t); if (state != ST_PLAYING) return; }
        if (chord_bars_left <= 0) advance_chord(t);
        else {
            /* pads that re-swell every few bars (Tidal) */
            const Sect *w = &P->s[S_WINDS];
            if (w->style == X_PAD && w->rate && bar % w->rate == 0 && section_on(S_WINDS, t)) write_held(S_WINDS, t);
        }
    }

    for (int s = 0; s < NSECT; s++) {
        int on = section_on(s, t);
        if (on && !was_playing[s]) {
            cue_section = s; cue_t = t;
            int st = P->s[s].style;
            if (st == X_DRONE || st == X_PEDAL || st == X_BASS_LONG || st == X_PAD) write_held(s, ts);
        }
        if (!on && was_playing[s]) {
            /* section leaves: let its notes end within a couple of seconds */
            for (int a = 0; a < NACT; a++) if (act[a].used && act[a].sec == s) push(t + 1 + frand() * 2, 0, s, act[a].note, 0, act[a].id);
        }
        was_playing[s] = on;
        if (!on) continue;
        switch (P->s[s].style) {
        case X_MELODY: write_melody(s, ts, 0); break;
        case X_SPARKLE: {
            double p = P->s[s].rate / 10.0 * dens_eff(s) / steps_per_bar;
            if (chance(p)) chime(s, ts);
            break; }
        case X_ARP: write_arp(s, ts, 0); break;
        case X_STAB: write_stab(s, ts); break;
        case X_BASS_PULSE: write_bass(s, ts); break;
        case X_BASS_WALK: write_walk(s, ts); break;
        case X_RHYTHM: write_rhythm(s, ts); break;
        }
    }

    gstep++;
    if (++step_in_bar >= steps_per_bar) { step_in_bar = 0; bar++; chord_bars_left--; }
}

void composer_update(double t)
{
    double dt = last_update < 0 ? 0 : t - last_update;
    if (dt < 0) dt = 0;
    if (dt > 0.5) dt = 0.5;
    last_update = t;
    now_t = t;

    cresc_s += (cresc - cresc_s) * clampd(dt * 0.8, 0, 1);
    if (state == ST_PLAYING) {
        double ti = target_intensity(t);
        intensity += (ti - intensity) * clampd(dt * 0.35, 0, 1);
        int guard = 0;
        while (next_step_t <= t && guard++ < 64 && state == ST_PLAYING) {
            do_step(next_step_t);
            next_step_t += step_dur;
        }
    } else if (state == ST_CHANGING && t - state_t > 3.0) {
        composer_select(change_to >= 0 ? change_to : prog_i + 1, t);
        change_to = -1; change_same = 0;
    } else if (state == ST_BOW && t - state_t > 10.0) {
        int n = irand(1, NPROGS - 1);
        composer_select(prog_i + n, t);
    }

    /* due events, oldest first */
    for (;;) {
        int best = -1;
        for (int i = 0; i < NEV; i++)
            if (ev[i].used && ev[i].t <= t && (best < 0 || ev[i].t < ev[best].t || (ev[i].t == ev[best].t && !ev[i].on))) best = i;
        if (best < 0) break;
        Ev e = ev[best]; ev[best].used = 0;
        fire(&e);
    }
    for (int s = 0; s < NSECT; s++) activity[s] *= exp(-dt * 1.2);
}

/* ------------------------------------------------------------------ */
/* performer controls                                                   */
/* ------------------------------------------------------------------ */
void composer_cue(int s, double t)
{
    if (s < 0 || s >= NSECT || P->s[s].style == X_OFF) return;
    hushed[s] = 0;
    cue_until[s] = t + 4 * steps_per_bar * step_dur;
    cue_section = s; cue_t = t;
    if (state != ST_PLAYING || chord_i < 0) return;
    switch (P->s[s].style) {
    case X_MELODY: write_melody(s, t + 0.05, 1); break;
    case X_SPARKLE: chime(s, t + 0.05); break;
    case X_DRONE: case X_PEDAL: case X_BASS_LONG: case X_PAD:
        was_playing[s] = 1; write_held(s, t + 0.05); break;
    default: was_playing[s] = 1; break;
    }
}

void composer_toggle_hush(int s)
{
    if (s < 0 || s >= NSECT) return;
    hushed[s] = !hushed[s];
    if (hushed[s]) silence_section(s);
}

void composer_pause(int on, double t)
{
    if (on && state != ST_PAUSED) {
        composer_all_off();
        state = ST_PAUSED; state_t = t;
        for (int s = 0; s < NSECT; s++) was_playing[s] = 0;
        return;
    }
    if (!on && state == ST_PAUSED) {
        /* pick up where the movement left off, with a fresh chord */
        mov_start += t - state_t;
        state = ST_PLAYING; state_t = t;
        resume_t = t;
        intensity = 0.06;
        next_step_t = t + 0.1;
        step_in_bar = 0;
        chord_bars_left = 0;
        mark(MK_PIECE, piece_title(), t);   /* recordings start a new piece here */
        char m[64];
        snprintf(m, sizeof(m), "%s %s|%d|%d|%d|%.2f", NOTE_NAMES[key], M()->name, movement + 1, movements, P->meter, tempo);
        mark(MK_MOVEMENT, m, t);
    }
}
int composer_paused(void) { return state == ST_PAUSED; }

void composer_set_experimental(int on)
{
    xp = on ? 1 : 0;
    if (xp && !piece_seed) piece_seed = 1000 + rnd() % 9000;   /* label the take even if it began normally */
    if (!xp) {
        if (key_home >= 0) key = key_home;
        key_home = -1; away = 0;
        for (int s = 0; s < NSECT; s++) { xp_grid3[s] = 0; last_motif[s].n = 0; make_arp(s); }
    }
}
int  composer_experimental(void) { return xp; }
void composer_set_weird(int level) { weird = level < 0 ? 0 : level > 10 ? 10 : level; }
unsigned composer_seed(void) { return xp ? piece_seed : 0; }

void composer_crescendo(int on) { cresc = on ? 1 : 0; }
void composer_density(double d) { user_density = clampd(user_density + d, -0.5, 0.5); }
void composer_set_density(double d) { user_density = clampd(d, -0.5, 0.5); }
void composer_set_concert(int on) { concert = on; }
void composer_set_voices(int v) { user_voices = v < 3 ? 3 : v > 12 ? 12 : v; }
void composer_force_arc(double a)
{
    mov_start = now_t - a * mov_len;
    intensity = target_intensity(now_t);
}

void composer_view(ComposerView *v)
{
    memset(v, 0, sizeof(*v));
    v->programme = P->name; v->backdrop = P->backdrop; v->palette = P->palette;
    v->programme_index = prog_i; v->nprogrammes = NPROGS;
    v->mode = M()->name;
    snprintf(v->key, sizeof(v->key), "%s", NOTE_NAMES[key]);
    if (chord_i >= 0) {
        chord_name(chord_deg, v->chord, sizeof(v->chord));
        int e = ext_now; ext_now = P->ext;   /* the next chord's colour isn't chosen yet */
        chord_name(next_chord_deg, v->next_chord, sizeof(v->next_chord));
        ext_now = e;
    }
    v->beats_per_bar = P->meter;
    double beat_len = step_dur * 4;
    double since = now_t - (next_step_t - step_dur);
    v->beat_phase = clampd(((step_in_bar + steps_per_bar - 1) % 4 + since / step_dur) / 4.0, 0, 0.999);
    v->beat_in_bar = ((step_in_bar + steps_per_bar - 1) % steps_per_bar) / 4;
    (void)beat_len;
    v->bar = bar; v->tempo = tempo;
    v->movement = movement + 1; v->movements = movements;
    v->arc = clampd((now_t - mov_start) / mov_len, 0, 1);
    v->intensity = intensity;
    for (int s = 0; s < NSECT; s++) {
        v->activity[s] = activity[s];
        v->used[s] = P->s[s].style != X_OFF;
        v->hushed[s] = hushed[s];
    }
    int total = 0;
    for (int a = 0; a < NACT; a++) if (act[a].used) { v->sounding[act[a].sec]++; total++; }
    v->voices = total; v->voice_budget = budget();
    v->cue_section = cue_section; v->cue_t = cue_t;
    v->state = state; v->state_t = state_t;
    v->concert = concert;
    v->density = user_density;
    v->experimental = xp; v->weird = weird; v->seed = xp ? piece_seed : 0;
    v->change_same = state == ST_CHANGING && change_same;
    v->now = now_t;
    memcpy(v->score, score, sizeof(score)); v->score_head = score_head;
}
