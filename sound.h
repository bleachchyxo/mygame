#ifndef SOUND_H
#define SOUND_H

#include <stdint.h>

typedef enum {
    SFX_STEP = 0,
    SFX_HIT
} SfxKind;

void sound_init(void);
void sound_play_random(SfxKind kind, uint32_t *rng);
void sound_shutdown(void);

#endif
