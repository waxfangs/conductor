/* Conductor - concert hall visuals, drawn in software into a small framebuffer */
#ifndef CONDUCTOR_SCENE_H
#define CONDUCTOR_SCENE_H
#include <stdint.h>
#include "composer.h"

#define SCN_W 512
#define SCN_H 384

void scene_init(void);
void scene_set_brightness(int level);   /* 0 = original, 1-4 brighter (default 2) */
int  scene_get_brightness(void);
/* selected: section the conductor is looking at; connected: FM-1 found */
void scene_draw(uint32_t *fb, const ComposerView *v, double t, double dt, int selected,
                int connected, const char *toast, float toast_alpha);

void scene_set_channels(const int ch[NSECT]);   /* colour sections by their Tonitor track */
void scene_set_badges(int keep, int rec, int replay);
/* the kept-pieces list, drawn on top of the hall while open */
void scene_set_library(int open, const char **titles, int n, int sel);
void scene_set_help(int on);   /* controls cheat sheet (hold Select) */

#endif
