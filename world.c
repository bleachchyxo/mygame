#include "world.h"
#include "sound.h"
#include <string.h>

/* True honeycomb pitch for a 5-row, 9-wide hex cell. */
#define HEX_DX 14
#define HEX_DY 5
#define HEX_COLS ((MAP_W - 8) / HEX_DX)
#define HEX_ROWS ((MAP_H - 4) / HEX_DY)
#define HEX_TOTAL (HEX_COLS * HEX_ROWS)

static uint32_t lcg_next(uint32_t *state) {
    *state = (*state * 1664525u + 1013904223u);
    return *state;
}

static void hex_center(int gx, int gy, int *cx, int *cy) {
    *cx = 7 + gx * HEX_DX + ((gy & 1) ? (HEX_DX / 2) : 0);
    *cy = 3 + gy * HEX_DY;
}

static void set_wall(World *w, int x, int y, char ch) {
    if (x < 0 || x >= MAP_W || y < 0 || y >= MAP_H) return;
    if (w->walkable[y][x]) return; /* Never overwrite an open interior or portal. */
    w->tiles[y][x] = ch;
    w->hex_wall[y][x] = 1;
}

static void set_floor(World *w, int x, int y) {
    if (x < 0 || x >= MAP_W || y < 0 || y >= MAP_H) return;
    w->tiles[y][x] = ' ';
    w->hex_wall[y][x] = 0;
    w->walkable[y][x] = 1;
}

/*
 * Stamps a clean hexagon centered at (cx, cy):
 *        _____
 *       /     \
 *      /       \
 *      \       /
 *       \_____/
 */
static void stamp_hex_cell(World *w, int cx, int cy) {
    for (int dx = -2; dx <= 2; dx++) set_floor(w, cx + dx, cy - 1);
    for (int dx = -3; dx <= 3; dx++) set_floor(w, cx + dx, cy);
    for (int dx = -2; dx <= 2; dx++) set_floor(w, cx + dx, cy + 1);

    for (int dx = -2; dx <= 2; dx++) {
        set_wall(w, cx + dx, cy - 2, '_');
        set_wall(w, cx + dx, cy + 2, '_');
    }

    set_wall(w, cx - 3, cy - 1, '/');
    set_wall(w, cx - 4, cy,     '/');
    set_wall(w, cx + 3, cy - 1, '\\');
    set_wall(w, cx + 4, cy,     '\\');

    set_wall(w, cx - 4, cy + 1, '\\');
    set_wall(w, cx - 3, cy + 2, '\\');
    set_wall(w, cx + 4, cy + 1, '/');
    set_wall(w, cx + 3, cy + 2, '/');
}

/* Carves a walkable doorway between two adjacent hex centers. */
static void open_portal(World *w, int gx0, int gy0, int gx1, int gy1) {
    int x0, y0, x1, y1;
    hex_center(gx0, gy0, &x0, &y0);
    hex_center(gx1, gy1, &x1, &y1);

    int steps = 16;
    for (int i = 0; i <= steps; i++) {
        int px = x0 + ((x1 - x0) * i) / steps;
        int py = y0 + ((y1 - y0) * i) / steps;
        set_floor(w, px, py);
        set_floor(w, px, py - 1);
        set_floor(w, px, py + 1);
        if (x0 != x1) {
            set_floor(w, px - 1, py);
            set_floor(w, px + 1, py);
        }
    }
}

/* Checks the player's 3x5 sprite box so no limb clips a dark-blue border. */
static int is_walkable(const World *w, int32_t x, int32_t y) {
    for (int32_t dy = -1; dy <= 1; dy++) {
        int32_t py = y + dy;
        if (py < 0 || py >= MAP_H) return 0;
        for (int32_t dx = -2; dx <= 2; dx++) {
            int32_t px = x + dx;
            if (px < 0 || px >= MAP_W) return 0;
            if (w->hex_wall[py][px]) return 0;
        }
    }
    return w->walkable[y][x] != 0;
}

