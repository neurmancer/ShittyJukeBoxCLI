#ifndef SHITTYJUKEBOX_TUI_H
#define SHITTYJUKEBOX_TUI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "terminal_handler.h"
#include "lyrics_handler.h"
#include "lyrics_worker.h"
#include "visualizer.h"

typedef enum { TUI_BUTTON, TUI_TOGGLE } TuiItemKind;

typedef struct {
    const char *label;
    TuiItemKind kind;
    bool enabled;
    bool value;
    const char *media_uri;
} TuiItem;

typedef struct {
    const char *title;
    TuiItem *items;
    size_t count;
    size_t selected; /* SIZE_MAX when no enabled item exists or shit */
    size_t top;
    bool wrap;
    bool has_active;
    size_t active;
} TuiMenu;

typedef enum { TUI_UNCHANGED, TUI_CHANGED, TUI_SELECTED, TUI_BACK, TUI_QUIT } TuiResult;

/* 
 Escape always goes back (escapes yk...).
*/
void tui_menu_init(TuiMenu *menu);

TuiResult tui_menu_handle(TuiMenu *menu, TerminalAction action);

void tui_menu_draw(TuiMenu *menu, const char *status);

typedef enum {
    PLAYER_SHUFFLE, PLAYER_PREVIOUS, PLAYER_PLAY, PLAYER_NEXT, PLAYER_REPEAT,
    PLAYER_CONTROL_COUNT    //I AM THE PLAYER
} PlayerControl;

typedef struct {
    
    const char *artist;
    const char *title;
    const char *album;
    const char *cover_status;
    const char *lyrics;
    const char *playback_status;
    
    Lyrics *timed_lyrics;
    Lyrics *backing_lyrics;
    LyricsWorker *backing_worker;
    LyricsFrame backing_frame;
    const char *backing_lyrics_error;
    size_t lyric_active;
    size_t solo_number, solo_count;
    int64_t position_ms;
    int64_t duration_ms;
    int volume_percent;
    int64_t song_id;
    unsigned long long elapsed;
    unsigned long long duration;
    
    bool duration_known;
    bool show_cover;
    bool hide_cover;
    bool loading;
    bool lyrics_visible;
    
    size_t selected;
    
    bool paused;
    bool shuffle;
    bool repeat;
    bool repeat_playlist;
    bool radio;
} TuiPlayer;

/* TUI_SELECTED demands songs other controls fucks with the local UI state.
 * The caller connects those changes to an audio backend when available
 */

TuiResult tui_player_handle(TuiPlayer *player, TerminalAction action);

void tui_player_draw(const TuiPlayer *player, const char *status);

typedef enum {
    SCREEN_HOME, SCREEN_GENRES, SCREEN_SETTINGS,
    SCREEN_PLAYER, SCREEN_LYRICS, SCREEN_VISUALIZER, SCREEN_SONGS,
    SCREEN_COUNT
} TuiScreen;

typedef enum { OVERLAY_NONE, OVERLAY_QUEUE, OVERLAY_TYPEWRITER, OVERLAY_PLAYLISTS } TuiOverlay;
struct Playlists;
typedef enum { TYPEWRITER_NORMAL, TYPEWRITER_RGB, TYPEWRITER_BOLD, TYPEWRITER_MODE_COUNT } TypewriterMode;

typedef struct {
    TuiScreen screen;
    TuiScreen playback_view;
    TuiOverlay overlay;
    TuiScreen history[16];
    size_t history_count;
    /* Caller-owned models outlive this state. screen changes doesn't affect that (effect?affect? which is the correct one ) */
    TuiMenu *menus[SCREEN_COUNT];
    TuiMenu *queue;
    struct Playlists *playlists;
    int64_t playlist_playing_id;
    TuiPlayer *player;
    Spectrum *spectrum;
    size_t lyrics_top;
    bool lyrics_browsing;
    TypewriterMode typewriter_mode;
    size_t typewriter_color;
    size_t typewriter_selected;
    bool karaoke;
    const char *status;
    const char *search_query;
    bool search_active;
    bool search_editing;
    bool quit_requested;
    size_t quit_selected;
} TuiState;

void tui_state_init(TuiState *state, TuiScreen initial);
void tui_state_switch(TuiState *state, TuiScreen screen);
void tui_state_draw(TuiState *state);
void tui_quit_request(TuiState *state);

TuiResult tui_state_handle(TuiState *state, TerminalAction action);

#endif
