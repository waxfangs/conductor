.RECIPEPREFIX = >
CC     ?= gcc
CFLAGS ?= -O2
CFLAGS += -Wall -std=gnu99 $(shell sdl2-config --cflags)
LDLIBS  = $(shell sdl2-config --libs) -lm
ifeq ($(shell uname -m),aarch64)
CFLAGS += -mcpu=cortex-a53
endif

SRC = main.c composer.c scene.c midi.c recorder.c player.c

conductor: $(SRC) composer.h scene.h midi.h recorder.h player.h
> $(CC) $(CFLAGS) -o $@ $(SRC) $(LDLIBS)

port: conductor
> rm -rf dist && mkdir -p dist/ports/conductor
> cp Conductor.sh Conductor.sh.keys dist/ports/
> cp conductor controls.cfg README.txt dist/ports/conductor/
> chmod +x dist/ports/Conductor.sh dist/ports/conductor/conductor

clean:
> rm -rf conductor dist

.PHONY: port clean
