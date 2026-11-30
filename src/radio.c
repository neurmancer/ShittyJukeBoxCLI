#include "radio.h"
#include "audio_handler.h"
#include "terminal_handler.h"
#include "youtube.h"
#include "radio_captions.h"
#include "TUI.h"
#include <glib.h>
#include <libavutil/error.h>
#include <stdio.h>
#include <string.h>

static int web_url(const char *url)
{
    return(g_str_has_prefix(url, "http://") || g_str_has_prefix(url, "https://"));
}

static int youtube_url(const char *url)
{
    GUri *parsed = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
    if (!parsed) { return(0); }
    const char *host = g_uri_get_host(parsed);
    char *lower = host ? g_ascii_strdown(host, -1) : NULL;
    int youtube = lower && (!strcmp(lower, "youtube.com") ||
        g_str_has_suffix(lower, ".youtube.com") || !strcmp(lower, "youtu.be") ||
        !strcmp(lower, "youtube-nocookie.com") || g_str_has_suffix(lower, ".youtube-nocookie.com"));
    g_free(lower);
    g_uri_unref(parsed);
    return(youtube);
}

static char *youtube_fallback(const char *url)
{
    fprintf(stderr, "Radio: native extraction unavailable; trying yt-dlp.\n");
    gchar *output = NULL, *errors = NULL;
    gint status = 0;
    GError *error = NULL;
    gchar *args[] = {"yt-dlp", "--ignore-config", "--no-playlist", "--no-warnings", "-f", "bestaudio/best", "-g", "--", (char *)url, NULL};
    fprintf(stderr, "Resolving YouTube audio with yt-dlp...\n");
    if (!g_spawn_sync(NULL, args, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, &output, &errors, &status, &error)) {
        fprintf(stderr, "Radio: cannot run yt-dlp: %s\n", error->message);
        g_error_free(error);
        return(NULL);
    }
    if (!g_spawn_check_wait_status(status, &error)) {
        fprintf(stderr, "Radio: yt-dlp could not resolve this video: %s\n", errors && *errors ? errors : error->message);
        g_error_free(error);
        g_free(output);
        g_free(errors);
        return(NULL);
    }
    g_free(errors);
    g_strstrip(output);
    if (!web_url(output) || strchr(output, '\n') || strchr(output, '\r')) {
        fprintf(stderr, "Radio: yt-dlp did not return a single HTTP audio URL.\n");
        g_free(output);
        return(NULL);
    }
    return(output);
}

static char *radio_source(const char *url, int *native)
{
    if (!web_url(url)) { fprintf(stderr, "Radio: expected an http:// or https:// URL.\n"); return(NULL); }
    if (!youtube_url(url)) { return(g_strdup(url)); }
    fprintf(stderr, "Resolving YouTube audio...\n");
    char *source = youtube_resolve(url);
    if (source) { *native = 1; return(source); }
    return(youtube_fallback(url));
}

