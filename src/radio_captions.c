#include "radio_captions.h"
#include <gio/gio.h>
#include <json-glib/json-glib.h>
#include <libavformat/avformat.h>
#include <errno.h>
#include <string.h>

#define CAPTION_LIMIT (1024 * 1024)

struct RadioCaptions {
    GThread *thread;
    GCancellable *cancel;
    GMutex mutex;
    GSubprocess *process;
    char *url;
    char *lrc;
    char *message;
    bool done;
};

static JsonObject *object_member(JsonObject *parent, const char *key)
{
    if (!parent || !json_object_has_member(parent, key)) { return(NULL); }
    JsonNode *node = json_object_get_member(parent, key);
    return(JSON_NODE_HOLDS_OBJECT(node) ? json_node_get_object(node) : NULL);
}

static const char *string_member(JsonObject *parent, const char *key)
{
    if (!parent || !json_object_has_member(parent, key)) { return(NULL); }
    JsonNode *node = json_object_get_member(parent, key);
    return(JSON_NODE_HOLDS_VALUE(node) && json_node_get_value_type(node) == G_TYPE_STRING ? json_node_get_string(node) : NULL);
}

static const char *track_url(JsonObject *tracks, const char *language)
{
    if (!tracks || !json_object_has_member(tracks, language)) { return(NULL); }
    JsonNode *node = json_object_get_member(tracks, language);
    if (!JSON_NODE_HOLDS_ARRAY(node)) { return(NULL); }
    JsonArray *array = json_node_get_array(node);
    for (guint i = 0; i < json_array_get_length(array); ++i) {
        JsonNode *item = json_array_get_element(array, i);
        if (!JSON_NODE_HOLDS_OBJECT(item)) { continue; }
        JsonObject *track = json_node_get_object(item);
        const char *ext = string_member(track, "ext"), *url = string_member(track, "url");
        if (ext && !strcmp(ext, "json3") && url && g_str_has_prefix(url, "https://")) { return(url); }
    }
    return(NULL);
}

static char *select_track(JsonObject *root)
{
    const char *names[] = {"subtitles", "automatic_captions"};
    const gchar * const *languages = g_get_language_names();
    for (size_t source = 0; source < G_N_ELEMENTS(names); ++source) {
        JsonObject *tracks = object_member(root, names[source]);
        if (!tracks) { continue; }
        for (size_t i = 0; languages[i]; ++i) {
            char *language = g_ascii_strdown(languages[i], -1);
            char *separator = strpbrk(language, "_.@");
            if (separator) { *separator = 0; }
            const char *url = track_url(tracks, language);
            g_free(language);
            if (url) { return(g_strdup(url)); }
        }
        const char *english = track_url(tracks, "en");
        if (english) { return(g_strdup(english)); }
        GList *members = json_object_get_members(tracks);
        char *selected = NULL;
        for (GList *item = members; item; item = item->next) {
            const char *language = item->data;
            if (!strcmp(language, "live_chat")) { continue; }
            const char *url = track_url(tracks, language);
            if (url) { selected = g_strdup(url); break; }
        }
        g_list_free(members);
        if (selected) { return(selected); }
    }
    return(NULL);
}

