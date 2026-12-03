# cloudfarm: make && ./cloudfarm
CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra
LIBS    = -lncursesw -lm

cloudfarm: src/cloudfarm.c src/words.h
	$(CC) $(CFLAGS) -o $@ src/cloudfarm.c $(LIBS)

test: cloudfarm
	python3 tests/smoke_test.py

clean:
	rm -f cloudfarm

.PHONY: test clean
