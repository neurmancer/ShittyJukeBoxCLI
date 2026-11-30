#ifndef SHITTYJUKEBOX_RADIO_SEARCH_H
#define SHITTYJUKEBOX_RADIO_SEARCH_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char *title;
    char *url;
} RadioResult;

typedef struct RadioSearch RadioSearch;
RadioSearch *radio_search_start(const char *query);
bool radio_search_take(RadioSearch *search, RadioResult **results, size_t *count, char **error);
void radio_search_free(RadioSearch *search);
RadioResult *radio_search_parse(const char *json, size_t *count);
void radio_results_free(RadioResult *results, size_t count);

#endif
