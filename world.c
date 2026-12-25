#include "world.h"
#include "sound.h"
#include <string.h>

#define HEX_COLS 18
#define HEX_ROWS 11
#define HEX_COUNT 80

static uint32_t lcg_next(uint32_t *state) {
    *state = (*state * 1664525u + 1013904223u);
    return *state;
}

static void add_wall(World *w, int x, int y, char glyph) {
    w->walkable[y][x] |= w->hex_wall[y][x];
    w->hex_wall[y][x] = 1;
    w->tiles[y][x] = glyph;
}

static void stamp_hex(World *w, int cx, int cy) {
    for (int dx = -3; dx <= 3; dx++) {
        if (dx >= -2 && dx <= 2) {
            add_wall(w, cx + dx, cy - 2, '_');
            add_wall(w, cx + dx, cy + 2, '_');
            w->walkable[cy - 1][cx + dx] = w->walkable[cy + 2][cx + dx] = 1;
        }
        w->walkable[cy][cx + dx] = w->walkable[cy + 1][cx + dx] = 1;
    }
    add_wall(w, cx - 3, cy - 1, '/');
    add_wall(w, cx - 4, cy,     '/');
    add_wall(w, cx - 4, cy + 1, '\\');
    add_wall(w, cx - 3, cy + 2, '\\');
    add_wall(w, cx + 3, cy - 1, '\\');
    add_wall(w, cx + 4, cy,     '\\');
    add_wall(w, cx + 4, cy + 1, '/');
    add_wall(w, cx + 3, cy + 2, '/');
}

static void generate_hexes(World *w, uint32_t seed) {
    uint8_t used[HEX_COLS][HEX_ROWS] = {0};
    int col = HEX_COLS / 2, row = HEX_ROWS / 2;
    w->player.x = 4 + col * 7;
    w->player.y = 2 + row * 4 + (col & 1) * 2;

    for (int placed = 0; placed < HEX_COUNT;) {
        if (!used[col][row]) {
            used[col][row] = 1;
            stamp_hex(w, 4 + col * 7, 2 + row * 4 + (col & 1) * 2);
            placed++;
        }
        int side = (lcg_next(&seed) >> 16) % 6;
        int next_col = side < 2 ? col : col + (side & 1 ? 1 : -1);
        int next_row = side < 2 ? row + (side ? 1 : -1) : row + (col & 1) - (side < 4);
        if (next_col < 0 || next_col >= HEX_COLS || next_row < 0 || next_row >= HEX_ROWS) continue;
        col = next_col;
        row = next_row;
    }
}

static void scatter_bits(World *w, uint32_t seed) {
    for (int y = 0; y < MAP_H; y++) {
        for (int x = 0; x < MAP_W; x++) {
            uint32_t roll = lcg_next(&seed) >> 16;
            if (roll % 14 || w->walkable[y][x] || w->hex_wall[y][x]) continue;
            w->tiles[y][x] = roll & 16 ? '1' : '0';
        }
    }
}

static int is_walkable(const World *w, int32_t x, int32_t y) {
    return w->walkable[y][x] && w->walkable[y + 1][x];
}

static int try_step(World *w, int32_t dx, int32_t dy) {
    Player *p = &w->player;
    if (!is_walkable(w, p->x + dx, p->y + dy)) return 0;
    p->x += dx;
    p->y += dy;
    return 1;
}

void world_init(World *w) {
    memset(w, 0, sizeof(*w));
    for (int y = 0; y < MAP_H; y++) memset(w->tiles[y], ' ', MAP_W);
    generate_hexes(w, 0x5A17C3D1u);
    scatter_bits(w, 0xB17B17u);

    w->player.hp = w->player.max_hp = 100;
    w->player.level = 1;
    w->player.walk_rng = 0x9E3779B9u;
    w->running = 1;

    sound_init();
}

void world_move_player(World *w, int32_t dx, int32_t dy) {
    Player *p = &w->player;
    p->idle_ticks = 0;

    if (dx > 0) p->facing = FACE_RIGHT;
    else if (dx < 0) p->facing = FACE_LEFT;
    else if (dy < 0) p->facing = FACE_BACK;
    else if (dy > 0) p->facing = FACE_FRONT;

    int was_walking = p->is_walking;

    if (try_step(w, dx, dy) ||
        try_step(w, dx ? dx : 1, dy ? dy : 1) ||
        try_step(w, dx ? dx : -1, dy ? dy : -1)) {
        sound_play_random(SFX_STEP, &p->walk_rng);
    }

    p->walk_ticks = 4;
    p->is_walking = 1;

    if (was_walking) {
        p->walk_stride_idx = (p->walk_stride_idx + 1) & 1;
    } else {
        p->walk_stride_idx = 0;
        if (dx == 0) {
            uint32_t roll = lcg_next(&p->walk_rng) ^ (w->tick * 2654435761u);
            p->walk_start_leg = (roll & 1u) ? 1 : 2;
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

    if (p->walk_ticks > 0 && --p->walk_ticks == 0) {
        p->is_walking = 0;
        p->walk_stride_idx = 0;
    }

    if (p->anim == ANIM_IDLE) {
        if (p->is_walking || ++p->idle_ticks < 80) return;
        p->facing = FACE_FRONT;
        p->anim = ANIM_WAIT;
        p->anim_step = p->anim_hold = p->idle_ticks = 0;
        return;
    }

    if (++p->anim_hold < 3) return;
    p->anim_hold = 0;
    if (++p->anim_step < 7) return;
    p->anim = ANIM_IDLE;
    p->anim_step = p->idle_ticks = 0;
}
