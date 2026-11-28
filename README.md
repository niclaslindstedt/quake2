# Quake 2 for macOS (id Software GPL source)

Native macOS (Apple Silicon / x86_64) port of the original Quake 2 source code
released by id Software under the GPL (https://github.com/id-Software/Quake-2,
commit 372afde). The engine code in `Quake-2/` is unchanged except for 64-bit and
compiler fixes; the new platform layer lives in `Quake-2/macos/` (SDL2 video,
input, audio, OGG music as CD-audio replacement).

## Requirements

    brew install sdl2 sdl2_mixer

## Game data (not included)

The game data is copyrighted and not part of this repository. Copy it from your
own copy of Quake 2 (paks, music, players, video) into `baseq2/`:

    make data                            # from ~/Games/Quake 2
    make data GAMEDIR="/path/to/Quake 2"

## Build and run

    make        # builds quake2, ref_gl.dylib, ref_soft.dylib, baseq2/game.dylib
    make run    # builds if needed and starts the game (ARGS="+map base1")
    ./run.sh    # same as make run

OpenGL renderer is the default; use `+set vid_ref soft` (or the video menu) for
the software renderer. Cmd/Alt+Enter toggles fullscreen, Cmd+Q quits.

## Agent tooling

`tools/agentshot.py` runs the game hidden, places the player, captures a PNG and
writes fps/renderer statistics as JSON; see `AGENTS.md`.

    tools/agentshot.py --map base1 --pos 128 -320 24 --angles 0 135 0 --weapon railgun --pause --out /tmp/shot

## License

GPL v2 — see `LICENSE`.