char *radio_captions_parse(const char *json)
{
    JsonParser *parser = json_parser_new();
    if (!json_parser_load_from_data(parser, json, -1, NULL)) { g_object_unref(parser); return(NULL); }
    JsonNode *root = json_parser_get_root(parser);
    JsonObject *object = JSON_NODE_HOLDS_OBJECT(root) ? json_node_get_object(root) : NULL;
    JsonNode *events = object && json_object_has_member(object, "events") ? json_object_get_member(object, "events") : NULL;
    if (!events || !JSON_NODE_HOLDS_ARRAY(events)) { g_object_unref(parser); return(NULL); }
    JsonArray *array = json_node_get_array(events);
    GString *lrc = g_string_new(NULL);
    for (guint i = 0; i < json_array_get_length(array) && i < 8000; ++i) {
        JsonNode *item = json_array_get_element(array, i);
        if (!JSON_NODE_HOLDS_OBJECT(item)) { continue; }
        JsonObject *event = json_node_get_object(item);
        JsonNode *time = json_object_has_member(event, "tStartMs") ? json_object_get_member(event, "tStartMs") : NULL;
        JsonNode *segs = json_object_has_member(event, "segs") ? json_object_get_member(event, "segs") : NULL;
        if (!time || !JSON_NODE_HOLDS_VALUE(time) || json_node_get_value_type(time) != G_TYPE_INT64 ||
            !segs || !JSON_NODE_HOLDS_ARRAY(segs)) { continue; }
        gint64 ms = json_node_get_int(time);
        if (ms < 0 || ms > 86400000) { continue; }
        GString *text = g_string_new(NULL);
        JsonArray *parts = json_node_get_array(segs);
        for (guint j = 0; j < json_array_get_length(parts); ++j) {
            JsonNode *part = json_array_get_element(parts, j);
            const char *value = JSON_NODE_HOLDS_OBJECT(part) ? string_member(json_node_get_object(part), "utf8") : NULL;
            if (value) { g_string_append(text, value); }
        }
        for (char *p = text->str; *p; ++p) { if ((unsigned char)*p < 32 || *p == 127) { *p = ' '; } }
        g_strstrip(text->str);
        if (*text->str && lrc->len + strlen(text->str) < CAPTION_LIMIT - 64) {
            g_string_append_printf(lrc, "[%02" G_GINT64_FORMAT ":%02" G_GINT64_FORMAT ".%03" G_GINT64_FORMAT "]%s\n", ms / 60000, (ms / 1000) % 60, ms % 1000, text->str);
            JsonNode *duration = json_object_has_member(event, "dDurationMs") ? json_object_get_member(event, "dDurationMs") : NULL;
            if (duration && JSON_NODE_HOLDS_VALUE(duration) && json_node_get_value_type(duration) == G_TYPE_INT64) {
                gint64 length = json_node_get_int(duration);
                gint64 end = length > 0 && length <= 86400000 - ms ? ms + length : -1;
                gint64 next = G_MAXINT64;
                if (i + 1 < json_array_get_length(array)) {
                    JsonNode *following = json_array_get_element(array, i + 1);
                    JsonObject *object = JSON_NODE_HOLDS_OBJECT(following) ? json_node_get_object(following) : NULL;
                    JsonNode *start = object && json_object_has_member(object, "tStartMs") ? json_object_get_member(object, "tStartMs") : NULL;
                    if (start && JSON_NODE_HOLDS_VALUE(start) && json_node_get_value_type(start) == G_TYPE_INT64) { next = json_node_get_int(start); }
                }
                if (end >= 0 && end < next && lrc->len < CAPTION_LIMIT - 64) {
                    g_string_append_printf(lrc, "[%02" G_GINT64_FORMAT ":%02" G_GINT64_FORMAT ".%03" G_GINT64_FORMAT "]\n", end / 60000, (end / 1000) % 60, end % 1000);
                }
            }
        }
        g_string_free(text, TRUE);
        if (lrc->len >= CAPTION_LIMIT - 64) { break; }
    }
    g_object_unref(parser);
    if (!lrc->len) { g_string_free(lrc, TRUE); return(NULL); }
    return(g_string_free(lrc, FALSE));
}

static int cancelled(void *opaque)
{
    return(g_cancellable_is_cancelled(opaque));
}

static char *download_caption(const char *url, GCancellable *cancel)
{
    AVIOContext *input = NULL;
    AVIOInterruptCB interrupt = {cancelled, cancel};
    AVDictionary *options = NULL;
    av_dict_set(&options, "rw_timeout", "10000000", 0);
    av_dict_set(&options, "tls_verify", "1", 0);
    av_dict_set(&options, "protocol_whitelist", "https,tls,tcp", 0);
    int result = avio_open2(&input, url, AVIO_FLAG_READ, &interrupt, &options);
    av_dict_free(&options);
    if (result < 0) { return(NULL); }
    GString *data = g_string_new(NULL);
    char buffer[8192];
    while ((result = avio_read(input, (unsigned char *)buffer, sizeof buffer)) > 0) {
        if (data->len + (size_t)result > CAPTION_LIMIT) { result = AVERROR(EFBIG); break; }
        g_string_append_len(data, buffer, result);
    }
    avio_closep(&input);
    if (result != AVERROR_EOF || g_cancellable_is_cancelled(cancel)) { g_string_free(data, TRUE); return(NULL); }
    return(g_string_free(data, FALSE));
}