void world_init(World *w) {
    memset(w, 0, sizeof(*w));
    uint32_t rng = 0x5A17C3D1u;

    for (int y = 0; y < MAP_H; y++) {
        memset(w->tiles[y], ' ', MAP_W);
        w->tiles[y][MAP_W] = '\0';
    }

    uint8_t active[HEX_ROWS][HEX_COLS];
    memset(active, 0, sizeof(active));

    int seed_x[7];
    int seed_y[7];
    const int seeds = 7;

    /* 1. Pick irregular cluster hubs leaving broad voids between islands. */
    for (int s = 0; s < seeds; s++) {
        int gx = 1 + (int)(lcg_next(&rng) % (uint32_t)(HEX_COLS > 2 ? HEX_COLS - 2 : 1));
        int gy = 1 + (int)(lcg_next(&rng) % (uint32_t)(HEX_ROWS > 2 ? HEX_ROWS - 2 : 1));
        seed_x[s] = gx;
        seed_y[s] = gy;
        active[gy][gx] = 1;

        for (int k = 0; k < 4; k++) {
            int nx = gx + (int)(lcg_next(&rng) % 3u) - 1;
            int ny = gy + (int)(lcg_next(&rng) % 3u) - 1;
            if (nx >= 0 && nx < HEX_COLS && ny >= 0 && ny < HEX_ROWS) {
                active[ny][nx] = 1;
            }
        }
    }

    /* 2. Connect hubs with a spanning tree so the entire map is reachable. */
    for (int s = 1; s < seeds; s++) {
        int cx = seed_x[s - 1];
        int cy = seed_y[s - 1];
        int tx = seed_x[s];
        int ty = seed_y[s];

        while (cx != tx) {
            int nx = cx + ((cx < tx) ? 1 : -1);
            active[cy][nx] = 1;
            open_portal(w, cx, cy, nx, cy);
            cx = nx;
        }
        while (cy != ty) {
            int ny = cy + ((cy < ty) ? 1 : -1);
            active[ny][cx] = 1;
            open_portal(w, cx, cy, cx, ny);
            cy = ny;
        }
    }

    /* 3. Stamp all active hexes cleanly. */
    for (int gy = 0; gy < HEX_ROWS; gy++) {
        for (int gx = 0; gx < HEX_COLS; gx++) {
            if (!active[gy][gx]) continue;
            int cx, cy;
            hex_center(gx, gy, &cx, &cy);
            stamp_hex_cell(w, cx, cy);
        }
    }

    /* 4. Re-open portals between adjacent active hexes so movement never blocks. */
    for (int gy = 0; gy < HEX_ROWS; gy++) {
        for (int gx = 0; gx < HEX_COLS; gx++) {
            if (!active[gy][gx]) continue;
            if (gx + 1 < HEX_COLS && active[gy][gx + 1]) {
                open_portal(w, gx, gy, gx + 1, gy);
            }
            if (gy + 1 < HEX_ROWS && active[gy + 1][gx]) {
                open_portal(w, gx, gy, gx, gy + 1);
            }
        }
    }

    int start_x, start_y;
    hex_center(seed_x[0], seed_y[0], &start_x, &start_y);

    w->player.x = start_x;
    w->player.y = start_y;
    w->player.hp = 100;
    w->player.max_hp = 100;
    w->player.level = 1;
    w->player.facing = FACE_FRONT;
    w->player.anim = ANIM_IDLE;
    w->player.walk_rng = 0x9E3779B9u;

    w->tick = 0;
    w->running = 1;

    sound_init();
}

void world_move_player(World *w, int32_t dx, int32_t dy) {
    Player *p = &w->player;
    p->idle_ticks = 0;

    if (dy < 0 && dx == 0) {
        p->facing = FACE_BACK;
    } else if (dy > 0 && dx == 0) {
        p->facing = FACE_FRONT;
    } else if (dx > 0) {
        p->facing = FACE_RIGHT;
    } else if (dx < 0) {
        p->facing = FACE_LEFT;
    }

    int32_t nx = p->x + dx;
    int32_t ny = p->y + dy;
    int can_step = is_walkable(w, nx, ny);
    int was_walking = p->is_walking;

    if (can_step) {
        p->x = nx;
        p->y = ny;
        sound_play_random(SFX_STEP, &p->walk_rng);
    }

    p->walk_ticks = 4;
    p->is_walking = 1;

    if (dx != 0) {
        p->walk_stride_idx = was_walking ? ((p->walk_stride_idx + 1) & 1) : 0;
    } else {
        if (!was_walking) {
            uint32_t r = lcg_next(&p->walk_rng) ^ (w->tick * 2654435761u);
            p->walk_start_leg = (r & 1u) ? 1 : 2;
            p->walk_stride_idx = 0;
        } else {
            p->walk_stride_idx = (p->walk_stride_idx + 1) & 1;
        }
    }

    if (p->anim == ANIM_WAIT) {
        p->anim = ANIM_IDLE;
        p->anim_step = 0;
        p->anim_hold = 0;
    }
}

void world_tick(World *w) {
    Player *p = &w->player;
    w->tick++;

    if (p->walk_ticks > 0) {
        p->walk_ticks--;
        if (p->walk_ticks == 0) {
            p->is_walking = 0;
            p->walk_stride_idx = 0;
        }
    }

    switch (p->anim) {
        case ANIM_IDLE:
            if (!p->is_walking) {
                p->idle_ticks++;
                if (p->idle_ticks >= 80) {
                    p->facing = FACE_FRONT;
                    p->anim = ANIM_WAIT;
                    p->anim_step = 0;
                    p->anim_hold = 0;
                    p->idle_ticks = 0;
                }
            }
            break;

        case ANIM_WAIT:
            p->anim_hold++;
            if (p->anim_hold >= 3) {
                p->anim_hold = 0;
                p->anim_step++;
            }
            if (p->anim_step >= 7) {
                p->anim = ANIM_IDLE;
                p->anim_step = 0;
                p->anim_hold = 0;
                p->idle_ticks = 0;
            }
            break;
    }
}
