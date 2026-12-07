/* Conductor - concert hall visuals, drawn in software into a small framebuffer */
#ifndef CONDUCTOR_SCENE_H
#define CONDUCTOR_SCENE_H
#include <stdint.h>
#include "composer.h"

#define SCN_W 512
#define SCN_H 384

void scene_init(void);
/* selected: section the conductor is looking at; connected: FM-1 found */
void scene_draw(uint32_t *fb, const ComposerView *v, double t, double dt, int selected,
                int connected, const char *toast, float toast_alpha);

#endif
