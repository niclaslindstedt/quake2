#!/bin/sh
# Launch Quake 2 (id Software GPL source, SDL2 port for macOS and Linux). Extra args go to the engine,
# e.g.  ./run.sh +set vid_ref soft   or   ./run.sh +map base1
cd "$(dirname "$0")" || exit 1
[ -x ./quake2 ] || make || exit 1
exec ./quake2 "$@"
