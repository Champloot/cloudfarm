# make && ./potion   (or: make chain && ./chain)
CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra

# raylib: from pkg-config (the Nix dev shell provides it), or pass both:
#   make RAYLIB_CFLAGS=-I/path/to/raylib/src RAYLIB_LIBS="/path/libraylib.a -lGL -lm -lpthread -ldl -lrt -lX11"
RAYLIB_CFLAGS ?= $(shell pkg-config --cflags raylib 2>/dev/null)
RAYLIB_LIBS   ?= $(shell pkg-config --libs raylib 2>/dev/null || echo -lraylib -lGL -lm -lpthread -ldl -lrt -lX11)

all: dye sixshot ship potion chain

dye: src/dye.c src/sound.h
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ src/dye.c $(RAYLIB_LIBS) -lm

sixshot: src/sixshot.c src/screen.h src/sound.h assets/common.txt
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ src/sixshot.c $(RAYLIB_LIBS) -lm

ship: src/ship.c src/keyboard.c src/screen.h src/sound.h
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ src/ship.c src/keyboard.c $(RAYLIB_LIBS) -lm

potion: src/potion.c src/screen.h src/sound.h assets/words.txt
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ src/potion.c $(RAYLIB_LIBS) -lm

chain: src/game.c src/screen.h src/sound.h src/words.h
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ src/game.c $(RAYLIB_LIBS) -lm

clean:
	rm -f chain potion ship sixshot dye

.PHONY: all clean
