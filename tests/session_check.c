#define _DEFAULT_SOURCE
#include <assert.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <poll.h>
#include <pty.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void run(char **args)
{
    int status = 0;
    GError *error = NULL;
    assert(g_spawn_sync(NULL, args, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL, &status, &error));
    assert(!error && g_spawn_check_wait_status(status, &error));
}

static void drain(int master, int milliseconds)
{
    gint64 end = g_get_monotonic_time() + milliseconds * 1000;
    char buffer[8192];
    while (g_get_monotonic_time() < end) {
        struct pollfd fd = {.fd = master, .events = POLLIN};
        if (poll(&fd, 1, 50) > 0 && read(master, buffer, sizeof buffer) <= 0) { break; }
    }
}

static void terminal(const char *binary, const char *db, const char *extra, int signal_number, int play)
{
    int master;
    pid_t pid = forkpty(&master, NULL, NULL, NULL);
    assert(pid >= 0);
    if (pid == 0) {
        setenv("SDL_AUDIODRIVER", "dummy", 1);
        setenv("TERM", "xterm", 1);
        if (extra) { execl(binary, binary, "app", "--db", db, extra, (char *)NULL); }
        else { execl(binary, binary, "app", "--db", db, (char *)NULL); }
        _exit(127);
    }
    drain(master, 800);
    int status;
    assert(waitpid(pid, &status, WNOHANG) == 0);
    if (play) {
        assert(write(master, " ", 1) == 1); drain(master, 500);
        assert(write(master, " ", 1) == 1); drain(master, 200);
    }
    if (signal_number) { assert(kill(pid, signal_number) == 0); }
    else {
        assert(write(master, "q", 1) == 1); drain(master, 200);
        assert(write(master, "l\r", 2) == 2);
    }
    drain(master, 600);
    int finished = 0;
    for (int i = 0; i < 100; ++i) {
        if (waitpid(pid, &status, WNOHANG) == pid) { finished = 1; break; }
        drain(master, 50);
    }
    if (!finished) { kill(pid, SIGKILL); waitpid(pid, &status, 0); }
    close(master);
    assert(finished && WIFEXITED(status) && WEXITSTATUS(status) == (signal_number ? 128 + signal_number : 0));
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    assert(setenv("SDL_AUDIODRIVER", "dummy", 1) == 0);
    char *root = g_dir_make_tmp("sjb-session-XXXXXX", NULL);
    assert(root);
    char *first = g_build_filename(root, "first track.wav", NULL);
    char *second = g_build_filename(root, "second track.wav", NULL);
    char *db = g_build_filename(root, "library.db", NULL);
    char *other = g_build_filename(root, "other.db", NULL);
    char *session = g_strconcat(db, ".session", NULL);
    char *other_session = g_strconcat(other, ".session", NULL);
    char *ffmpeg[] = {"ffmpeg", "-v", "error", "-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo", "-t", "35", "-c:a", "pcm_s16le", first, NULL};
    run(ffmpeg);
    char *copy = NULL;
    gsize size;
    assert(g_file_get_contents(first, &copy, &size, NULL));
    assert(g_file_set_contents(second, copy, size, NULL));
    g_free(copy);
    char *fixture[] = {argv[1], db, first, second, NULL};
    run(fixture);
    struct stat file_stat;
    assert(stat(session, &file_stat) == 0 && (file_stat.st_mode & 0777) == 0600);
    char *before = NULL, *after = NULL;
    assert(g_file_get_contents(session, &before, NULL, NULL));
    terminal(argv[1], db, NULL, 0, 0);
    assert(g_file_get_contents(session, &after, NULL, NULL));
    GKeyFile *a = g_key_file_new(), *b = g_key_file_new();
    assert(g_key_file_load_from_data(a, before, -1, 0, NULL) && g_key_file_load_from_data(b, after, -1, 0, NULL));
    const char *groups[] = {"session", "track0"};
    for (size_t i = 0; i < 2; ++i) {
        gsize n = 0;
        char **keys = g_key_file_get_keys(a, groups[i], &n, NULL);
        assert(keys);
        for (size_t k = 0; k < n; ++k) {
            char *v1 = g_key_file_get_value(a, groups[i], keys[k], NULL);
            char *v2 = g_key_file_get_value(b, groups[i], keys[k], NULL);
            assert(v1 && v2 && !strcmp(v1, v2));
            g_free(v1); g_free(v2);
        }
        g_strfreev(keys);
    }
    g_key_file_free(a); g_key_file_free(b); g_free(before); before = after;
    terminal(argv[1], db, NULL, SIGTERM, 0);
    assert(g_file_get_contents(session, &after, NULL, NULL) && !strcmp(before, after)); g_free(after);
    terminal(argv[1], db, "--preview", 0, 0);
    assert(g_file_get_contents(session, &after, NULL, NULL) && !strcmp(before, after)); g_free(after);
    terminal(argv[1], other, NULL, 0, 0);
    assert(g_file_get_contents(other_session, &after, NULL, NULL) && strstr(after, "count=0")); g_free(after);
    assert(g_file_get_contents(session, &after, NULL, NULL) && !strcmp(before, after)); g_free(after); g_free(before);
    terminal(argv[1], db, NULL, 0, 1);
    GKeyFile *state = g_key_file_new();
    assert(g_key_file_load_from_file(state, session, 0, NULL));
    gint64 position = g_key_file_get_int64(state, "session", "position_ms", NULL);
    assert(position > 7000 && position < 9000);
    g_key_file_free(state);
    char *quoted = g_shell_quote(root), *cleanup = g_strconcat("rm -rf -- ", quoted, NULL);
    assert(system(cleanup) == 0);
    g_free(cleanup); g_free(quoted); g_free(other_session); g_free(session); g_free(other);
    g_free(db); g_free(second); g_free(first); g_free(root);
    puts("PASS: session file, quit, signal, preview, catalog isolation and playback resume");
    return(0);
}
