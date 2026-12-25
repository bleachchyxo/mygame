#define _POSIX_C_SOURCE 200809L

#include "sound.h"
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <windows.h>
#pragma comment(lib, "winmm.lib")
#else
#include <unistd.h>
#endif

static uint32_t next_rng(uint32_t *rng) {
    uint32_t s = (rng && *rng) ? *rng : 0xA5A5A5A5u;
    s = s * 1664525u + 1013904223u;
    if (rng) *rng = s;
    return s;
}

#ifndef _WIN32
static int file_exists(const char *path) {
    return access(path, R_OK) == 0;
}

static void spawn_audio_cmd(const char *path) {
    if (!file_exists(path)) return;

    pid_t pid = fork();
    if (pid == 0) {
        /* Detach stdio so background audio never corrupts ANSI rendering. */
        freopen("/dev/null", "w", stdout);
        freopen("/dev/null", "w", stderr);
#if defined(__APPLE__)
        execlp("afplay", "afplay", path, (char *)NULL);
#else
        execlp("paplay", "paplay", path, (char *)NULL);
        execlp("aplay", "aplay", "-q", path, (char *)NULL);
#endif
        _exit(0);
    }
}
#endif

void sound_init(void) {
    /* Optional hook for future preloading; intentionally no-op for lean startup. */
}

void sound_play_random(SfxKind kind, uint32_t *rng) {
    uint32_t variant = (next_rng(rng) % 3u) + 1u; /* 1, 2, or 3 */

    char path[64];
    if (kind == SFX_STEP) {
        snprintf(path, sizeof(path), "assets/sfx/step_%u.wav", variant);
    } else {
        snprintf(path, sizeof(path), "assets/sfx/hit_%u.wav", variant);
    }

#ifdef _WIN32
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
        PlaySoundA(path, NULL, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
        return;
    }
    /* Fallback: subtle pitch-shifted console beeps if WAVs are not present. */
    DWORD freq = (kind == SFX_STEP) ? (180u + variant * 45u) : (420u + variant * 130u);
    Beep(freq, (kind == SFX_STEP) ? 25u : 45u);
#else
    if (file_exists(path)) {
        spawn_audio_cmd(path);
        return;
    }
    /* Fallback: minimal terminal bell only on hits so walking stays quiet. */
    if (kind == SFX_HIT) {
        putchar('\a');
        fflush(stdout);
    }
#endif
}

void sound_shutdown(void) {
    /* Nothing to tear down for async fire-and-forget cues. */
}
