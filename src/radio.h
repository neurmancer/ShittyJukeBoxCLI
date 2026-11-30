#ifndef SHITTYJUKEBOX_RADIO_H
#define SHITTYJUKEBOX_RADIO_H

#include "audio_handler.h"
#include <stdbool.h>
int radio_run(const char *url);
int radio_run_named(const char *url, const char *name);
int radio_run_shared(const char *url, const char *name, AudioPlayer *audio);
int radio_menu(AudioPlayer *library_audio, AudioStatus *previous, bool *played);

#endif
