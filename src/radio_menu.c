#include "radio.h"
#include "radio_search.h"
#include "radio_stations.h"
#include "audio_handler.h"
#include "terminal_handler.h"
#include "TUI.h"
#include <glib.h>
#include <stdio.h>
#include <string.h>

typedef enum { RADIO_HOME, RADIO_SEARCH_INPUT, RADIO_SEARCH_WAIT, RADIO_RESULTS, RADIO_SAVED,
               RADIO_ADD_NAME, RADIO_ADD_URL, RADIO_DELETE } RadioMode;

static void input_edit(char *input, size_t capacity, TerminalAction action)
{
    size_t size = strlen(input);
    if (action == TERM_CLEAR_TEXT) { input[0] = '\0'; }
    else if (action == TERM_ERASE && size) {
        --size;
        while (size && ((unsigned char)input[size] & 0xc0) == 0x80) { --size; }
        input[size] = '\0';
    }
    else if (action == TERM_TEXT) {
        const char *text = terminal_text();
        size_t length = strlen(text);
        if (size + length < capacity) { memcpy(input + size, text, length + 1); }
    }
}

static void items_set(TuiMenu *menu, RadioResult *results, size_t count, const char *title)
{
    g_free(menu->items);
    menu->items = g_new0(TuiItem, count);
    menu->count = count;
    menu->title = title;
    menu->wrap = true;
    for (size_t i = 0; i < count; ++i) { menu->items[i] = (TuiItem){.label = results[i].title, .kind = TUI_BUTTON, .enabled = true}; }
    tui_menu_init(menu);
}

static int load_stations(RadioStations *storage, RadioResult **saved, size_t *count, TuiMenu *menu)
{
    RadioResult *items = NULL;
    size_t length = 0;
    if (radio_stations_list(storage, &items, &length) < 0) { return(-1); }
    radio_results_free(*saved, *count);
    *saved = items; *count = length;
    items_set(menu, items, length, "Saved stations");
    return(0);
}

static int play(AudioPlayer *library_audio, const RadioResult *item, AudioStatus *previous, bool *played)
{
    if (library_audio) {
        if (!*played) { *previous = audio_status(library_audio); }
        *played = true;
        audio_pause(library_audio, true);
    }
    terminal_restore();
    int result = library_audio ? radio_run_shared(item->url, item->title, library_audio) : radio_run_named(item->url, item->title);
    if (result >= 128) { return(result); }
    if (terminal_init() < 0) { return(-1); }
    return(result);
}

