#define _POSIX_C_SOURCE 200809L
#include "audio_handler.h"
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void)
{
    char error[256];
    AudioPlayer *player = audio_create(error, sizeof error);
    if (!player) { fprintf(stderr, "%s\n", error); return(1); }
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stdin, NULL, _IONBF, 0);
    char command[2048];
    for (;;) {
        struct pollfd input = {.fd = 0, .events = POLLIN};
        if (poll(&input, 1, 20) > 0) {
            if (!fgets(command, sizeof command, stdin) || command[0] == 'q') { break; }
            command[strcspn(command, "\n")] = '\0';
            if (command[0] == 'p') { audio_play(player, 1, command + 2); }
            if (command[0] == 'r') { audio_play_at(player, 2, command + 2, 5000, true); }
            if (command[0] == 'n') { audio_preload(player, command + 2); }
            if (command[0] == 's') { printf("seek %d\n", audio_seek(player, strtoll(command + 2, NULL, 10))); }
            if (command[0] == 'a') { audio_pause(player, true); }
            if (command[0] == 'u') { audio_pause(player, false); }
            if (command[0] == 'x') { audio_stop(player); }
        }
        AudioStatus status = audio_status(player);
        printf("status %d %lld %llu %lld %lld %d\n", status.state, (long long)status.position_ms,
            (unsigned long long)status.seek_serial, (long long)status.song_id, (long long)status.duration_ms, status.seekable);
        if (status.state == AUDIO_FAILED) { printf("error %s\n", status.error); }
    }
    audio_destroy(player);
    return(0);
}
