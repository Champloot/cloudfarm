# make && ./potion   (or: make chain && ./chain)
CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra

# raylib: from pkg-config (the Nix dev shell provides it), or pass both:
#   make RAYLIB_CFLAGS=-I/path/to/raylib/src RAYLIB_LIBS="/path/libraylib.a -lGL -lm -lpthread -ldl -lrt -lX11"
RAYLIB_CFLAGS ?= $(shell pkg-config --cflags raylib 2>/dev/null)
RAYLIB_LIBS   ?= $(shell pkg-config --libs raylib 2>/dev/null || echo -lraylib -lGL -lm -lpthread -ldl -lrt -lX11)

all: potion chain

potion: src/potion.c src/screen.h src/sound.h assets/words.txt
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ src/potion.c $(RAYLIB_LIBS) -lm

chain: src/game.c src/screen.h src/sound.h src/words.h
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ src/game.c $(RAYLIB_LIBS) -lm

clean:
	rm -f chain potion

.PHONY: all clean
