#define _POSIX_C_SOURCE 200809L

#include "sound.h"
#include "world.h"
#include <errno.h>
#include <stdio.h>

void render_init(void);
void render_cleanup(void);
void render_world(const World *w);

#ifdef _WIN32
#include <conio.h>
#include <windows.h>

static void terminal_init(void) {
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(output, &mode)) SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}
static void terminal_restore(void) {}
static void sleep_ms(int ms) { Sleep((DWORD)ms); }
static int read_key_nonblock(void) { return _kbhit() ? _getch() : -1; }

#else
#include <signal.h>
#include <sys/select.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static struct termios orig_termios;

static void terminal_init(void) {
    struct sigaction action = { .sa_handler = SIG_IGN, .sa_flags = SA_NOCLDWAIT };
    sigemptyset(&action.sa_mask);
    sigaction(SIGCHLD, &action, NULL);

    tcgetattr(STDIN_FILENO, &orig_termios);
    struct termios raw = orig_termios;
    raw.c_lflag &= ~(ECHO | ICANON | ISIG);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
}
static void terminal_restore(void) {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
}
static void sleep_ms(int ms) {
    struct timespec delay = { .tv_sec = ms / 1000, .tv_nsec = (ms % 1000) * 1000000L };
    while (nanosleep(&delay, &delay) == -1 && errno == EINTR) {}
}
static int read_key_nonblock(void) {
    fd_set inputs;
    FD_ZERO(&inputs);
    FD_SET(STDIN_FILENO, &inputs);
    struct timeval timeout = { 0, 0 };
    if (select(STDIN_FILENO + 1, &inputs, NULL, NULL, &timeout) <= 0) return -1;
    unsigned char key = 0;
    return read(STDIN_FILENO, &key, 1) == 1 ? key : -1;
}
#endif

static void handle_key(World *world, int key) {
    switch (key) {
        case 'h': world_move_player(world, -1, 0); break;
        case 'j': world_move_player(world, 0, 1); break;
        case 'k': world_move_player(world, 0, -1); break;
        case 'l': world_move_player(world, 1, 0); break;
        case 'q': case 3: world->running = 0; break;
    }
}

int main(void) {
    World world;
    world_init(&world);
    terminal_init();
    render_init();

    int dirty = 1;
    while (world.running) {
        for (int i = 0; i < 32; i++) {
            int key = read_key_nonblock();
            if (key < 0) break;
            handle_key(&world, key);
            dirty = 1;
        }

        Player before = world.player;
        world_tick(&world);

        if (dirty || world.tick % 4 == 0 || before.anim != world.player.anim ||
            before.anim_step != world.player.anim_step ||
            before.is_walking != world.player.is_walking) {
            render_world(&world);
            dirty = 0;
        }
        sleep_ms(65);
    }

    render_cleanup();
    terminal_restore();
    sound_shutdown();
    return 0;
}