static gpointer worker(gpointer opaque)
{
    RadioCaptions *job = opaque;
    const gchar *args[] = {"yt-dlp", "--ignore-config", "--no-playlist", "--no-warnings", "--skip-download", "--dump-single-json", "--", job->url, NULL};
    GError *error = NULL;
    if (g_cancellable_is_cancelled(job->cancel)) { return(NULL); }
    GSubprocess *process = g_subprocess_newv(args, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, &error);
    char *lrc = NULL, *message = NULL, *metadata = NULL;
    if (!process) { message = g_strdup("Captions require yt-dlp."); g_clear_error(&error); goto done; }
    g_mutex_lock(&job->mutex);
    job->process = g_object_ref(process);
    if (g_cancellable_is_cancelled(job->cancel)) { g_subprocess_force_exit(process); }
    g_mutex_unlock(&job->mutex);
    if (!g_subprocess_communicate_utf8(process, NULL, job->cancel, &metadata, NULL, &error) || !g_subprocess_get_successful(process)) {
        if (g_cancellable_is_cancelled(job->cancel)) { g_subprocess_force_exit(process); g_subprocess_wait(process, NULL, NULL); }
        message = g_strdup("Could not load YouTube captions."); g_clear_error(&error); goto done;
    }
    JsonParser *parser = json_parser_new();
    if (!json_parser_load_from_data(parser, metadata, -1, NULL)) { g_object_unref(parser); message = g_strdup("Could not read YouTube captions."); goto done; }
    JsonNode *root = json_parser_get_root(parser);
    JsonObject *object = JSON_NODE_HOLDS_OBJECT(root) ? json_node_get_object(root) : NULL;
    JsonNode *live = object && json_object_has_member(object, "is_live") ? json_object_get_member(object, "is_live") : NULL;
    if (live && JSON_NODE_HOLDS_VALUE(live) && json_node_get_value_type(live) == G_TYPE_BOOLEAN && json_node_get_boolean(live)) {
        g_object_unref(parser); message = g_strdup("Live broadcast captions are not supported yet."); goto done;
    }
    char *url = select_track(object);
    g_object_unref(parser);
    if (!url) { message = g_strdup("No YouTube captions available."); goto done; }
    char *data = download_caption(url, job->cancel);
    g_free(url);
    if (data) { lrc = radio_captions_parse(data); g_free(data); }
    message = g_strdup(lrc ? "YouTube captions" : "Could not load YouTube captions.");
done:
    g_free(metadata);
    g_mutex_lock(&job->mutex);
    if (job->process) { g_clear_object(&job->process); }
    job->lrc = lrc;
    job->message = message;
    job->done = true;
    g_mutex_unlock(&job->mutex);
    if (process) { g_object_unref(process); }
    return(NULL);
}

RadioCaptions *radio_captions_start(const char *url)
{
    RadioCaptions *job = g_new0(RadioCaptions, 1);
    g_mutex_init(&job->mutex);
    job->cancel = g_cancellable_new();
    job->url = g_strdup(url);
    job->thread = g_thread_new("radio-captions", worker, job);
    return(job);
}

bool radio_captions_take(RadioCaptions *job, char **lrc, char **message)
{
    if (!job) { return(false); }
    g_mutex_lock(&job->mutex);
    bool done = job->done;
    if (done) { *lrc = g_steal_pointer(&job->lrc); *message = g_steal_pointer(&job->message); }
    g_mutex_unlock(&job->mutex);
    return(done);
}

void radio_captions_free(RadioCaptions *job)
{
    if (!job) { return; }
    g_cancellable_cancel(job->cancel);
    g_mutex_lock(&job->mutex);
    if (job->process) { g_subprocess_force_exit(job->process); }
    g_mutex_unlock(&job->mutex);
    g_thread_join(job->thread);
    g_object_unref(job->cancel);
    g_mutex_clear(&job->mutex);
    g_free(job->url); g_free(job->lrc); g_free(job->message); g_free(job);
}
