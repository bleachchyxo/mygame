#ifndef WORLD_H
#define WORLD_H

#include <stdint.h>

#define HEX_COLS 31
#define HEX_ROWS 19
#define HEX_COUNT 260
#define MAP_W (HEX_COLS * 7 + 2)
#define MAP_H (HEX_ROWS * 4 + 3)

typedef enum { ANIM_IDLE, ANIM_WAIT } AnimType;
typedef enum { FACE_FRONT, FACE_BACK, FACE_RIGHT, FACE_LEFT } Facing;

typedef struct {
    int32_t x, y, hp, max_hp, level;
    Facing facing;
    AnimType anim;
    int32_t anim_step, anim_hold, idle_ticks, walk_ticks;
    int32_t is_walking, walk_stride_idx, walk_start_leg;
    uint32_t walk_rng;
} Player;

typedef struct {
    char tiles[MAP_H][MAP_W];
    uint8_t hex_wall[MAP_H][MAP_W];
    uint8_t walkable[MAP_H][MAP_W];
    Player player;
    uint32_t tick;
    int running;
} World;

void world_init(World *w);
void world_move_player(World *w, int32_t dx, int32_t dy);
void world_tick(World *w);

#endif
