#include "radio_search.h"
#include "radio_stations.h"
#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const char *json = "{\"entries\":[{\"id\":\"abcdefghijk\",\"title\":\"Song\",\"uploader\":\"Artist\"},{\"id\":\"bad\",\"title\":\"Ignore\"},{\"id\":\"abcdefghijkl\",\"title\":\"Ignore too\"}]}";
    size_t count = 0;
    RadioResult *results = radio_search_parse(json, &count);
    if (!results || count != 1 || strcmp(results[0].title, "Song - Artist") || strcmp(results[0].url, "https://www.youtube.com/watch?v=abcdefghijk")) {
        fprintf(stderr, "Search parsing failed.\n"); radio_results_free(results, count); return(1);
    }
    char *home = g_dir_make_tmp("rp-stations-test-XXXXXX", NULL);
    if (!home) { radio_results_free(results, count); return(1); }
    RadioStations stations = {0};
    int result = radio_stations_open(&stations, home);
    if (!result) { result = radio_stations_add(&stations, results[0].title, results[0].url); }
    if (!result && radio_stations_add(&stations, "Duplicate", results[0].url) == 0) { result = -1; }
    if (!result && radio_stations_add(&stations, "Invalid", "file:///etc/passwd") == 0) { result = -1; }
    radio_stations_close(&stations);
    if (!result) { result = radio_stations_open(&stations, home); }
    RadioResult *saved = NULL;
    size_t saved_count = 0;
    if (!result) { result = radio_stations_list(&stations, &saved, &saved_count); }
    if (!result && (saved_count != 1 || strcmp(saved[0].url, results[0].url))) { result = -1; }
    if (!result) { result = radio_stations_remove(&stations, results[0].url); }
    radio_results_free(saved, saved_count);
    saved = NULL; saved_count = 0;
    if (!result) { result = radio_stations_list(&stations, &saved, &saved_count); }
    if (!result && saved_count) { result = -1; }
    radio_results_free(saved, saved_count);
    radio_stations_close(&stations);
    char *path = g_build_filename(home, ".rp", "stations.db", NULL);
    char *directory = g_build_filename(home, ".rp", NULL);
    g_remove(path); g_rmdir(directory); g_rmdir(home);
    g_free(path); g_free(directory); g_free(home);
    radio_results_free(results, count);
    if (result) { fprintf(stderr, "Station storage failed.\n"); return(1); }
    puts("YouTube search parsing and station persistence passed.");
    return(0);
}
