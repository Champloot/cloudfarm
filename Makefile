# make && ./potion   (or: make chain && ./chain)
CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra

# raylib: from pkg-config (the Nix dev shell provides it), or pass both:
#   make RAYLIB_CFLAGS=-I/path/to/raylib/src RAYLIB_LIBS="/path/libraylib.a -lGL -lm -lpthread -ldl -lrt -lX11"
RAYLIB_CFLAGS ?= $(shell pkg-config --cflags raylib 2>/dev/null)
RAYLIB_LIBS   ?= $(shell pkg-config --libs raylib 2>/dev/null || echo -lraylib -lGL -lm -lpthread -ldl -lrt -lX11)

all: lava dye sixshot ship potion chain

lava: src/lava.c src/sound.h
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ src/lava.c $(RAYLIB_LIBS) -lm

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
	rm -f chain potion ship sixshot dye lava

.PHONY: all clean web

# the browser build: make web EMSDK_RAYLIB=/path/to/raylib/src (raylib built with PLATFORM=PLATFORM_WEB)
EMSDK_RAYLIB ?= raylib/src
web: src/dye.c src/sound.h web/shell.html
	mkdir -p build/web
	emcc -O2 -std=c11 -Wall -DPLATFORM_WEB -I$(EMSDK_RAYLIB) -o build/web/index.html src/dye.c $(EMSDK_RAYLIB)/libraylib.a \
		-sUSE_GLFW=3 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1048576 \
		-sDEFAULT_LIBRARY_FUNCS_TO_INCLUDE='$$UTF8ToString,$$stringToUTF8,$$lengthBytesUTF8' -sEXPORTED_FUNCTIONS=_main,_malloc,_free -sEXPORTED_RUNTIME_METHODS=HEAPF32,HEAPU8 -Wno-unused-variable \
		--preload-file assets/DejaVuSansMono.ttf@assets/DejaVuSansMono.ttf \
		--preload-file assets/DejaVuSansMono-Bold.ttf@assets/DejaVuSansMono-Bold.ttf \
		--shell-file web/shell.html
	cp assets/DejaVu-LICENSE.txt itch/icon-64.png build/web/
	cd build/web && rm -f ../dyers-notebook-web.zip && zip -q ../dyers-notebook-web.zip index.html index.js index.wasm index.data DejaVu-LICENSE.txt icon-64.png

