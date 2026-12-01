#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>

static int run(const char *cwd, const char *program, const char *database,
               const char *option, const char *input, char **output)
{
    GError *error = NULL;
    GSubprocessLauncher *launcher = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDIN_PIPE |
        G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_MERGE);
    g_subprocess_launcher_set_cwd(launcher, cwd);
    g_subprocess_launcher_setenv(launcher, "HOME", cwd, TRUE);
    g_subprocess_launcher_setenv(launcher, "XDG_CACHE_HOME", cwd, TRUE);
    const char *args[] = {program, "--db", database, option, NULL};
    const char *invalid[] = {program, "--definitely-invalid", NULL};
    GSubprocess *process = g_subprocess_launcher_spawnv(launcher,
        database ? args : invalid, &error);
    assert(process && !error);
    assert(g_subprocess_communicate_utf8(process, input, NULL, output, NULL, &error));
    assert(!error && g_subprocess_get_if_exited(process));
    int status = g_subprocess_get_exit_status(process);
    g_object_unref(process);
    g_object_unref(launcher);
    return(status);
}

static void query(sqlite3 *db, const char *sql, const char *expected)
{
    sqlite3_stmt *statement = NULL;
    assert(sqlite3_prepare_v2(db, sql, -1, &statement, NULL) == SQLITE_OK);
    assert(sqlite3_step(statement) == SQLITE_ROW);
    const unsigned char *value = sqlite3_column_text(statement, 0);
    assert(value && !strcmp((const char *)value, expected));
    assert(sqlite3_step(statement) == SQLITE_DONE);
    sqlite3_finalize(statement);
}

int main(void)
{
    GError *error = NULL;
    char *root = g_dir_make_tmp("radioport-package-test-XXXXXX", &error);
    assert(root && !error);
    char *player = g_canonicalize_filename("rp", NULL);
    char *importer = g_canonicalize_filename("jukebox-add", NULL);
    char *database = g_build_filename(root, "music.db", NULL);
    char *output = NULL;
    assert(run(root, importer, database, NULL,
        "Song\nArtist\n\n\n/tmp/owned music.wav\nTest\n10\n\n\n\ny\n", &output) == 0);
    g_free(output);
    assert(run(root, importer, database, "--list", NULL, &output) == 0);
    assert(strstr(output, "Artist - Song"));
    g_free(output);
    run(root, importer, database, NULL, "Cancelled\n", &output);
    char *lower = g_ascii_strdown(output, -1);
    assert(strstr(lower, "cancel"));
    g_free(lower);
    g_free(output);
    for (int i = 0; i < 2; ++i) {
        assert(run(root, importer, database, "--migrate", NULL, &output) == 0);
        g_free(output);
    }
    sqlite3 *db = NULL;
    assert(sqlite3_open(database, &db) == SQLITE_OK);
    query(db, "SELECT title || '|' || artist || '|' || media_uri FROM songs", "Song|Artist|/tmp/owned music.wav");
    query(db, "PRAGMA integrity_check", "ok");
    sqlite3_close(db);
    assert(g_remove(database) == 0);
    assert(sqlite3_open(database, &db) == SQLITE_OK);
    assert(sqlite3_exec(db, "CREATE TABLE sentinel(value TEXT); INSERT INTO sentinel VALUES('keep me')", NULL, NULL, NULL) == SQLITE_OK);
    sqlite3_close(db);
    assert(run(root, importer, database, "--migrate", NULL, &output) != 0);
    g_free(output);
    assert(sqlite3_open(database, &db) == SQLITE_OK);
    query(db, "SELECT value FROM sentinel", "keep me");
    query(db, "PRAGMA user_version", "0");
    sqlite3_close(db);
    assert(run(root, player, NULL, NULL, NULL, &output) != 0);
    g_free(output);
    char *data = g_build_filename(root, ".rp", NULL);
    assert(!g_file_test(data, G_FILE_TEST_EXISTS));
    assert(g_remove(database) == 0);
    assert(g_rmdir(root) == 0);
    g_free(data);
    g_free(database);
    g_free(importer);
    g_free(player);
    g_free(root);
    puts("PASS: importer, migration, database safety and player option checks");
    return(0);
}
