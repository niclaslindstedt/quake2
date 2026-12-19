# Quake 2 for macOS and Linux (id Software GPL source)

Native macOS (Apple Silicon / x86_64) and Linux (x86_64 / aarch64) port of the
original Quake 2 source code released by id Software under the GPL, at its last
version (3.21, `q2source-3.21.zip`; the 3.20 point release's fixes included). The engine code in
`Quake-2/` is unchanged except for 64-bit and compiler fixes; the new platform
layer lives in `Quake-2/sdl/` (SDL2 video, input, audio, OGG music as CD-audio
replacement) and is shared by both systems.

## Requirements

macOS:

    brew install sdl2 sdl2_mixer

Linux (Debian/Ubuntu; gcc or clang):

    sudo apt install build-essential libsdl2-dev libsdl2-mixer-dev zlib1g-dev libgl-dev

## Game data (not included)

The game data is copyrighted and not part of this repository. Copy it from your
own copy of Quake 2 (paks, music, players, video) into `baseq2/`:

    make data                            # from ~/Games/Quake 2
    make data GAMEDIR="/path/to/Quake 2"

For testing, the freely redistributable Quake 2 demo (`q2-314-demo-x86.exe`, a
self-extracting zip) works too: put its `Install/Data/baseq2/pak0.pak` into
`baseq2/` (maps `demo1`-`demo3`, demo `q2demo1.dm2`). Never commit any of it.

## Build and run

    make        # builds quake2, ref_gl, ref_soft and baseq2/game (.dylib on macOS, .so on Linux)
    make run    # builds if needed and starts the game (ARGS="+map base1")
    ./run.sh    # same as make run

OpenGL renderer is the default; use `+set vid_ref soft` (or the video menu) for
the software renderer. Cmd/Alt+Enter toggles fullscreen, Cmd+Q quits on macOS.

## Agent tooling

`tools/agentshot.py` runs the game hidden, places the player, captures a PNG and
writes fps/renderer statistics as JSON; see `AGENTS.md`. On a headless Linux
machine the software renderer needs no display, and with `--renderer gl` the tool
runs the engine under `xvfb-run` (Mesa llvmpipe) by itself.

    tools/agentshot.py --map base1 --pos 128 -320 24 --angles 0 135 0 --weapon railgun --pause --out /tmp/shot
    tools/agentshot.py --map demo1 --renderer gl --out /tmp/shot

## License

GPL v2 — see `LICENSE`.
