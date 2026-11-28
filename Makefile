# Quake 2 (id Software GPL release) -- SDL2 build for macOS and Linux, kept as a vanilla reference.
#   make              build quake2, ref_gl.$(SHLIBEXT), ref_soft.$(SHLIBEXT), baseq2/game.$(SHLIBEXT)
#                     (.dylib on macOS, .so on Linux)
#   make data         copy game data from your own Quake 2 install (GAMEDIR) into baseq2/
#   make run          build (if needed) and start the game
#   make clean        remove build output
# Pass engine arguments with ARGS, e.g.  make run ARGS="+map base1"
# Game data is copyrighted and is never part of this repository.

SRC      := Quake-2
MAKE_Q2   = $(MAKE) -s -C $(SRC) -f Makefile.sdl INSTALLDIR=$(CURDIR)
GAMEDIR  ?= $(HOME)/Games/Quake 2
ARGS     ?=

ifeq ($(shell uname -s),Darwin)
SHLIBEXT  = dylib
else
SHLIBEXT  = so
endif

all:
	$(MAKE_Q2) install

data:
	@mkdir -p baseq2
	@set -e; found=0; for p in "$(GAMEDIR)"/baseq2/pak*.pak; do \
		[ -f "$$p" ] || continue; found=1; echo "copy $$p"; cp -p "$$p" baseq2/; done; \
	[ $$found = 1 ] || { echo "no paks in $(GAMEDIR)/baseq2 (set GAMEDIR=...)"; exit 1; }
	@for d in music players video; do \
		if [ -d "$(GAMEDIR)/baseq2/$$d" ]; then mkdir -p baseq2/$$d; \
			cp -Rp "$(GAMEDIR)/baseq2/$$d/." baseq2/$$d/; echo "copy $$d/"; fi; done

run: all
	@[ -f baseq2/pak0.pak ] || { echo "baseq2/pak0.pak missing: run 'make data' (GAMEDIR=/path/to/Quake 2)"; exit 1; }
	./quake2 $(ARGS)

clean:
	$(MAKE_Q2) clean
	rm -f quake2 ref_gl.$(SHLIBEXT) ref_soft.$(SHLIBEXT) baseq2/game.$(SHLIBEXT)

.PHONY: all data run clean
