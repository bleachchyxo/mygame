#define _POSIX_C_SOURCE 200809L

#include "world.h"
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

typedef enum {
    COL_DEFAULT = 0,
    COL_CYAN,
    COL_BLUE,
    COL_PURPLE,
    COL_PINK
} ColorId;

static const char *color_code(ColorId c) {
    switch (c) {
        case COL_CYAN:   return "\x1b[36m";
        case COL_BLUE:   return "\x1b[34m";
        case COL_PURPLE: return "\x1b[35m";
        case COL_PINK:   return "\x1b[95m";
        default:         return "\x1b[0m";
    }
}

static void query_term_size(int *cols, int *rows) {
    int c = 80, r = 24;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) {
        c = info.srWindow.Right - info.srWindow.Left + 1;
        r = info.srWindow.Bottom - info.srWindow.Top + 1;
    }
#else
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0) {
        if (ws.ws_col > 0) c = (int)ws.ws_col;
        if (ws.ws_row > 0) r = (int)ws.ws_row;
    }
#endif
    if (c < 24) c = 24;
    if (r < 8) r = 8;
    *cols = c;
    *rows = r;
}

static const char *WAIT_FRAMES[3][3] = {
    { "  o  ", " /|\\ ", " / \\ " },
    { "  o> ", " /|  ", " / \\ " },
    { "  o- ", " /|  ", " / \\ " }
};

/* Walk right: [0]=pose 1, [1]=pose 2, [2]=default idle */
static const char *WALK_RIGHT_FRAMES[3][3] = {
    { "  o  ", " <(. ", " -|  " },
    { "  o  ", " /(- ", " />  " },
    { "  o  ", " /|\\ ", " / \\ " }
};

/* Walk left: [0]=pose 1, [1]=pose 2, [2]=default idle */
static const char *WALK_LEFT_FRAMES[3][3] = {
    { "  o  ", " .)> ", "  |- " },
    { "  o  ", " -)\\ ", "  <\\ " },
    { "  o  ", " /|\\ ", " / \\ " }
};

/* Walk front/back: [0]=default pose 1, [1]=pose 2, [2]=pose 3 */
static const char *WALK_FRONT_FRAMES[3][3] = {
    { "  o  ", " /|\\ ", " / \\ " },
    { "  o  ", " /|) ", " ' \\ " },
    { "  o  ", " (|\\ ", " / ' " }
};

static void get_player_sprite(const Player *p, const char *out[3]) {
    static const int wait_idx[7] = {0, 1, 2, 1, 2, 1, 0};

    if (p->anim == ANIM_WAIT) {
        int f = wait_idx[p->anim_step < 7 ? p->anim_step : 0];
        for (int r = 0; r < 3; r++) out[r] = WAIT_FRAMES[f][r];
        return;
    }

    if (p->facing == FACE_RIGHT) {
        int f = p->is_walking ? (p->walk_stride_idx & 1) : 2;
        for (int r = 0; r < 3; r++) out[r] = WALK_RIGHT_FRAMES[f][r];
    } else if (p->facing == FACE_LEFT) {
        int f = p->is_walking ? (p->walk_stride_idx & 1) : 2;
        for (int r = 0; r < 3; r++) out[r] = WALK_LEFT_FRAMES[f][r];
    } else {
        int f = 0;
        if (p->is_walking) {
            int alt = p->walk_stride_idx & 1;
            f = (p->walk_start_leg == 1) ? (alt ? 2 : 1) : (alt ? 1 : 2);
        }
        for (int r = 0; r < 3; r++) out[r] = WALK_FRONT_FRAMES[f][r];
    }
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
    int term_cols = 80;
    int term_rows = 24;
    query_term_size(&term_cols, &term_rows);

    int map_rows = term_rows;
    int map_cols = term_cols;

    int cam_x = w->player.x - map_cols / 2;
    int cam_y = w->player.y - map_rows / 2;
    if (cam_x < 0) cam_x = 0;
    if (cam_y < 0) cam_y = 0;
    if (cam_x > MAP_W - map_cols) cam_x = (MAP_W > map_cols) ? (MAP_W - map_cols) : 0;
    if (cam_y > MAP_H - map_rows) cam_y = (MAP_H > map_rows) ? (MAP_H - map_rows) : 0;

    static char glyphs[MAP_H][MAP_W];
    static ColorId colors[MAP_H][MAP_W];

    for (int y = 0; y < MAP_H; y++) {
        for (int x = 0; x < MAP_W; x++) {
            glyphs[y][x] = w->tiles[y][x];
            colors[y][x] = w->hex_wall[y][x] ? COL_BLUE : COL_DEFAULT;
        }
    }

    const Player *p = &w->player;
    const char *sprite[3];
    get_player_sprite(p, sprite);

    for (int sy = 0; sy < 3; sy++) {
        int gy = p->y - 1 + sy;
        if (gy < 0 || gy >= MAP_H) continue;
        for (int sx = 0; sx < 5; sx++) {
            char ch = sprite[sy][sx];
            if (ch == ' ') continue;
            int gx = p->x - 2 + sx;
            if (gx >= 0 && gx < MAP_W) {
                glyphs[gy][gx] = ch;
                colors[gy][gx] = COL_CYAN;
            }
        }
    }

    int filled = 0;
    if (p->max_hp > 0) {
        filled = (p->hp * 16) / p->max_hp;
        if (filled < 0) filled = 0;
        if (filled > 16) filled = 16;
    }

    typedef struct { char ch; ColorId col; } HudCell;
    HudCell hud[20];
    hud[0] = (HudCell){'[', COL_PURPLE};
    hud[1] = (HudCell){'+', COL_PINK};
    hud[2] = (HudCell){']', COL_PURPLE};
    for (int i = 0; i < 16; i++) {
        hud[3 + i] = (HudCell){(i < filled) ? '#' : ' ', COL_PINK};
    }

    printf("\x1b[H");
    ColorId active = COL_DEFAULT;
    printf("%s", color_code(active));

    for (int r = 0; r < map_rows; r++) {
        int wy = cam_y + r;
        for (int c = 0; c < map_cols; c++) {
            int wx = cam_x + c;
            char ch = ' ';
            ColorId col = COL_DEFAULT;

            if (r == 0 && c < 19) {
                ch = hud[c].ch;
                col = hud[c].col;
            } else if (wy >= 0 && wy < MAP_H && wx >= 0 && wx < MAP_W) {
                ch = glyphs[wy][wx];
                col = colors[wy][wx];
            }

            if (col != active) {
                printf("%s", color_code(col));
                active = col;
            }
            putchar(ch);
        }
        if (r < map_rows - 1) {
            putchar('\n');
        }
    }

    printf("\x1b[0m");
    fflush(stdout);
}
