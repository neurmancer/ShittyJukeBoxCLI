CC = cc
CPPFLAGS ?=
CFLAGS ?= -Wall -Wextra -std=c11
LDFLAGS ?=
LDLIBS = -lm -lsqlite3
LUA_PACKAGE ?= lua5.4
LUA_CFLAGS = $(shell pkg-config --cflags $(LUA_PACKAGE))
LUA_LIBS = $(shell pkg-config --libs $(LUA_PACKAGE))
AUDIO_PACKAGES = libavformat libavcodec libavutil libswresample libswscale sdl2
AUDIO_CFLAGS = $(shell pkg-config --cflags $(AUDIO_PACKAGES))
AUDIO_LIBS = $(shell pkg-config --libs $(AUDIO_PACKAGES))
MPRIS_CFLAGS = $(shell pkg-config --cflags gio-2.0)
MPRIS_LIBS = $(shell pkg-config --libs gio-2.0)
JSON_CFLAGS = $(shell pkg-config --cflags json-glib-1.0)
JSON_LIBS = $(shell pkg-config --libs json-glib-1.0)

TARGET = rp
DB ?= jukebox.db
SOURCES = ShittyJukeBox.c src/audio_handler.c src/lyrics_handler.c src/lyrics_worker.c src/offline.c \
          src/terminal_handler.c src/TUI.c src/database.c src/cover_handler.c src/fft.c src/visualizer.c src/shuffle.c src/playlists.c src/config.c src/mpris.c src/session.c src/radio.c src/youtube.c src/radio_captions.c src/radio_menu.c src/radio_search.c src/radio_stations.c
HEADERS = $(wildcard src/*.h)

.PHONY: all tool run clean test test-audio test-mpris test-offline test-seek test-stream-cache test-session test-youtube test-radio-captions test-radio-search add-song add-songs

all: $(TARGET)

tool: jukebox-add

$(TARGET): $(SOURCES) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(AUDIO_CFLAGS) $(LUA_CFLAGS) $(MPRIS_CFLAGS) $(JSON_CFLAGS) -pthread $(SOURCES) $(LDFLAGS) $(LDLIBS) $(AUDIO_LIBS) $(LUA_LIBS) $(MPRIS_LIBS) $(JSON_LIBS) -o $@

run: $(TARGET)
	./$(TARGET)

clean:
	$(RM) $(TARGET) jukebox-add

test: $(TARGET) jukebox-add
	@binary=$$(mktemp); trap 'rm -f "$$binary"' EXIT; \
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MPRIS_CFLAGS) tests/basic_check.c $(LDFLAGS) $(MPRIS_LIBS) -lsqlite3 -o "$$binary" && "$$binary"

test-audio:
	@binary=$$(mktemp); trap 'rm -f "$$binary"' EXIT; \
	$(CC) $(CPPFLAGS) $(CFLAGS) -Isrc $(AUDIO_CFLAGS) tests/audio_check.c src/audio_handler.c $(LDFLAGS) $(AUDIO_LIBS) -pthread -o "$$binary" && "$$binary"

test-offline: $(TARGET)
	@binary=$$(mktemp); trap 'rm -f "$$binary"' EXIT; \
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MPRIS_CFLAGS) tests/offline_check.c $(LDFLAGS) $(MPRIS_LIBS) -lsqlite3 -o "$$binary" && "$$binary"

test-seek: test-audio

test-session:
	@fixture=$$(mktemp); binary=$$(mktemp); trap 'rm -f "$$fixture" "$$binary"' EXIT; \
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SJB_TEST_CFLAGS) -Werror -I. $(AUDIO_CFLAGS) $(LUA_CFLAGS) $(MPRIS_CFLAGS) $(JSON_CFLAGS) tests/session_fixture.c $(wildcard src/*.c) $(LDFLAGS) $(LDLIBS) $(AUDIO_LIBS) $(LUA_LIBS) $(MPRIS_LIBS) $(JSON_LIBS) -pthread -o "$$fixture" && \
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MPRIS_CFLAGS) tests/session_check.c $(LDFLAGS) $(MPRIS_LIBS) -lutil -o "$$binary" && "$$binary" "$$fixture"

test-stream-cache:
	python3 tests/stream_cache_check.py

test-mpris: $(TARGET)
	@driver=$$(mktemp); binary=$$(mktemp); trap 'rm -f "$$driver" "$$binary"' EXIT; \
	$(CC) $(CPPFLAGS) $(CFLAGS) -Isrc $(MPRIS_CFLAGS) tests/mpris_driver.c src/mpris.c src/lyrics_handler.c $(LDFLAGS) $(MPRIS_LIBS) -lm -o "$$driver" && \
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MPRIS_CFLAGS) tests/mpris_check.c $(LDFLAGS) $(MPRIS_LIBS) -o "$$binary" && \
	dbus-run-session -- "$$binary" "$$driver"

test-youtube:
	@binary=$$(mktemp); trap 'rm -f "$$binary"' EXIT; \
	$(CC) $(CPPFLAGS) $(CFLAGS) -Isrc $(AUDIO_CFLAGS) $(JSON_CFLAGS) tests/youtube_check.c src/youtube.c $(LDFLAGS) $(AUDIO_LIBS) $(JSON_LIBS) -o "$$binary" && "$$binary"

test-radio-captions:
	@binary=$$(mktemp); trap 'rm -f "$$binary"' EXIT; \
	$(CC) $(CPPFLAGS) $(CFLAGS) -Isrc $(AUDIO_CFLAGS) $(JSON_CFLAGS) tests/radio_captions_check.c src/radio_captions.c src/lyrics_handler.c $(LDFLAGS) $(AUDIO_LIBS) $(JSON_LIBS) -o "$$binary" && "$$binary"

test-radio-search:
	@binary=$$(mktemp); trap 'rm -f "$$binary"' EXIT; \
	$(CC) $(CPPFLAGS) $(CFLAGS) -Isrc $(JSON_CFLAGS) tests/radio_search_check.c src/radio_search.c src/radio_stations.c $(LDFLAGS) $(JSON_LIBS) -lsqlite3 -o "$$binary" && "$$binary"

IMPORT_PACKAGES = libcurl libxml-2.0

jukebox-add: tools/add_song.c tools/genius.c tools/genius.h src/database.c src/database.h src/lyrics_handler.c src/lyrics_handler.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(shell pkg-config --cflags $(IMPORT_PACKAGES)) tools/add_song.c tools/genius.c src/database.c src/lyrics_handler.c $(LDFLAGS) $(LDLIBS) $(shell pkg-config --libs $(IMPORT_PACKAGES)) -o $@

add-song add-songs: jukebox-add
	./jukebox-add --db "$(DB)"