static int radio_play(const char *url, const char *name, AudioPlayer *shared)
{
    int native = 0;
    char *source = radio_source(url, &native);
    if (!source) { return(1); }
    char error[256];
    AudioPlayer *audio = shared ? shared : audio_create(error, sizeof error);
    if (!audio) { fprintf(stderr, "Radio: %s\n", error); g_free(source); return(1); }
    if (terminal_init() < 0) {
        perror("Cannot initialize terminal");
        if (!shared) { audio_destroy(audio); }
        g_free(source);
        return(1);
    }
    int result = 0;
    if (audio_play_live(audio, source) < 0) { result = 1; }
    int youtube = youtube_url(url);
    char *retry_url = youtube && !native ? g_strdup(source) : NULL;
    int retries = 0;
    gint64 retry_at = 0;
    g_free(source);
    Lyrics lyrics = {0}, backing = {0};
    Spectrum spectrum;
    spectrum_init(&spectrum);
    char *caption_message = g_strdup(youtube ? "Loading YouTube captions..." : "Captions are unavailable for this stream.");
    RadioCaptions *captions = youtube ? radio_captions_start(url) : NULL;
    TuiPlayer player = {.artist = "", .title = name && *name ? name : youtube ? "YouTube" : "Internet radio", .album = "Radio stream",
                        .timed_lyrics = &lyrics, .backing_lyrics = &backing, .lyrics = caption_message,
                        .lyric_active = SIZE_MAX, .lyrics_visible = true, .selected = PLAYER_PLAY,
                        .radio = true, .song_id = -1};
    TuiState ui = {.player = &player, .spectrum = &spectrum};
    tui_state_init(&ui, SCREEN_PLAYER);
    while (!result) {
        AudioStatus status = audio_status(audio);
        if (native && status.state == AUDIO_FAILED) {
            native = 0;
            terminal_restore();
            source = youtube_fallback(url);
            if (!source) { fprintf(stderr, "Radio: %s\n", status.error); result = 1; break; }
            if (audio_play_live(audio, source) < 0) { result = 1; }
            g_free(retry_url);
            retry_url = g_strdup(source);
            g_free(source);
            if (result || terminal_init() < 0) { result = 1; break; }
            continue;
        }
        if (retry_url && status.state == AUDIO_FAILED && status.error_code == AVERROR_HTTP_FORBIDDEN && retries < 2) {
            if (!retry_at) { retry_at = g_get_monotonic_time() + G_TIME_SPAN_SECOND; }
            if (g_get_monotonic_time() >= retry_at) {
                ++retries;
                retry_at = 0;
                if (audio_play_live(audio, retry_url) < 0) { result = 1; }
                continue;
            }
        }
        char *lrc = NULL, *message = NULL;
        if (captions && radio_captions_take(captions, &lrc, &message)) {
            radio_captions_free(captions);
            captions = NULL;
            g_free(caption_message);
            caption_message = message;
            if (lrc && lyrics_parse(lrc, &lyrics, NULL, 0) < 0) {
                g_free(caption_message);
                caption_message = g_strdup("Could not read YouTube captions.");
            }
            g_free(lrc);
            player.lyrics = caption_message;
        }
        const char *labels[] = {"Stopped", "Connecting...", "Playing", "Paused", "Finished", "Playback failed"};
        player.volume_percent = status.volume_percent;
        player.paused = status.pause_requested || status.state == AUDIO_FINISHED || status.state == AUDIO_FAILED;
        player.loading = status.state == AUDIO_LOADING;
        player.position_ms = status.position_ms;
        player.elapsed = status.position_ms > 0 ? (unsigned long long)status.position_ms / 1000 : 0;
        player.duration_ms = status.duration_ms;
        player.duration_known = status.duration_ms >= 0;
        player.duration = player.duration_known ? (unsigned long long)status.duration_ms / 1000 : 0;
        player.playback_status = retry_at ? "Stream refused connection; retrying..." : status.state == AUDIO_FAILED ? status.error : labels[status.state];
        size_t active = lyrics_active(&lyrics, status.position_ms);
        if (active != player.lyric_active) {
            player.lyric_active = active;
            if (!ui.lyrics_browsing) { ui.lyrics_top = active == SIZE_MAX || active < 2 ? 0 : active - 2; }
        }
        if (ui.screen == SCREEN_VISUALIZER) {
            AudioSamples samples;
            audio_samples(audio, &samples);
            spectrum_update(&spectrum, &samples);
        }
        tui_state_draw(&ui);
        TerminalAction action = terminal_read(ui.screen == SCREEN_LYRICS ? 33 : 100);
        if (terminal_signal() || action == TERM_QUIT || action == TERM_END || action == TERM_EOF) { break; }
        if (action == TERM_ERROR) { result = 1; break; }
        if (action == TERM_SPACE || (action == TERM_ACTIVATE && ui.screen != SCREEN_LYRICS && ui.overlay == OVERLAY_NONE)) { audio_pause(audio, !status.pause_requested); }
        if (action == TERM_ARROW_UP || action == TERM_VOLUME_UP) { audio_set_volume(audio, status.volume_percent + 5); }
        if (action == TERM_ARROW_DOWN || action == TERM_VOLUME_DOWN) { audio_set_volume(audio, status.volume_percent - 5); }
        if (action == TERM_PLAYER || action == TERM_LYRICS || action == TERM_VISUALIZER || action == TERM_NEXT_VIEW ||
            action == TERM_TYPEWRITER || (ui.overlay == OVERLAY_TYPEWRITER && action != TERM_SPACE) ||
            (ui.screen == SCREEN_LYRICS && (action == TERM_UP || action == TERM_DOWN || action == TERM_LEFT ||
             action == TERM_RIGHT || action == TERM_FIRST || action == TERM_LAST || action == TERM_FOLLOW_LYRICS))) {
            tui_state_handle(&ui, action);
        }
    }
    int signal_number = terminal_signal();
    terminal_restore();
    radio_captions_free(captions);
    lyrics_free(&lyrics);
    g_free(caption_message);
    if (shared) { audio_stop(audio); }
    else { audio_destroy(audio); }
    g_free(retry_url);
    return(signal_number ? 128 + signal_number : result);
}

int radio_run(const char *url)
{
    return(radio_run_named(url, NULL));
}

int radio_run_named(const char *url, const char *name)
{
    return(radio_play(url, name, NULL));
}

int radio_run_shared(const char *url, const char *name, AudioPlayer *audio)
{
    return(radio_play(url, name, audio));
}
