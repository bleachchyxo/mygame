#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <conio.h>
#include <windows.h>
#ifdef _MSC_VER
#pragma comment(lib, "winmm.lib")
#endif
#else
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#endif

#define MAP_W 344
#define MAP_H 221
#define HEX_COLS 46
#define HEX_ROWS 52
#define SPAWN_COL 24
#define SPAWN_ROW 41
#define SPAWN_X (14 + SPAWN_COL * 7)
#define SPAWN_Y (7 + SPAWN_ROW * 4)
#define TICK_MS 65
#define FRAME_TICKS 3
#define WALK_TICKS 6
#define IDLE_TICKS 80
#define WAIT_TICKS 21
#define GLOW_TICKS 12
#define HEALTH_BAR 16
#define BIT_LIFE 64

enum { PURPLE = 5, CYAN = 6, PINK = 13, DARK_BLUE = 19, LIGHT_BLUE = 39,
       YELLOW = 220, LIGHT_YELLOW = 229 };
enum { STAND, WAVE, REST, WALK_RIGHT, WALK_LEFT = 5, WALK_FRONT = 7 };

typedef struct { char glyph; uint8_t color; } Cell;
typedef struct { char wall; uint8_t owners, walkable; } Tile;

static const char *SPRITES[] = {
    "  o   /|\\  / \\ ", "  o>  /|   / \\ ", "  o-  /|   / \\ ",
    "  o   <(.  -|  ", "  o   /(-  />  ",
    "  o   .)>   |- ", "  o   -)\\   <\\ ",
    "  o   /|)  ' \\ ", "  o   (|\\  / ' "
};
static const int HALF_WIDTH[5] = {2, 3, 4, 4, 3};
static const uint8_t PULSE[] = {236, 242, 248, 250, 248, 246, 244, 242, 240, 238, 236, 234};
static const struct { int col, row, width, height; } ZONES[] = {
    { 1,  0,  5, 4}, {16,  0,  7, 4}, {32,  0,  7,  4}, { 4,  1, 30,  3}, { 2,  2,  3, 14},
    {34,  2,  3, 6}, {22,  6, 22, 13}, {11,  8, 13,  4}, { 0, 14,  7,  5}, { 5, 16,  9,  3},
    {12, 15,  7, 5}, {14, 18,  3,  5}, { 2, 21, 22, 13}, {22, 26,  9,  3}, {29, 22, 17, 11},
    { 6, 32,  3, 16}, {16, 37, 28,  9}, {33, 45,  7,  7}, { 3, 46,  9,  6}, { 9, 48, 26,  3}
};

static Tile map[MAP_H][MAP_W];
static struct { int x, y, health, pose, stride, walk_ticks, idle_ticks; } player =
    { .x = SPAWN_X, .y = SPAWN_Y - 1, .health = 100 };
static uint32_t tick;
static int running = 1;

#ifdef _WIN32
static void terminal_open(void) {
    DWORD mode = 0;
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    GetConsoleMode(output, &mode);
    SetConsoleMode(output, mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    signal(SIGINT, SIG_IGN);
}

static void terminal_close(void) {}

static void terminal_size(int *columns, int *rows) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info)) return;
    *columns = info.srWindow.Right - info.srWindow.Left + 1;
    *rows = info.srWindow.Bottom - info.srWindow.Top + 1;
}

static uint64_t clock_ms(void) { return GetTickCount64(); }

static int read_key(int timeout_ms) {
    for (uint64_t deadline = clock_ms() + timeout_ms; !_kbhit(); Sleep(5))
        if (clock_ms() >= deadline) return -1;
    return _getch();
}

static void play_sound(const char *path) {
    PlaySoundA(path, NULL, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
}
#else
static struct termios original_mode;

static void terminal_open(void) {
    signal(SIGCHLD, SIG_IGN);
    tcgetattr(STDIN_FILENO, &original_mode);
    struct termios raw_mode = original_mode;
    raw_mode.c_lflag &= ~(ECHO | ICANON | ISIG);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw_mode);
}

static void terminal_close(void) { tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_mode); }

static void terminal_size(int *columns, int *rows) {
    struct winsize size;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) || !size.ws_col || !size.ws_row) return;
    *columns = size.ws_col;
    *rows = size.ws_row;
}

