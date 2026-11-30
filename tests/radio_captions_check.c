#include "radio_captions.h"
#include "lyrics_handler.h"
#include <glib.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const char *input = "{\"events\":[{\"tStartMs\":1250,\"dDurationMs\":1000,\"segs\":[{\"utf8\":\"Hello\\n\"},{\"utf8\":\"world\"}]},{\"tStartMs\":5500,\"segs\":[{\"utf8\":\"Purple\"}]}]}";
    char *lrc = radio_captions_parse(input);
    Lyrics lyrics = {0};
    if (!lrc || lyrics_parse(lrc, &lyrics, NULL, 0) < 0 || lyrics.count != 3 ||
        lyrics.cues[0].time_ms != 1250 || strcmp(lyrics.cues[0].text, "Hello world") ||
        lyrics_active(&lyrics, 2000) != 0 || lyrics_active(&lyrics, 3000) != 1 ||
        *lyrics.cues[1].text || lyrics_active(&lyrics, 5500) != 2) {
        fprintf(stderr, "Caption timing or text failed.\n");
        lyrics_free(&lyrics); g_free(lrc); return(1);
    }
    lyrics_free(&lyrics);
    g_free(lrc);
    lrc = radio_captions_parse("{\"events\":[{\"tStartMs\":-1},{\"tStartMs\":\"bad\"}]}");
    if (lrc) { g_free(lrc); return(1); }
    puts("Caption parsing and playback timing passed.");
    return(0);
}
