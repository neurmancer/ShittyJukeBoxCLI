#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>

static void spawn(const char *cwd, const char *home, const char *const *args, int success, const char *message)
{
    GError *error = NULL;
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE);
    g_subprocess_launcher_set_cwd(launcher, cwd);
    g_subprocess_launcher_setenv(launcher, "HOME", home, TRUE);
    GSubprocess *process = g_subprocess_launcher_spawnv(launcher, args, &error);
    assert(process && !error);
    char *out = NULL, *err = NULL;
    assert(g_subprocess_communicate_utf8(process, NULL, NULL, &out, &err, &error));
    assert(!error && g_subprocess_get_if_exited(process));
    assert((g_subprocess_get_exit_status(process) == 0) == success);
    if (message) { assert(strstr(err, message)); }
    g_free(out); g_free(err);
    g_object_unref(process); g_object_unref(launcher);
}

static char *database_path(const char *home)
{
    char *libraries = g_build_filename(home, ".rp", "libraries", NULL);
    GDir *dir = g_dir_open(libraries, 0, NULL);
    assert(dir);
    const char *entry = g_dir_read_name(dir);
    assert(entry);
    char *path = g_build_filename(libraries, entry, "jukebox.db", NULL);
    assert(!g_dir_read_name(dir));
    g_dir_close(dir);
    g_free(libraries);
    return(path);
}

static int inspect(const char *path, const char *song, int expected_count)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *statement = NULL;
    assert(sqlite3_open(path, &db) == SQLITE_OK);
    assert(sqlite3_prepare_v2(db, "SELECT id,title,media_uri FROM songs", -1, &statement, NULL) == SQLITE_OK);
    int id = -1;
    int result = sqlite3_step(statement);
    if (expected_count) {
        assert(result == SQLITE_ROW);
        id = sqlite3_column_int(statement, 0);
        assert(!strcmp((const char *)sqlite3_column_text(statement, 1), "Sample"));
        assert(!strcmp((const char *)sqlite3_column_text(statement, 2), song));
        assert(sqlite3_step(statement) == SQLITE_DONE);
    } else { assert(result == SQLITE_DONE); }
    sqlite3_finalize(statement);
    assert(sqlite3_prepare_v2(db, "PRAGMA integrity_check", -1, &statement, NULL) == SQLITE_OK);
    assert(sqlite3_step(statement) == SQLITE_ROW && !strcmp((const char *)sqlite3_column_text(statement, 0), "ok"));
    sqlite3_finalize(statement);
    if (expected_count) {
        assert(sqlite3_prepare_v2(db, "SELECT name FROM genres", -1, &statement, NULL) == SQLITE_OK);
        assert(sqlite3_step(statement) == SQLITE_ROW && !strcmp((const char *)sqlite3_column_text(statement, 0), "Jazz"));
        assert(sqlite3_step(statement) == SQLITE_DONE);
        sqlite3_finalize(statement);
    }
    sqlite3_close(db);
    return(id);
}

int main(void)
{
    GError *error = NULL;
    char *root = g_dir_make_tmp("rp-offline-test-XXXXXX", &error);
    assert(root && !error);
    char *home = g_build_filename(root, "home", NULL);
    char *genre = g_build_filename(root, "music library", "Jazz", NULL);
    char *music = g_path_get_dirname(genre);
    char *song = g_build_filename(genre, "First song.mp3", NULL);
    char *broken = g_build_filename(genre, "broken.mp3", NULL);
    char *hidden = g_build_filename(music, ".hidden.mp3", NULL);
    char *missing = g_build_filename(root, "missing.lrc", NULL);
    char *player = g_canonicalize_filename("rp", NULL);
    assert(g_mkdir_with_parents(home, 0700) == 0 && g_mkdir_with_parents(genre, 0700) == 0);
    const char *ffmpeg[] = {"ffmpeg", "-v", "error", "-f", "lavfi", "-i", "sine=frequency=440:duration=1", "-metadata", "title=Sample", song, NULL};
    spawn(root, home, ffmpeg, 1, NULL);
    assert(g_file_set_contents(broken, "not an mp3", -1, NULL));
    char *contents = NULL;
    gsize length = 0;
    assert(g_file_get_contents(song, &contents, &length, NULL));
    assert(g_file_set_contents(hidden, contents, length, NULL));
    g_free(contents);
    const char *scan[] = {player, "--path", music, "--import-lrc", "1", missing, NULL};
    spawn(root, home, scan, 0, "LRC:");
    char *database = database_path(home);
    int id = inspect(database, song, 1);
    spawn(root, home, scan, 0, "LRC:");
    char *again = database_path(home);
    assert(!strcmp(database, again) && inspect(again, song, 1) == id);
    assert(g_remove(song) == 0);
    spawn(root, home, scan, 0, "LRC:");
    inspect(database, song, 0);
    char *local_db = g_build_filename(root, "jukebox.db", NULL);
    assert(!g_file_test(local_db, G_FILE_TEST_EXISTS));
    char *quoted = g_shell_quote(root);
    char *cleanup = g_strconcat("rm -rf -- ", quoted, NULL);
    assert(system(cleanup) == 0);
    g_free(cleanup); g_free(quoted); g_free(local_db); g_free(again); g_free(database);
    g_free(player); g_free(missing); g_free(hidden); g_free(broken); g_free(song);
    g_free(music); g_free(genre); g_free(home); g_free(root);
    puts("PASS: offline scan, genre, hidden/invalid files, stable rescan and removal");
    return(0);
}
