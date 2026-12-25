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
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(hOut, &mode)) {
        SetConsoleMode(hOut, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
}
static void terminal_restore(void) {}
static void reap_audio_children(void) {}
static void sleep_ms(int ms) {
    if (ms > 0) {
        Sleep((DWORD)ms);
    }
}
static int read_key_nonblock(void) {
    if (!_kbhit()) return -1;
    return _getch();
}

#else
#include <signal.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static struct termios orig_termios;

static void reap_audio_children(void) {
    while (waitpid(-1, NULL, WNOHANG) > 0) {
    }
}

static void terminal_init(void) {
    struct sigaction sa;
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_NOCLDWAIT;
    sigaction(SIGCHLD, &sa, NULL);

    tcgetattr(STDIN_FILENO, &orig_termios);
    struct termios raw = orig_termios;
    raw.c_lflag &= ~(ECHO | ICANON);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
}
static void terminal_restore(void) {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
}
static void sleep_ms(int ms) {
    if (ms <= 0) return;
    struct timespec req = {
        .tv_sec = ms / 1000,
        .tv_nsec = (long)(ms % 1000) * 1000000L
    };
    while (nanosleep(&req, &req) == -1 && errno == EINTR) {
    }
}
static int read_key_nonblock(void) {
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(STDIN_FILENO, &rfds);
    struct timeval tv = { 0, 0 };
    if (select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv) > 0) {
        unsigned char c = 0;
        if (read(STDIN_FILENO, &c, 1) == 1) return (int)c;
    }
    return -1;
}
#endif

int main(void) {
    World world;
    world_init(&world);

    terminal_init();
    render_init();

    int dirty = 1;
    while (world.running) {
        reap_audio_children();

        int keys_read = 0;
        int moved_or_acted = 0;

        while (keys_read < 32) {
            int key = read_key_nonblock();
            if (key < 0) break;
            keys_read++;

            switch (key) {
                case 'w': case 'W': case 'k': case 'K':
                    world_move_player(&world, 0, -1);
                    moved_or_acted = 1;
                    break;
                case 's': case 'S': case 'j': case 'J':
                    world_move_player(&world, 0, 1);
                    moved_or_acted = 1;
                    break;
                case 'a': case 'A': case 'h': case 'H':
                    world_move_player(&world, -1, 0);
                    moved_or_acted = 1;
                    break;
                case 'd': case 'D': case 'l': case 'L':
                    world_move_player(&world, 1, 0);
                    moved_or_acted = 1;
                    break;
                case 'q': case 'Q':
                    world.running = 0;
                    moved_or_acted = 1;
                    break;
                default:
                    break;
            }
        }

        uint32_t prev_tick = world.tick;
        AnimType prev_anim = world.player.anim;
        int32_t prev_step = world.player.anim_step;
        int32_t prev_x = world.player.x;
        int32_t prev_y = world.player.y;

        world_tick(&world);

        if (dirty || moved_or_acted || world.tick != prev_tick ||
            world.player.anim != prev_anim || world.player.anim_step != prev_step ||
            world.player.x != prev_x || world.player.y != prev_y) {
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
