#include "youtube.h"
#include <glib.h>
#include <json-glib/json-glib.h>
#include <libavformat/avformat.h>
#include <string.h>

#define PAGE_LIMIT (8 * 1024 * 1024)

static char *video_id(const char *url)
{
    GUri *uri = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
    if (!uri) { return(NULL); }
    const char *host = g_uri_get_host(uri), *path = g_uri_get_path(uri);
    char *id = NULL;
    if (host && !g_ascii_strcasecmp(host, "youtu.be") && path && path[0] == '/') {
        id = g_strdup(path + 1);
    }
    else if (path && (!strcmp(path, "/watch") || !strcmp(path, "/"))) {
        const char *query = g_uri_get_query(uri);
        GHashTable *params = query ? g_uri_parse_params(query, -1, "&", G_URI_PARAMS_NONE, NULL) : NULL;
        if (params) { id = g_strdup(g_hash_table_lookup(params, "v")); g_hash_table_unref(params); }
    }
    else if (path) {
        const char *prefixes[] = {"/live/", "/shorts/", "/embed/"};
        for (size_t i = 0; i < G_N_ELEMENTS(prefixes); ++i) {
            if (g_str_has_prefix(path, prefixes[i])) { id = g_strdup(path + strlen(prefixes[i])); break; }
        }
    }
    g_uri_unref(uri);
    if (!id || strlen(id) != 11 || strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != 11) {
        g_free(id);
        return(NULL);
    }
    return(id);
}

static char *player_json(const char *page)
{
    const char *marker = strstr(page, "ytInitialPlayerResponse");
    if (!marker) { return(NULL); }
    const char *start = strchr(marker, '=');
    if (!start) { return(NULL); }
    ++start;
    while (g_ascii_isspace(*start)) { ++start; }
    if (*start != '{') { return(NULL); }
    int depth = 0, quoted = 0, escaped = 0;
    for (const char *p = start; *p; ++p) {
        if (quoted) {
            if (escaped) { escaped = 0; }
            else if (*p == '\\') { escaped = 1; }
            else if (*p == '"') { quoted = 0; }
        }
        else if (*p == '"') { quoted = 1; }
        else if (*p == '{') { ++depth; }
        else if (*p == '}' && --depth == 0) { return(g_strndup(start, p - start + 1)); }
    }
    return(NULL);
}

static const char *string_member(JsonObject *object, const char *name)
{
    if (!object || !json_object_has_member(object, name)) { return(NULL); }
    JsonNode *node = json_object_get_member(object, name);
    if (!JSON_NODE_HOLDS_VALUE(node) || json_node_get_value_type(node) != G_TYPE_STRING) { return(NULL); }
    return(json_node_get_string(node));
}

static JsonObject *object_member(JsonObject *object, const char *name)
{
    if (!object || !json_object_has_member(object, name)) { return(NULL); }
    JsonNode *node = json_object_get_member(object, name);
    return(JSON_NODE_HOLDS_OBJECT(node) ? json_node_get_object(node) : NULL);
}

static int media_url(const char *url)
{
    GUri *uri = url ? g_uri_parse(url, G_URI_FLAGS_NONE, NULL) : NULL;
    if (!uri) { return(0); }
    const char *scheme = g_uri_get_scheme(uri), *host = g_uri_get_host(uri);
    char *lower = host ? g_ascii_strdown(host, -1) : NULL;
    int allowed = scheme && !g_ascii_strcasecmp(scheme, "https") && lower &&
        (!strcmp(lower, "googlevideo.com") || g_str_has_suffix(lower, ".googlevideo.com")) &&
        !g_uri_get_userinfo(uri) && (g_uri_get_port(uri) == -1 || g_uri_get_port(uri) == 443);
    g_free(lower);
    g_uri_unref(uri);
    return(allowed);
}

char *youtube_extract_page(const char *page)
{
    char *text = player_json(page);
    if (!text) { return(NULL); }
    JsonParser *parser = json_parser_new();
    if (!json_parser_load_from_data(parser, text, -1, NULL)) { g_object_unref(parser); g_free(text); return(NULL); }
    g_free(text);
    JsonNode *root = json_parser_get_root(parser);
    JsonObject *object = JSON_NODE_HOLDS_OBJECT(root) ? json_node_get_object(root) : NULL;
    JsonObject *status = object_member(object, "playabilityStatus");
    const char *state = string_member(status, "status");
    JsonObject *data = object_member(object, "streamingData");
    char *result = NULL;
    if (!state || strcmp(state, "OK") || !data) { goto done; }
    const char *manifest = string_member(data, "hlsManifestUrl");
    if (media_url(manifest)) { result = g_strdup(manifest); goto done; }
    if (!json_object_has_member(data, "adaptiveFormats")) { goto done; }
    JsonNode *formats = json_object_get_member(data, "adaptiveFormats");
    if (!JSON_NODE_HOLDS_ARRAY(formats)) { goto done; }
    JsonArray *array = json_node_get_array(formats);
    gint64 best = -1;
    for (guint i = 0; i < json_array_get_length(array); ++i) {
        JsonNode *entry = json_array_get_element(array, i);
        if (!JSON_NODE_HOLDS_OBJECT(entry)) { continue; }
        JsonObject *format = json_node_get_object(entry);
        const char *mime = string_member(format, "mimeType"), *url = string_member(format, "url");
        JsonNode *bitrate_node = json_object_get_member(format, "bitrate");
        if (!mime || !g_str_has_prefix(mime, "audio/") || !media_url(url) || !bitrate_node ||
            !JSON_NODE_HOLDS_VALUE(bitrate_node) || json_node_get_value_type(bitrate_node) != G_TYPE_INT64) { continue; }
        gint64 bitrate = json_node_get_int(bitrate_node);
        if (bitrate > best) { g_free(result); result = g_strdup(url); best = bitrate; }
    }
done:
    g_object_unref(parser);
    return(result);
}

static int open_url(AVIOContext **input, const char *url)
{
    AVDictionary *options = NULL;
    av_dict_set(&options, "rw_timeout", "10000000", 0);
    av_dict_set(&options, "tls_verify", "1", 0);
    av_dict_set(&options, "protocol_whitelist", "https,tls,tcp", 0);
    int result = avio_open2(input, url, AVIO_FLAG_READ, NULL, &options);
    av_dict_free(&options);
    return(result);
}

char *youtube_resolve(const char *url)
{
    char *id = video_id(url);
    if (!id) { return(NULL); }
    char *watch = g_strdup_printf("https://www.youtube.com/watch?v=%s", id);
    g_free(id);
    avformat_network_init();
    int log_level = av_log_get_level();
    av_log_set_level(AV_LOG_QUIET);
    AVIOContext *input = NULL;
    GString *page = g_string_new(NULL);
    char *result = NULL;
    if (open_url(&input, watch) < 0) { goto done; }
    char buffer[16384];
    int count;
    while ((count = avio_read(input, (unsigned char *)buffer, sizeof buffer)) > 0) {
        if (page->len + (size_t)count > PAGE_LIMIT) { goto done; }
        g_string_append_len(page, buffer, count);
    }
    if (count != AVERROR_EOF) { goto done; }
    result = youtube_extract_page(page->str);
    if (result) {
        AVIOContext *probe = NULL;
        if (open_url(&probe, result) < 0) { g_free(result); result = NULL; }
        avio_closep(&probe);
    }
done:
    avio_closep(&input);
    g_string_free(page, TRUE);
    g_free(watch);
    av_log_set_level(log_level);
    avformat_network_deinit();
    return(result);
}
