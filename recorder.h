/* Conductor - records each piece and writes standard MIDI files.
 * Capture functions run in the timing thread (with the app's lock held);
 * file writing happens in the main thread through recorder_flush(). */
#ifndef CONDUCTOR_RECORDER_H
#define CONDUCTOR_RECORDER_H
#include "composer.h"

void recorder_init(const char *base_dir, const int channels[NSECT]);
void recorder_note(int on, int section, int note, int vel, double t);
void recorder_mark(int kind, const char *text, double t);   /* MarkFn from the composer */
void recorder_keep(void);                 /* keep the current piece */
int  recorder_is_kept(void);              /* current piece is marked to keep */
void recorder_set_all(int on);            /* save every piece */
int  recorder_all(void);
void recorder_finish(double t);           /* end the current piece now (quit, replay) */

/* main thread: hand over a finished piece. Returns 1 if one was ready. */
typedef struct RecPiece RecPiece;
RecPiece *recorder_take(void);
/* write it (outside the lock); returns the file name written, or NULL */
const char *recorder_write(RecPiece *p);
void recorder_free(RecPiece *p);
/* write a snapshot of the piece in progress (keep pressed mid-piece) */
RecPiece *recorder_snapshot(double now);

#endif