int radio_menu(AudioPlayer *library_audio, AudioStatus *previous, bool *played)
{
    TuiItem home_items[] = {{"Search YouTube", TUI_BUTTON, true, false, NULL},
                            {"Saved stations", TUI_BUTTON, true, false, NULL},
                            {"Add station", TUI_BUTTON, true, false, NULL},
                            {"Back", TUI_BUTTON, true, false, NULL}};
    TuiMenu home = {.title = "Radio", .items = home_items, .count = G_N_ELEMENTS(home_items), .wrap = true};
    TuiMenu list = {0}, entry = {.title = "Radio", .wrap = false};
    tui_menu_init(&home); tui_menu_init(&entry);
    RadioMode mode = RADIO_HOME;
    RadioSearch *search = NULL;
    RadioResult *results = NULL, *saved = NULL;
    size_t result_count = 0, saved_count = 0;
    RadioStations stations = {0};
    bool storage_ready = radio_stations_open(&stations, g_get_home_dir()) == 0;
    char notice[2300] = "Select a radio option.";
    char input[2049] = "", name[256] = "";
    if (!storage_ready) { snprintf(notice, sizeof notice, "%s", stations.error); }
    int outcome = 0;
    bool redraw = true;
    for (;;) {
        if (search) {
            RadioResult *found = NULL;
            size_t count = 0;
            char *error = NULL;
            if (radio_search_take(search, &found, &count, &error)) {
                radio_search_free(search); search = NULL;
                radio_results_free(results, result_count);
                results = found; result_count = count;
                items_set(&list, results, result_count, "YouTube results");
                snprintf(notice, sizeof notice, "%s", error ? error : "Enter: play  s: save station  Esc: back");
                g_free(error);
                mode = RADIO_RESULTS; redraw = true;
            }
        }
        if (redraw) {
            bool editing = mode == RADIO_SEARCH_INPUT || mode == RADIO_ADD_NAME || mode == RADIO_ADD_URL;
            if (editing) {
                entry.title = mode == RADIO_SEARCH_INPUT ? "Search YouTube: type a title, then Enter" :
                              mode == RADIO_ADD_NAME ? "Station name: type a name, then Enter" : "Station URL: type a link, then Enter";
                snprintf(notice, sizeof notice, "%s", input);
            }
            terminal_frame_begin();
            tui_menu_draw(mode == RADIO_HOME ? &home : mode == RADIO_RESULTS || mode == RADIO_SAVED || mode == RADIO_DELETE ? &list : &entry, notice);
            terminal_frame_end();
            redraw = false;
        }
        bool editing = mode == RADIO_SEARCH_INPUT || mode == RADIO_ADD_NAME || mode == RADIO_ADD_URL;
        terminal_text_mode(editing);
        TerminalAction action = terminal_read(100);
        if (terminal_signal()) { outcome = 128 + terminal_signal(); break; }
        if (action == TERM_EOF) { break; }
        if (action == TERM_ERROR) { outcome = -1; break; }
        if (action == TERM_NONE) { continue; }
        redraw = true;
        if (action == TERM_RESIZE) { continue; }
        if (editing) {
            if (action == TERM_BACK) { mode = RADIO_HOME; input[0] = '\0'; snprintf(notice, sizeof notice, "Select a radio option."); continue; }
            if (action != TERM_ACTIVATE) { input_edit(input, sizeof input, action); continue; }
            g_strstrip(input);
            if (!*input || !g_utf8_validate(input, -1, NULL)) { continue; }
            if (mode == RADIO_SEARCH_INPUT) {
                search = radio_search_start(input);
                if (!search) { snprintf(notice, sizeof notice, "Cannot start search."); mode = RADIO_HOME; }
                else { mode = RADIO_SEARCH_WAIT; entry.title = "Searching YouTube"; snprintf(notice, sizeof notice, "Searching... Esc: cancel"); }
            }
            else if (mode == RADIO_ADD_NAME) {
                if (strlen(input) >= sizeof name) { continue; }
                g_strlcpy(name, input, sizeof name); mode = RADIO_ADD_URL; input[0] = '\0';
            }
            else {
                if (!storage_ready || radio_stations_add(&stations, name, input) < 0) {
                    snprintf(notice, sizeof notice, "%s", stations.error); mode = RADIO_HOME;
                }
                else { snprintf(notice, sizeof notice, "Station saved."); mode = RADIO_HOME; }
            }
            continue;
        }
        if (mode == RADIO_SEARCH_WAIT) {
            if (action == TERM_BACK || action == TERM_QUIT || action == TERM_END) {
                radio_search_free(search); search = NULL; mode = RADIO_HOME; snprintf(notice, sizeof notice, "Search cancelled.");
            }
            continue;
        }
        if (mode == RADIO_DELETE) {
            if (action == TERM_ACTIVATE || action == TERM_SPACE) {
                if (list.selected < saved_count && radio_stations_remove(&stations, saved[list.selected].url) == 0 &&
                    load_stations(&stations, &saved, &saved_count, &list) == 0) { snprintf(notice, sizeof notice, "Station removed."); }
                else { snprintf(notice, sizeof notice, "%s", stations.error); }
            }
            else { snprintf(notice, sizeof notice, "Enter: play  x: remove  Esc: back"); }
            mode = RADIO_SAVED;
            continue;
        }
        if (action == TERM_BACK || action == TERM_QUIT || action == TERM_END) {
            if (mode == RADIO_HOME || action == TERM_END) { break; }
            mode = RADIO_HOME; snprintf(notice, sizeof notice, "Select a radio option."); continue;
        }
        TuiMenu *current = mode == RADIO_HOME ? &home : &list;
        if (mode == RADIO_RESULTS && action == TERM_SETTINGS && list.selected < result_count) {
            glong length = g_utf8_strlen(results[list.selected].title, -1);
            char *short_name = g_utf8_substring(results[list.selected].title, 0, length < 60 ? length : 60);
            if (!storage_ready || radio_stations_add(&stations, short_name, results[list.selected].url) < 0) { snprintf(notice, sizeof notice, "%s", stations.error); }
            else { snprintf(notice, sizeof notice, "Saved as a station."); }
            g_free(short_name);
            continue;
        }
        if (mode == RADIO_SAVED && action == TERM_REMOVE && list.selected < saved_count) {
            mode = RADIO_DELETE; snprintf(notice, sizeof notice, "Remove this station? Enter: remove  Esc: cancel"); continue;
        }
        if (action == TERM_SPACE) { action = TERM_ACTIVATE; }
        TuiResult change = tui_menu_handle(current, action);
        if (change != TUI_SELECTED) { continue; }
        if (mode == RADIO_HOME) {
            if (home.selected == 0) { mode = RADIO_SEARCH_INPUT; input[0] = '\0'; }
            else if (home.selected == 1) {
                if (storage_ready && load_stations(&stations, &saved, &saved_count, &list) == 0) { mode = RADIO_SAVED; snprintf(notice, sizeof notice, "Enter: play  x: remove  Esc: back"); }
                else { snprintf(notice, sizeof notice, "%s", stations.error); }
            }
            else if (home.selected == 2) { if (storage_ready) { mode = RADIO_ADD_NAME; input[0] = '\0'; } else { snprintf(notice, sizeof notice, "%s", stations.error); } }
            else { break; }
        }
        else {
            RadioResult *item = mode == RADIO_RESULTS && list.selected < result_count ? &results[list.selected] :
                                mode == RADIO_SAVED && list.selected < saved_count ? &saved[list.selected] : NULL;
            if (item) {
                int result = play(library_audio, item, previous, played);
                if (result < 0 || result >= 128) { outcome = result; break; }
                snprintf(notice, sizeof notice, result ? "Could not play this stream." : "Enter: play  %s  Esc: back", mode == RADIO_RESULTS ? "s: save station" : "x: remove");
            }
        }
    }
    terminal_text_mode(false);
    radio_search_free(search);
    g_free(list.items);
    radio_results_free(results, result_count);
    radio_results_free(saved, saved_count);
    radio_stations_close(&stations);
    return(outcome);
}
