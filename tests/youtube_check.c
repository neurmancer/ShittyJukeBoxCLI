#include "youtube.h"
#include <glib.h>
#include <stdio.h>
#include <string.h>

static int check(const char *name, const char *input, const char *expected)
{
    char *actual = youtube_extract_page(input);
    int ok = (!expected && !actual) || (expected && actual && !strcmp(expected, actual));
    if (!ok) { fprintf(stderr, "FAIL %s\n", name); }
    g_free(actual);
    return(!ok);
}
int main(void)
{
    int failures = 0;
    failures += check("best audio", "var ytInitialPlayerResponse = {\"playabilityStatus\":{\"status\":\"OK\"},\"streamingData\":{\"adaptiveFormats\":[{\"mimeType\":\"audio/mp4\",\"bitrate\":64000,\"url\":\"https://a.googlevideo.com/low\"},{\"mimeType\":\"audio/webm\",\"bitrate\":128000,\"url\":\"https://a.googlevideo.com/high?x=1\\u0026y=2\"},{\"mimeType\":\"video/mp4\",\"bitrate\":999999,\"url\":\"https://a.googlevideo.com/video\"}]}};", "https://a.googlevideo.com/high?x=1&y=2");
    failures += check("manifest", "ytInitialPlayerResponse = {\"playabilityStatus\":{\"status\":\"OK\"},\"streamingData\":{\"hlsManifestUrl\":\"https://manifest.googlevideo.com/live\"}};", "https://manifest.googlevideo.com/live");
    failures += check("cipher unsupported", "ytInitialPlayerResponse = {\"playabilityStatus\":{\"status\":\"OK\"},\"streamingData\":{\"adaptiveFormats\":[{\"mimeType\":\"audio/mp4\",\"bitrate\":100,\"signatureCipher\":\"s=test\"}]}};", NULL);
    failures += check("unsafe host", "ytInitialPlayerResponse = {\"playabilityStatus\":{\"status\":\"OK\"},\"streamingData\":{\"hlsManifestUrl\":\"https://googlevideo.com.evil.test/live\"}};", NULL);
    failures += check("unplayable", "ytInitialPlayerResponse = {\"playabilityStatus\":{\"status\":\"LOGIN_REQUIRED\"},\"streamingData\":{\"hlsManifestUrl\":\"https://a.googlevideo.com/live\"}};", NULL);
    failures += check("malformed", "ytInitialPlayerResponse = {\"oops\":", NULL);
    if (!failures) { puts("native extraction fixtures: passed"); }
    return(failures ? 1 : 0);
}
