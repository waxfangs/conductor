/* Conductor - generative composing engine.
 * Writes music for six ensemble sections (Tonitor tracks 1-6) and emits MIDI
 * note events through a callback. No SDL or MIDI code in here, so it can be
 * rendered offline for previews. */
#ifndef CONDUCTOR_COMPOSER_H
#define CONDUCTOR_COMPOSER_H

#define NSECT 6
enum { S_STRINGS, S_WINDS, S_SOLOIST, S_BELLS, S_BASS, S_RHYTHM };
extern const char *SECTION_NAMES[NSECT];

/* type: 1 = note on, 0 = note off. section 0-5, note 0-127, vel 1-127 */
typedef void (*EmitFn)(void *ud, int on, int section, int note, int vel);

enum { ST_PLAYING, ST_CHANGING, ST_BOW, ST_PAUSED };   /* concert state */

#define SCORE_N 64
typedef struct { double t; int note, section; } ScoreNote;

/* everything the screen needs, copied out under a lock */
typedef struct {
    const char *programme, *mode, *backdrop;
    int  programme_index, nprogrammes;
    char key[8], chord[16], next_chord[16];
    int  beats_per_bar;        /* 0 = free time */
    double beat_phase;         /* 0-1 within the current beat */
    int  beat_in_bar, bar;
    double tempo;
    int  movement, movements;  /* movement number within the piece */
    double arc;                /* 0-1 through the current movement */
    double intensity;          /* 0-1, what the ensemble is playing at */
    double activity[NSECT];    /* glow per section, decays */
    int  sounding[NSECT];      /* notes held right now */
    int  used[NSECT];          /* section takes part in this programme */
    int  hushed[NSECT];
    int  cue_section; double cue_t;   /* last section cued or entering */
    int  state; double state_t;       /* ST_* and when it began */
    int  concert;
    double density;            /* user offset -0.5..+0.5 */
    int  voices, voice_budget;
    double now;
    ScoreNote score[SCORE_N]; int score_head;
    int  palette;              /* colour theme of the programme */
    int  experimental, weird;  /* experimental mode and its weirdness 0-10 */
    unsigned seed;             /* seed of the current experimental piece */
    int  change_same;          /* changing into a fresh piece of the same programme */
} ComposerView;

void composer_init(unsigned seed, EmitFn emit, void *ud);
int  composer_count(void);
const char *composer_name(int i);
void composer_select(int programme, double now);   /* begins a new piece */
void composer_next(double now);                    /* crossfade to next programme */
void composer_new_key(double now);
void composer_update(double now);                  /* call often (every few ms) */
void composer_all_off(void);                       /* silence everything now */
void composer_pause(int on, double now);           /* fermata: stop everything / carry on */
int  composer_paused(void);

void composer_cue(int section, double now);        /* play a phrase now / bring in */
void composer_toggle_hush(int section);
void composer_crescendo(int on);
void composer_density(double delta);               /* L1/R1 */
void composer_set_density(double d);
void composer_set_concert(int on);
void composer_set_voices(int max_voices);          /* ensemble size, 3-12 */
void composer_force_arc(double arc);               /* previews: jump into a movement */

/* experimental mode: the same programmes, bent into stranger but still
 * musical shapes. Turning it on takes effect fully at the next piece
 * (composer_select), which also gets a fresh seed. */
void composer_set_experimental(int on);
int  composer_experimental(void);
void composer_set_weird(int level);                /* 0-10 */
unsigned composer_seed(void);
void composer_restart(double now);                 /* this programme again, after a gentle ring-out */

void composer_view(ComposerView *v);

/* recording hooks: called (with the musical time) when a piece starts, a
 * movement starts, or the chord changes. text is e.g. "Celestial",
 * "D lydian|2|3|4|52.0" (key mode | movement | of | meter | tempo), "Dm7". */
enum { MK_PIECE, MK_MOVEMENT, MK_CHORD };
typedef void (*MarkFn)(void *ud, int kind, const char *text, double t);
void composer_set_marker(MarkFn fn, void *ud);
double composer_event_time(void);   /* time of the note being emitted right now */
int  composer_find(const char *name);   /* programme index by name, -1 if none */
void composer_look(int i, int *palette, const char **backdrop);

#endif
