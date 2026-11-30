#include "radio_search.h"
#include <gio/gio.h>
#include <json-glib/json-glib.h>
#include <string.h>

struct RadioSearch {
    GThread *thread;
    GMutex mutex;
    GCancellable *cancel;
    GSubprocess *process;
    char *query;
    RadioResult *results;
    size_t count;
    char *error;
    bool done;
};

void radio_results_free(RadioResult *results, size_t count)
{
    for (size_t i = 0; i < count; ++i) { g_free(results[i].title); g_free(results[i].url); }
    g_free(results);
}

static const char *member_string(JsonObject *object, const char *key)
{
    if (!json_object_has_member(object, key)) { return(NULL); }
    JsonNode *node = json_object_get_member(object, key);
    return(JSON_NODE_HOLDS_VALUE(node) && json_node_get_value_type(node) == G_TYPE_STRING ? json_node_get_string(node) : NULL);
}

RadioResult *radio_search_parse(const char *json, size_t *count)
{
    *count = 0;
    JsonParser *parser = json_parser_new();
    if (!json || !json_parser_load_from_data(parser, json, -1, NULL)) { g_object_unref(parser); return(NULL); }
    JsonNode *root = json_parser_get_root(parser);
    if (!JSON_NODE_HOLDS_OBJECT(root)) { g_object_unref(parser); return(NULL); }
    JsonObject *object = json_node_get_object(root);
    JsonNode *entries = json_object_has_member(object, "entries") ? json_object_get_member(object, "entries") : NULL;
    if (!entries || !JSON_NODE_HOLDS_ARRAY(entries)) { g_object_unref(parser); return(NULL); }
    JsonArray *array = json_node_get_array(entries);
    RadioResult *results = g_new0(RadioResult, 10);
    for (guint i = 0; i < json_array_get_length(array) && *count < 10; ++i) {
        JsonNode *entry = json_array_get_element(array, i);
        if (!JSON_NODE_HOLDS_OBJECT(entry)) { continue; }
        JsonObject *video = json_node_get_object(entry);
        const char *id = member_string(video, "id"), *title = member_string(video, "title");
        const char *uploader = member_string(video, "uploader");
        if (!id || strlen(id) != 11 || strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != 11 || !title || !*title) { continue; }
        char *label = uploader && *uploader ? g_strdup_printf("%s - %s", title, uploader) : g_strdup(title);
        for (char *p = label; *p; ++p) { if ((unsigned char)*p < 32 || *p == 127) { *p = ' '; } }
        results[*count].title = label;
        results[*count].url = g_strdup_printf("https://www.youtube.com/watch?v=%s", id);
        ++*count;
    }
    g_object_unref(parser);
    return(results);
}

static gpointer worker(gpointer opaque)
{
    RadioSearch *job = opaque;
    char *query = g_strconcat("ytsearch10:", job->query, NULL);
    const char *args[] = {"yt-dlp", "--ignore-config", "--no-warnings", "--flat-playlist", "--dump-single-json", "--", query, NULL};
    GError *cause = NULL;
    GSubprocess *process = g_subprocess_newv(args, G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, &cause);
    char *json = NULL, *error = NULL;
    RadioResult *results = NULL;
    size_t count = 0;
    if (!process) { error = g_strdup("YouTube search requires yt-dlp in PATH."); g_clear_error(&cause); goto done; }
    g_mutex_lock(&job->mutex);
    job->process = g_object_ref(process);
    if (g_cancellable_is_cancelled(job->cancel)) { g_subprocess_force_exit(process); }
    g_mutex_unlock(&job->mutex);
    if (!g_subprocess_communicate_utf8(process, NULL, job->cancel, &json, NULL, &cause) || !g_subprocess_get_successful(process)) {
        if (g_cancellable_is_cancelled(job->cancel)) { g_subprocess_force_exit(process); g_subprocess_wait(process, NULL, NULL); }
        error = g_strdup("YouTube search failed; check your connection and yt-dlp.");
        g_clear_error(&cause);
        goto done;
    }
    results = radio_search_parse(json, &count);
    if (!results) { error = g_strdup("Could not read YouTube search results."); }
    else if (!count) { error = g_strdup("No YouTube results found."); }
done:
    g_free(query); g_free(json);
    g_mutex_lock(&job->mutex);
    g_clear_object(&job->process);
    job->results = results; job->count = count; job->error = error; job->done = true;
    g_mutex_unlock(&job->mutex);
    if (process) { g_object_unref(process); }
    return(NULL);
}

RadioSearch *radio_search_start(const char *query)
{
    if (!query || !*query || !g_utf8_validate(query, -1, NULL)) { return(NULL); }
    RadioSearch *job = g_new0(RadioSearch, 1);
    g_mutex_init(&job->mutex);
    job->cancel = g_cancellable_new();
    job->query = g_strdup(query);
    job->thread = g_thread_new("radio-search", worker, job);
    return(job);
}

bool radio_search_take(RadioSearch *job, RadioResult **results, size_t *count, char **error)
{
    if (!job) { return(false); }
    g_mutex_lock(&job->mutex);
    bool done = job->done;
    if (done) { *results = g_steal_pointer(&job->results); *count = job->count; job->count = 0; *error = g_steal_pointer(&job->error); }
    g_mutex_unlock(&job->mutex);
    return(done);
}

void radio_search_free(RadioSearch *job)
{
    if (!job) { return; }
    g_cancellable_cancel(job->cancel);
    g_mutex_lock(&job->mutex);
    if (job->process) { g_subprocess_force_exit(job->process); }
    g_mutex_unlock(&job->mutex);
    g_thread_join(job->thread);
    g_object_unref(job->cancel);
    g_mutex_clear(&job->mutex);
    g_free(job->query); g_free(job->error);
    radio_results_free(job->results, job->count);
    g_free(job);
}
