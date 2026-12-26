#define _POSIX_C_SOURCE 200809L

#include "world.h"
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#define BIT_LIFE 64

typedef enum { COL_DEFAULT, COL_CYAN, COL_BLUE, COL_LIGHT_BLUE, COL_PURPLE, COL_PINK, COL_GRAY, COL_WHITE } ColorId;

static const char *COLOR_CODES[] = {
    "\x1b[0m", "\x1b[36m", "\x1b[38;5;19m", "\x1b[38;5;39m",
    "\x1b[35m", "\x1b[95m", "\x1b[38;5;238m", "\x1b[38;5;250m"
};

static const char *WAIT_FRAMES[3][3] = {
    { "  o  ", " /|\\ ", " / \\ " },
    { "  o> ", " /|  ", " / \\ " },
    { "  o- ", " /|  ", " / \\ " }
};
static const char *WALK_RIGHT_FRAMES[3][3] = {
    { "  o  ", " <(. ", " -|  " },
    { "  o  ", " /(- ", " />  " },
    { "  o  ", " /|\\ ", " / \\ " }
};
static const char *WALK_LEFT_FRAMES[3][3] = {
    { "  o  ", " .)> ", "  |- " },
    { "  o  ", " -)\\ ", "  <\\ " },
    { "  o  ", " /|\\ ", " / \\ " }
};
static const char *WALK_FRONT_FRAMES[3][3] = {
    { "  o  ", " /|\\ ", " / \\ " },
    { "  o  ", " /|) ", " ' \\ " },
    { "  o  ", " (|\\ ", " / ' " }
};

static const char **player_sprite(const Player *p) {
    static const int wait_order[7] = {0, 1, 2, 1, 2, 1, 0};
    int stride = p->walk_stride_idx & 1;

    if (p->anim == ANIM_WAIT) return WAIT_FRAMES[wait_order[p->anim_step < 7 ? p->anim_step : 0]];
    if (p->facing == FACE_RIGHT) return WALK_RIGHT_FRAMES[p->is_walking ? stride : 2];
    if (p->facing == FACE_LEFT) return WALK_LEFT_FRAMES[p->is_walking ? stride : 2];
    if (!p->is_walking) return WALK_FRONT_FRAMES[0];
    return WALK_FRONT_FRAMES[(p->walk_start_leg == 1) == stride ? 2 : 1];
}

static void query_term_size(int *cols, int *rows) {
    *cols = 80;
    *rows = 24;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
        *cols = info.srWindow.Right - info.srWindow.Left + 1;
        *rows = info.srWindow.Bottom - info.srWindow.Top + 1;
    }
#else
    struct winsize size;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col && size.ws_row) {
        *cols = size.ws_col;
        *rows = size.ws_row;
    }
#endif
}

static int camera_origin(int player, int view, int map) {
    if (view >= map) return (map - view) / 2;
    int origin = player - view / 2;
    if (origin > map - view) return map - view;
    return origin < 0 ? 0 : origin;
}

static uint32_t mix(uint32_t value) {
    value = (value ^ (value >> 16)) * 0x45d9f3bu;
    value = (value ^ (value >> 16)) * 0x45d9f3bu;
    return value ^ (value >> 16);
}

static char void_glyph(int x, int y, uint32_t tick, ColorId *color) {
    uint32_t seed = mix((uint32_t)(y * MAP_W + x));
    uint32_t time = tick + seed % BIT_LIFE;
    uint32_t roll = mix(seed + time / BIT_LIFE);
    uint32_t age = time % BIT_LIFE;

    if (roll % 8 || age >= BIT_LIFE / 2) return ' ';
    *color = age < BIT_LIFE / 4 ? COL_WHITE : COL_GRAY;
    return roll & 8 ? '1' : '0';
}

static char map_glyph(const World *w, int x, int y, ColorId *color) {
    if (x >= 0 && x < MAP_W && y >= 0 && y < MAP_H) {
        if (w->hex_wall[y][x]) {
            *color = w->hex_wall[y][x] > 1 ? COL_BLUE : COL_LIGHT_BLUE;
            return w->tiles[y][x];
        }
        if (w->walkable[y][x]) return ' ';
    }
    return void_glyph(x, y, w->tick, color);
}

void render_init(void) {
    printf("\x1b[?25l\x1b[2J");
    fflush(stdout);
}

void render_cleanup(void) {
    printf("\x1b[?25h\x1b[0m\n");
    fflush(stdout);
}

void render_world(const World *w) {
    int view_cols, view_rows;
    query_term_size(&view_cols, &view_rows);

    const Player *p = &w->player;
    const char **sprite = player_sprite(p);
    int cam_x = camera_origin(p->x, view_cols, MAP_W);
    int cam_y = camera_origin(p->y, view_rows, MAP_H);
    int filled = p->max_hp > 0 ? p->hp * 16 / p->max_hp : 0;
    ColorId active = COL_DEFAULT;

    printf("\x1b[H%s", COLOR_CODES[active]);

    for (int r = 0; r < view_rows; r++) {
        for (int c = 0; c < view_cols; c++) {
            int x = cam_x + c, y = cam_y + r;
            int sx = x - p->x + 2, sy = y - p->y + 1;
            char glyph;
            ColorId color = COL_DEFAULT;

            if (r == 0 && c < 19) {
                glyph = c == 0 ? '[' : c == 1 ? '+' : c == 2 ? ']' : c - 3 < filled ? '#' : ' ';
                color = c == 0 || c == 2 ? COL_PURPLE : COL_PINK;
            } else if (sx >= 0 && sx < 5 && sy >= 0 && sy < 3 && sprite[sy][sx] != ' ') {
                glyph = sprite[sy][sx];
                color = COL_CYAN;
            } else {
                glyph = map_glyph(w, x, y, &color);
            }

            if (color != active) printf("%s", COLOR_CODES[active = color]);
            putchar(glyph);
        }
        if (r < view_rows - 1) putchar('\n');
    }

    printf("\x1b[0m");
    fflush(stdout);
}
