#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <gio/gio.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

static void line(int fd, const char *expected)
{
    char buffer[512];
    size_t used = 0;
    while (used + 1 < sizeof buffer) {
        struct pollfd input = {.fd = fd, .events = POLLIN};
        assert(poll(&input, 1, 5000) > 0);
        assert(read(fd, buffer + used, 1) == 1);
        if (buffer[used++] == '\n') { break; }
    }
    buffer[used] = '\0';
    assert(strstr(buffer, expected) == buffer);
}

static char *call(const char *method, const char *a, const char *b, const char *c)
{
    char *args[] = {"gdbus", "call", "--session", "--dest", "org.mpris.MediaPlayer2.Radioport",
        "--object-path", "/org/mpris/MediaPlayer2", "--method", (char *)method,
        (char *)a, (char *)b, (char *)c, NULL};
    char *out = NULL, *err = NULL;
    int status = 0;
    GError *error = NULL;
    assert(g_spawn_sync(NULL, args, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, &out, &err, &status, &error));
    assert(!error && g_spawn_check_wait_status(status, &error));
    g_free(err);
    return(out);
}

static void property(const char *name, const char *expected)
{
    char *out = call("org.freedesktop.DBus.Properties.Get", "org.mpris.MediaPlayer2.Player", name, NULL);
    assert(strstr(out, expected));
    g_free(out);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    char *args[] = {argv[1], NULL};
    GPid pid;
    int output = -1;
    GError *error = NULL;
    assert(g_spawn_async_with_pipes(NULL, args, NULL, G_SPAWN_DO_NOT_REAP_CHILD,
        NULL, NULL, &pid, NULL, &output, NULL, &error));
    assert(!error);
    line(output, "ready");
    property("PlaybackStatus", "Playing");
    char *out = call("org.mpris.MediaPlayer2.Player.Pause", NULL, NULL, NULL);
    g_free(out); line(output, "command 1 "); property("PlaybackStatus", "Paused");
    out = call("org.mpris.MediaPlayer2.Player.Play", NULL, NULL, NULL);
    g_free(out); line(output, "command 0 "); property("PlaybackStatus", "Playing");
    out = call("org.freedesktop.DBus.Properties.Set", "org.mpris.MediaPlayer2.Player", "Volume", "<0.25>");
    g_free(out); line(output, "command 7 25"); property("Volume", "0.25");
    out = call("org.mpris.MediaPlayer2.Quit", NULL, NULL, NULL);
    g_free(out); line(output, "command 11 ");
    int status = 0;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    close(output); g_spawn_close_pid(pid);
    puts("PASS: MPRIS registration, playback status, pause/play, volume and quit");
    return(0);
}
