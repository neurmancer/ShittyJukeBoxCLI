#define _POSIX_C_SOURCE 200809L
#include "mpris.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef struct { MprisState state; int quit; } Fixture;
static MprisState read_state(void *opaque) { return ((Fixture *)opaque)->state; }
static bool control(void *opaque, MprisCommand action, int64_t value, const char *text)
{
    Fixture *fixture = opaque;
    printf("command %d %lld %s\n", action, (long long)value, text ? text : "");
    fflush(stdout);
    if (action == MPRIS_QUIT) fixture->quit = 1;
    if (action == MPRIS_PAUSE) fixture->state.audio.pause_requested = true;
    if (action == MPRIS_PLAY) fixture->state.audio.pause_requested = false;
    if (action == MPRIS_VOLUME) fixture->state.audio.volume_percent = (int)value;
    return true;
}
int main(void)
{
    Fixture fixture = {0};
    fixture.state.audio.state = AUDIO_PLAYING;
    fixture.state.audio.volume_percent = 50;
    fixture.state.can_play = true;
    char error[256];
    Mpris *mpris = mpris_create(read_state, control, &fixture, error, sizeof error);
    if (!mpris) { fprintf(stderr, "%s\n", error); return 1; }
    puts("ready"); fflush(stdout);
    struct timespec delay = {0, 10000000};
    while (!fixture.quit) { mpris_poll(mpris); nanosleep(&delay, NULL); }
    mpris_destroy(mpris);
    return fixture.quit ? 0 : 1;
}