static uint64_t clock_ms(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static int read_key(int timeout_ms) {
    fd_set inputs;
    FD_ZERO(&inputs);
    FD_SET(STDIN_FILENO, &inputs);
    struct timeval timeout = { 0, timeout_ms * 1000 };
    unsigned char key;
    if (select(STDIN_FILENO + 1, &inputs, NULL, NULL, &timeout) <= 0) return -1;
    return read(STDIN_FILENO, &key, 1) == 1 ? key : -1;
}

static void play_sound(const char *path) {
    if (access(path, R_OK) || fork() != 0) return;
    if (!freopen("/dev/null", "w", stdout) || !freopen("/dev/null", "w", stderr)) _exit(1);
    execlp("afplay", "afplay", path, (char *)NULL);
    execlp("paplay", "paplay", path, (char *)NULL);
    execlp("aplay", "aplay", "-q", path, (char *)NULL);
    _exit(1);
}
#endif

static uint32_t mix(uint32_t value) {
    value = (value ^ (value >> 16)) * 0x45d9f3bu;
    value = (value ^ (value >> 16)) * 0x45d9f3bu;
    return value ^ (value >> 16);
}

static int coast_inset(int edge, int along) { return mix(edge * 97 + along / 3) % 3 == 0; }

static int is_zone(int col, int row) {
    for (int i = 0; i < (int)(sizeof ZONES / sizeof *ZONES); i++) {
        int is_rough = ZONES[i].width >= 5 && ZONES[i].height >= 5;
        int inset_x = is_rough && coast_inset(i, row);
        int inset_y = is_rough && coast_inset(i + 32, col);
        int x = col - ZONES[i].col - inset_x, y = row - ZONES[i].row - inset_y;
        if (x >= 0 && x < ZONES[i].width - 2 * inset_x && y >= 0 && y < ZONES[i].height - 2 * inset_y) return 1;
    }
    return 0;
}

static int is_hole(int col, int row) {
    uint32_t seed = mix(col / 6 + row / 6 * 64 + 5000);
    int x = col % 6 - 2, y = row % 6 - 2;
    int in_shape = (y == 0 && (x == 0 || (x == 1 && seed & 2))) || (y == 1 && x == 0 && seed & 4);
    int near_spawn = abs(col - SPAWN_COL) < 7 && abs(row - SPAWN_ROW) < 7;

    if (seed & 1 || !in_shape || near_spawn) return 0;
    for (int i = 0; i < 36; i++)
        if (!is_zone(col - 2 + i % 6, row - 2 + i / 6)) return 0;
    return 1;
}

static void stamp_tile(int x, int y, char wall, int is_floor) {
    Tile *tile = &map[y][x];
    tile->walkable |= is_floor || tile->owners;
    if (!wall) return;
    tile->wall = wall;
    tile->owners++;
}

static void stamp_hex(int center_x, int center_y) {
    for (int dy = -2; dy <= 2; dy++) {
        int half = HALF_WIDTH[dy + 2];
        for (int dx = -half; dx <= half; dx++) {
            int is_side = dy > -2 && abs(dx) == half;
            char side = (dx < 0) == (dy <= 0) ? '/' : '\\';
            char wall = is_side ? side : abs(dy) == 2 ? '_' : 0;
            stamp_tile(center_x + dx, center_y + dy, wall, !wall || (dy == 2 && !is_side));
        }
    }
}

static void build_map(void) {
    for (int i = 0; i < HEX_COLS * HEX_ROWS; i++) {
        int col = i % HEX_COLS, row = i / HEX_COLS;
        if (is_zone(col, row) && !is_hole(col, row)) stamp_hex(14 + col * 7, 7 + row * 4 + (col & 1) * 2);
    }
}

static void walk(int dx, int dy) {
    if (!player.walk_ticks) player.stride = !dx && (tick & 1);
    player.pose = dx > 0 ? WALK_RIGHT : dx < 0 ? WALK_LEFT : WALK_FRONT;
    player.walk_ticks = WALK_TICKS;
    player.idle_ticks = 0;
    if (!map[player.y + dy + 1][player.x + dx].walkable) return;
    player.x += dx;
    player.y += dy;

    char path[32];
    snprintf(path, sizeof path, "assets/sfx/step_%d.wav", (int)(clock_ms() % 3) + 1);
    play_sound(path);
}

static void handle_key(int key) {
    switch (key) {
        case 'h': walk(-1, 0); break;
        case 'j': walk(0, 1); break;
        case 'k': walk(0, -1); break;
        case 'l': walk(1, 0); break;
        case 'q': case 3: running = 0; break;
    }
}

static void update_tick(void) {
    tick++;
    if (player.walk_ticks) {
        player.walk_ticks--;
        player.stride ^= tick % FRAME_TICKS == 0;
    } else if (++player.idle_ticks == IDLE_TICKS + WAIT_TICKS) {
        player.idle_ticks = 0;
    }
}

static const char *player_sprite(void) {
    if (player.walk_ticks) return SPRITES[player.pose + player.stride];
    if (player.idle_ticks < IDLE_TICKS) return SPRITES[STAND];
    int step = (player.idle_ticks - IDLE_TICKS) / 3;
    return SPRITES[step % 6 == 0 ? STAND : step % 2 ? WAVE : REST];
}

static Cell ambient_cell(uint32_t seed) {
    uint32_t time = tick + seed % BIT_LIFE;
    uint32_t roll = mix(seed + time / BIT_LIFE);

    if (roll % 24 || time % BIT_LIFE >= BIT_LIFE / 2) return (Cell){ ' ', 0 };
    return (Cell){ roll & 32 ? '1' : '0', time % BIT_LIFE < BIT_LIFE / 4 ? 245 : 238 };
}

static Cell void_cell(int column, int row) {
    uint32_t beat = tick / FRAME_TICKS;
    uint32_t step = beat % sizeof PULSE, wave = beat / sizeof PULSE;
    uint32_t seed = mix((uint32_t)(row * 1024 + column));
    uint32_t roll = mix(seed + wave);

    if (roll % 16) return ambient_cell(seed);
    return (Cell){ roll & 16 ? '1' : '0', PULSE[step] };
}

static Cell health_cell(int column) {
    if (column < 3) return (Cell){ "[+]"[column], column == 1 ? PINK : PURPLE };
    return (Cell){ column - 3 < player.health * HEALTH_BAR / 100 ? '#' : ' ', PINK };
}

static uint8_t wall_color(int x, int y) {
    int dx = abs(x - SPAWN_X), dy = y - SPAWN_Y;
    int is_glowing = tick < GLOW_TICKS * 2 && abs(dy) <= 2 && dx <= HALF_WIDTH[dy + 2];

    if (is_glowing) return tick < GLOW_TICKS ? LIGHT_YELLOW : YELLOW;
    return map[y][x].owners > 1 ? DARK_BLUE : LIGHT_BLUE;
}

static Cell screen_cell(const char *sprite, int column, int row, int x, int y) {
    if (row == 0 && column < HEALTH_BAR + 3) return health_cell(column);

    int sprite_x = x - player.x + 2, sprite_y = y - player.y + 1;
    int behind_player = sprite_x >= 0 && sprite_x < 5 && sprite_y >= 0 && sprite_y < 3;
    if (behind_player && sprite[sprite_y * 5 + sprite_x] != ' ')
        return (Cell){ sprite[sprite_y * 5 + sprite_x], CYAN };

    int on_map = x >= 0 && x < MAP_W && y >= 0 && y < MAP_H;
    if (on_map && map[y][x].owners) return (Cell){ map[y][x].wall, wall_color(x, y) };
    if (behind_player || (on_map && map[y][x].walkable)) return (Cell){ ' ', 0 };
    return void_cell(column, row);
}

static int camera_origin(int focus, int view_size, int map_size) {
    if (view_size >= map_size) return (map_size - view_size) / 2;
    int origin = focus - view_size / 2;
    if (origin > map_size - view_size) return map_size - view_size;
    return origin < 0 ? 0 : origin;
}

static void render(void) {
    int columns = 80, rows = 24, active_color = -1;
    terminal_size(&columns, &rows);

    const char *sprite = player_sprite();
    int left = camera_origin(player.x, columns, MAP_W);
    int top = camera_origin(player.y, rows, MAP_H);

    printf("\x1b[H");
    for (int i = 0; i < columns * rows; i++) {
        int column = i % columns, row = i / columns;
        Cell cell = screen_cell(sprite, column, row, left + column, top + row);

        if (column == 0 && row > 0) putchar('\n');
        if (cell.glyph != ' ' && cell.color != active_color)
            printf("\x1b[38;5;%dm", active_color = cell.color);
        putchar(cell.glyph);
    }
    fflush(stdout);
}

int main(void) {
    build_map();
    terminal_open();
    setvbuf(stdout, NULL, _IOFBF, 1 << 18);
    printf("\x1b[?1049h\x1b[?25l");

    for (uint64_t next_tick = clock_ms(); running;) {
        uint64_t now = clock_ms();
        int key = read_key(now < next_tick ? (int)(next_tick - now) : 0);
        int redraw = key >= 0;

        for (; key >= 0 && running; key = read_key(0)) handle_key(key);
        if (clock_ms() >= next_tick) {
            update_tick();
            redraw |= tick % FRAME_TICKS == 0;
            next_tick = clock_ms() + TICK_MS;
        }
        if (redraw) render();
    }

    printf("\x1b[0m\x1b[?25h\x1b[?1049l");
    fflush(stdout);
    terminal_close();
    return 0;
}
