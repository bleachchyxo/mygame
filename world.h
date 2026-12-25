#ifndef WORLD_H
#define WORLD_H

#include <stdint.h>

#define MAP_W 128
#define MAP_H 48

typedef enum {
    ANIM_IDLE = 0,
    ANIM_WAIT
} AnimType;

typedef enum {
    FACE_FRONT = 0,
    FACE_BACK,
    FACE_RIGHT,
    FACE_LEFT
} Facing;

typedef struct {
    int32_t x;
    int32_t y;
    int32_t hp;
    int32_t max_hp;
    int32_t level;
    Facing facing;

    AnimType anim;
    int32_t anim_step;
    int32_t anim_hold;
    int32_t idle_ticks;
    int32_t walk_ticks;
    int32_t is_walking;
    int32_t walk_stride_idx;
    int32_t walk_start_leg;  /* 1 for pose2, 2 for pose3 */
    uint32_t walk_rng;
} Player;

typedef struct {
    char tiles[MAP_H][MAP_W + 1];
    uint8_t hex_wall[MAP_H][MAP_W];  /* 1 = dark blue hex border */
    uint8_t walkable[MAP_H][MAP_W];  /* 1 = inside a hexagon */
    Player player;
    uint32_t tick;
    int running;
} World;

void world_init(World *w);
void world_move_player(World *w, int32_t dx, int32_t dy);
void world_tick(World *w);

#endif
