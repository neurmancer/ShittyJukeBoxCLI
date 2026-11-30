#ifndef SHITTYJUKEBOX_RADIO_STATIONS_H
#define SHITTYJUKEBOX_RADIO_STATIONS_H

#include "radio_search.h"
#include <stddef.h>

typedef struct sqlite3 sqlite3;
typedef struct { sqlite3 *db; char error[256]; } RadioStations;
int radio_stations_open(RadioStations *stations, const char *home);
int radio_stations_add(RadioStations *stations, const char *name, const char *url);
int radio_stations_remove(RadioStations *stations, const char *url);
int radio_stations_list(RadioStations *stations, RadioResult **results, size_t *count);
void radio_stations_close(RadioStations *stations);

#endif
