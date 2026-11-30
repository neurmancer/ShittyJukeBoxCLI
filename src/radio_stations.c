#include "radio_stations.h"
#include <glib.h>
#include <glib/gstdio.h>
#include <sqlite3.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#define STATIONS_ID 1380995923

static int failure(RadioStations *stations)
{
    snprintf(stations->error, sizeof stations->error, "%s", stations->db ? sqlite3_errmsg(stations->db) : "Station storage is unavailable.");
    return(-1);
}

int radio_stations_open(RadioStations *stations, const char *home)
{
    if (!home || !g_path_is_absolute(home)) { snprintf(stations->error, sizeof stations->error, "Cannot find a home directory for stations."); return(-1); }
    char *directory = g_build_filename(home, ".rp", NULL);
    if (g_mkdir_with_parents(directory, 0700) < 0) {
        snprintf(stations->error, sizeof stations->error, "Cannot create station directory: %s", g_strerror(errno));
        g_free(directory); return(-1);
    }
    char *path = g_build_filename(directory, "stations.db", NULL);
    g_free(directory);
    int result = sqlite3_open_v2(path, &stations->db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
    g_free(path);
    if (result != SQLITE_OK) { return(failure(stations)); }
    sqlite3_busy_timeout(stations->db, 3000);
    sqlite3_stmt *statement = NULL;
    int app = 0, version = 0, tables = 0;
    const char *checks[] = {"PRAGMA application_id", "PRAGMA user_version", "SELECT count(*) FROM sqlite_master WHERE name NOT LIKE 'sqlite_%'"};
    int *values[] = {&app, &version, &tables};
    for (size_t i = 0; i < G_N_ELEMENTS(checks); ++i) {
        result = sqlite3_prepare_v2(stations->db, checks[i], -1, &statement, NULL);
        if (result == SQLITE_OK) { result = sqlite3_step(statement); }
        if (result == SQLITE_ROW) { *values[i] = sqlite3_column_int(statement, 0); }
        sqlite3_finalize(statement); statement = NULL;
        if (result != SQLITE_ROW) { return(failure(stations)); }
    }
    if (!((!app && !version && !tables) || (app == STATIONS_ID && version == 1))) {
        snprintf(stations->error, sizeof stations->error, "Unrecognized stations.db; left unchanged."); return(-1);
    }
    if (!version && sqlite3_exec(stations->db, "BEGIN IMMEDIATE;"
        "CREATE TABLE stations(id INTEGER PRIMARY KEY, name TEXT NOT NULL CHECK(length(trim(name))>0), url TEXT NOT NULL UNIQUE);"
        "PRAGMA application_id=1380995923; PRAGMA user_version=1; COMMIT;", NULL, NULL, NULL) != SQLITE_OK) {
        failure(stations); sqlite3_exec(stations->db, "ROLLBACK", NULL, NULL, NULL); return(-1);
    }
    return(0);
}

int radio_stations_add(RadioStations *stations, const char *name, const char *url)
{
    GUri *uri = url ? g_uri_parse(url, G_URI_FLAGS_NONE, NULL) : NULL;
    const char *scheme = uri ? g_uri_get_scheme(uri) : NULL;
    int valid = name && *name && g_utf8_validate(name, -1, NULL) && strlen(name) <= 255 && uri &&
        scheme && (!g_ascii_strcasecmp(scheme, "http") || !g_ascii_strcasecmp(scheme, "https")) &&
        (g_str_has_prefix(url, "http://") || g_str_has_prefix(url, "https://")) &&
        g_uri_get_host(uri) && *g_uri_get_host(uri) && !g_uri_get_userinfo(uri) && strlen(url) <= 2048;
    if (uri) { g_uri_unref(uri); }
    if (!valid) { snprintf(stations->error, sizeof stations->error, "Enter a name and a valid HTTP(S) URL."); return(-1); }
    if (!stations->db) { return(failure(stations)); }
    sqlite3_stmt *statement = NULL;
    int result = sqlite3_prepare_v2(stations->db, "INSERT INTO stations(name,url) VALUES(trim(?1),?2)", -1, &statement, NULL);
    if (result == SQLITE_OK) { result = sqlite3_bind_text(statement, 1, name, -1, SQLITE_TRANSIENT); }
    if (result == SQLITE_OK) { result = sqlite3_bind_text(statement, 2, url, -1, SQLITE_TRANSIENT); }
    if (result == SQLITE_OK) { result = sqlite3_step(statement); }
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE) {
        if (result == SQLITE_CONSTRAINT) { snprintf(stations->error, sizeof stations->error, "Station already saved or name is empty."); return(-1); }
        return(failure(stations));
    }
    return(0);
}

int radio_stations_remove(RadioStations *stations, const char *url)
{
    if (!stations->db) { return(failure(stations)); }
    sqlite3_stmt *statement = NULL;
    int result = sqlite3_prepare_v2(stations->db, "DELETE FROM stations WHERE url=?1", -1, &statement, NULL);
    if (result == SQLITE_OK) { result = sqlite3_bind_text(statement, 1, url, -1, SQLITE_TRANSIENT); }
    if (result == SQLITE_OK) { result = sqlite3_step(statement); }
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE) { return(failure(stations)); }
    return(0);
}

int radio_stations_list(RadioStations *stations, RadioResult **results, size_t *count)
{
    *results = NULL; *count = 0;
    if (!stations->db) { return(failure(stations)); }
    sqlite3_stmt *statement = NULL;
    int result = sqlite3_prepare_v2(stations->db, "SELECT name,url FROM stations ORDER BY name COLLATE NOCASE,id", -1, &statement, NULL);
    if (result != SQLITE_OK) { return(failure(stations)); }
    GArray *items = g_array_new(FALSE, FALSE, sizeof(RadioResult));
    while ((result = sqlite3_step(statement)) == SQLITE_ROW) {
        const char *name = (const char *)sqlite3_column_text(statement, 0), *url = (const char *)sqlite3_column_text(statement, 1);
        if (!name || !url) { continue; }
        RadioResult item = {.title = g_strdup(name), .url = g_strdup(url)};
        g_array_append_val(items, item);
    }
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE) {
        size_t failed_count = items->len;
        radio_results_free((RadioResult *)g_array_free(items, FALSE), failed_count);
        return(failure(stations));
    }
    *count = items->len;
    *results = (RadioResult *)g_array_free(items, FALSE);
    return(0);
}

void radio_stations_close(RadioStations *stations)
{
    if (stations->db) { sqlite3_close(stations->db); stations->db = NULL; }
}
