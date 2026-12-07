/* Conductor - replays kept pieces (the MIDI files Conductor writes) through the FM-1,
 * and fills in a ComposerView so the hall animates as if the piece were live. */
#ifndef CONDUCTOR_PLAYER_H
#define CONDUCTOR_PLAYER_H
#include "composer.h"

#define LIB_MAX 64
typedef struct { char file[128]; char title[64]; } LibItem;

/* lists kept pieces, newest first; returns how many */
int  player_list(const char *dir, LibItem *items, int max);

/* channels: which MIDI channel each section uses (to map back to sections) */
int  player_load(const char *path, const int channels[NSECT]);   /* 1 = ok */
void player_start(double now);
int  player_update(double now);   /* sends due notes through emit; 0 when finished */
void player_stop(void);           /* silences everything it started */
void player_view(ComposerView *v);
void player_set_emit(EmitFn emit, void *ud);
double player_length(void);       /* seconds */

#endif
