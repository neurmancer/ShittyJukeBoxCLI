#define _POSIX_C_SOURCE 200809L
#include "audio_handler.h"
#include <SDL.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void put16(FILE *file, unsigned value)
{
    fputc(value & 255, file);
    fputc((value >> 8) & 255, file);
}

static void put32(FILE *file, unsigned value)
{
    put16(file, value & 65535);
    put16(file, value >> 16);
}

static void wave(const char *path, unsigned seconds)
{
    FILE *file = fopen(path, "wb");
    assert(file);
    unsigned bytes = seconds * 48000 * 4;
    fwrite("RIFF", 1, 4, file); put32(file, bytes + 36);
    fwrite("WAVEfmt ", 1, 8, file); put32(file, 16);
    put16(file, 1); put16(file, 2); put32(file, 48000);
    put32(file, 192000); put16(file, 4); put16(file, 16);
    fwrite("data", 1, 4, file); put32(file, bytes);
    char zeros[4096] = {0};
    while (bytes) {
        unsigned size = bytes < sizeof zeros ? bytes : sizeof zeros;
        assert(fwrite(zeros, 1, size, file) == size);
        bytes -= size;
    }
    assert(fclose(file) == 0);
}

static AudioStatus wait_state(AudioPlayer *player, AudioState state, int64_t position, int seek)
{
    AudioStatus status = {0};
    for (int i = 0; i < 800; ++i) {
        status = audio_status(player);
        if (status.state == state && (position < 0 || status.position_ms >= position) &&
            (!seek || status.seek_serial > 0)) {
            return(status);
        }
        SDL_Delay(10);
    }
    fprintf(stderr, "Timed out: state=%d position=%lld seek=%llu error=%s\n", status.state,
        (long long)status.position_ms, (unsigned long long)status.seek_serial, status.error);
    abort();
}

int main(void)
{
    char directory[] = "/tmp/rp-audio-test-XXXXXX";
    assert(mkdtemp(directory));
    char long_path[256], short_path[256], missing[256];
    snprintf(long_path, sizeof long_path, "%s/long.wav", directory);
    snprintf(short_path, sizeof short_path, "%s/short.wav", directory);
    snprintf(missing, sizeof missing, "%s/missing.wav", directory);
    wave(long_path, 12);
    wave(short_path, 1);
    assert(setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
    char error[256];
    AudioPlayer *player = audio_create(error, sizeof error);
    assert(player);
    assert(audio_play(player, 1, long_path) == 0);
    AudioStatus status = wait_state(player, AUDIO_PLAYING, -1, 0);
    assert(status.seekable && status.duration_ms >= 11000);
    audio_pause(player, true);
    wait_state(player, AUDIO_PAUSED, -1, 0);
    assert(audio_seek(player, 5000));
    status = wait_state(player, AUDIO_PAUSED, 5000, 1);
    assert(status.position_ms == 5000);
    audio_pause(player, false);
    wait_state(player, AUDIO_PLAYING, 5001, 0);
    audio_stop(player);
    wait_state(player, AUDIO_IDLE, -1, 0);
    assert(audio_play(player, 1, missing) == 0);
    wait_state(player, AUDIO_FAILED, -1, 0);
    assert(audio_play(player, 1, short_path) == 0);
    wait_state(player, AUDIO_FINISHED, -1, 0);
    audio_destroy(player);
    assert(unlink(long_path) == 0 && unlink(short_path) == 0 && rmdir(directory) == 0);
    puts("PASS: playback, pause, seek, resume, stop, failure, recovery and end of track");
    return(0);
}
