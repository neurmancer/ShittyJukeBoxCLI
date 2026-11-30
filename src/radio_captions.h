#ifndef SHITTYJUKEBOX_RADIO_CAPTIONS_H
#define SHITTYJUKEBOX_RADIO_CAPTIONS_H

#include <stdbool.h>

typedef struct RadioCaptions RadioCaptions;
RadioCaptions *radio_captions_start(const char *url);
bool radio_captions_take(RadioCaptions *captions, char **lrc, char **message);
void radio_captions_free(RadioCaptions *captions);
char *radio_captions_parse(const char *json);

#endif
