# Quake 2 — vanilla reference

## Purpose

This directory is a **reference copy of the original Quake II (1997) at its last version: id's 3.21
GPL source release (2001), which holds every fix of the last point release, 3.20 (Dec 1998)**.
Use it to check how the original game does things, and how it looks and behaves: engine, both
renderers, game DLL logic (monsters, weapons, items, triggers), networking, menus, file formats.
Its value depends on it staying vanilla:

- **Do not "improve" the engine or the game code.** No gameplay or bug fixes, no renderer upgrades,
  no new features, no modernised defaults. Answer "how does Quake 2 do X" from the code as id wrote it.
- The only acceptable changes are those needed to compile and run on modern macOS and Linux:
  platform layer, 64-bit correctness, compiler fixes. Keep them minimal and comment them.
  Add any new deviation to the list below.
- When you cite behavior, cite file and function (e.g. `Quake-2/game/p_weapon.c:Weapon_Generic`).

## Layout

```
quake2/
  Makefile           make / make data / make run / make clean  (wraps Quake-2/Makefile.sdl, installs binaries here)
  run.sh             starts ./quake2 (builds first if missing); extra args are passed through
  tools/agentshot.py automation: place player, screenshot, fps/render stats (see Agent tooling)
  .github/workflows/build.yml  CI: compile on Linux (gcc, clang, x86_64 + aarch64) and macOS; no game data
  quake2             built engine executable
  ref_gl.dylib       OpenGL renderer (dlopen'd; ref_gl.so on Linux)
  ref_soft.dylib     software renderer (ref_soft.so on Linux)
  xatrix/, rogue/    the mission packs: built game module + the pack's pak0.pak (local only, git-ignored)
  baseq2/            game data: local only, git-ignored, NEVER commit or publish
    pak0-3.pak       registered Quake 2 data (demos/demo1.dm2, demo2.dm2 are in pak0)
    game.dylib       built game module (from Quake-2/game/; game.so on Linux)
    music/trackNN.ogg  soundtrack (stands in for CD audio)
    players/, video/   player models/skins, cinematics (.cin)
    agent/           scratch cfgs written by tools/agentshot.py
  Quake-2/           id's 3.21 source (q2source-3.21.zip, 2001-12-22) + SDL2 port
    sdl/             new SDL2 platform layer (macOS and Linux) and agent commands (all new code lives here)
    Makefile.sdl     build file for this port (detects Darwin/Linux); objects in Quake-2/build-darwin/
                     or Quake-2/build-linux/
    client/ server/ qcommon/ game/ ref_gl/ ref_soft/   engine, game and renderers
    ctf/             Threewave CTF game source: reference only, NOT built
    xatrix/ rogue/   the mission packs' game source (The Reckoning, Ground Zero; id's 3.20 release,
                     GPL v2 as id's other game code), built as xatrix/game.so and rogue/game.so
    linux/ win32/ irix/ solaris/ rhapsody/   id's original platform layers (reference, unchanged
                     except as listed below; linux/net_udp.c, linux/glob.c and linux/qgl_linux.c are used)
```

## Game data (never committed)

The repository contains **source code only**. Paks, music, videos, player models, the built
binaries and everything the game writes (config.cfg, saves, screenshots) are git-ignored
(`.gitignore` ignores the whole top-level `baseq2/`). Never add them, not even with
`git add -f`. Check `git status` before committing. To set up a checkout from your own install:

```
make data                          # GAMEDIR defaults to ~/Games/Quake 2
make data GAMEDIR="/path/to/Quake 2"
```

This copies `baseq2/pak*.pak`, `music/`, `players/` and `video/`. On this machine the original
install is `~/Games/Quake 2`: a Windows install with the xatrix, rogue, ctf, zaero, smd and jugfull
mods. Only `baseq2` is used here; its custom `maps/*.bsp` are not copied.

Without the full game (e.g. in the cloud or CI), use the freely redistributable **Quake 2 demo**
(`q2-314-demo-x86.exe`, a self-extracting zip; mirrors: archive.org,
`ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/quake2/`). Its `Install/Data/baseq2/pak0.pak`
goes into `baseq2/` (git-ignored like all data); never commit it either:

```
unzip -j q2-314-demo-x86.exe 'Install/Data/baseq2/pak0.pak' -d baseq2/
```

The mission packs: copy each pack's `pak0.pak` into `xatrix/` (The Reckoning) or `rogue/`
(Ground Zero) beside the built `game.so`; `tools/agentshot.py --game xatrix --map xswamp ...`
plays one (the vanilla `+set game xatrix`, baseq2 underneath).

The demo pak has the maps `demo1`, `demo2`, `demo3` (no `base1`) and the demo `q2demo1.dm2`
(`tools/agentshot.py --map demo1 ...`, `--demo q2demo1`).

## Build and run

macOS: Homebrew `sdl2` (and `sdl2_mixer` for music; it is detected with pkg-config).
Linux (Debian/Ubuntu; x86_64 and aarch64, gcc or clang):

```
sudo apt install build-essential libsdl2-dev libsdl2-mixer-dev zlib1g-dev libgl-dev
```

Flags come from `sdl2-config` and `pkg-config` (SDL2_mixer is optional, zlib). Shared libraries
are `.dylib` on macOS and `.so` on Linux; below, `.dylib` stands for either.

```
make                                   # build quake2, ref_gl.dylib, ref_soft.dylib, baseq2/game.dylib
make CC=gcc                            # pick the compiler (Linux: gcc or clang)
make run                               # build if needed, then play (fails if baseq2/pak0.pak is missing)
make run ARGS="+map base1"             # pass engine args
./run.sh +set vid_ref soft             # software renderer (default is gl)
./run.sh +set timedemo 1 +demomap demo1.dm2   # prints "N frames, S seconds: F fps"
```

- Default mode is 640x480 windowed (`gl_mode 3` / `sw_mode`, video menu). The software renderer
  is limited to 1600x1200 (`MAXWIDTH`/`MAXHEIGHT` in `ref_soft/r_local.h`).
- Cmd/Alt+Enter toggles fullscreen; Cmd+Q quits (macOS); `` ` `` opens the console.
- `baseq2/config.cfg` is written on quit. Delete it to get the defaults back. `agent_quit` does not write it.
- The OpenGL renderer looks dark. That is original behavior on non-Windows platforms (no hardware
  gamma); raise `intensity` / `gl_modulate` if needed.

## Agent tooling

Use this to look at how the original game renders a place, or to measure it.
`screencapture` does not work from the agent sandbox, so always use these tools.

Headless Linux (no X/Wayland display): the software renderer runs without a display
(`agentshot.py` sets `SDL_VIDEODRIVER=offscreen` when neither `DISPLAY` nor `WAYLAND_DISPLAY`
is set; `SDL_VIDEODRIVER=dummy` also works). Without `--renderer`, the tool picks `gl` when there
is a display and `soft` when there is none, and says so on stderr. The GL renderer needs an X
server: with `--renderer gl` and no display the tool runs the engine under `xvfb-run` by itself
(Mesa llvmpipe; packages `xvfb xauth libgl1-mesa-dri`).
The interface is the same as in the Quake 1 reference (`../quake`).

### tools/agentshot.py (start here)

```
tools/agentshot.py --map base1 --out /tmp/q2/base1
tools/agentshot.py --map base1 --pos 128 -320 24 --angles 0 135 0 --weapon railgun \
    --pause --bench 120 --out /tmp/q2/shot
tools/agentshot.py --map base1 --pos 40 -230 24 --angles 10 135 0 --renderer soft --width 800 \
    --nohud --cmd "cl_gun 0" --out /tmp/q2/x
tools/agentshot.py --demo demo1 --out /tmp/q2/demo1        # timedemo fps + a mid-demo screenshot
tools/agentshot.py --map base1 --skill 1 --fixed --ents 0,3 --ents-filter monster_ --out /tmp/q2/e
    # /tmp/q2/e.ents.0.json (first frame) and /tmp/q2/e.ents.3.json (level time 3 s)
```

The script runs a hidden window (`--show` to see it) with sound off (`--sound` turns it on).
It waits until the map is loaded and the console has retracted, then:

1. enables god and notarget (`--no-god`, `--no-notarget` to skip)
2. gives the weapon and ammo (`give <item>`, `give ammo`), then selects it (`use <item>`)
3. runs `setpos`, then any `--cmd` lines
4. waits `--settle` frames (default 90: a weapon switch takes about 0.8 s, the server runs at 10 Hz)
5. runs `setpos` again and, with `--pause`, pauses the world 2 frames later (hides the pause plaque)
6. measures `--bench` frames (default 60), captures the screenshot, and quits

Outputs: `<out>.png` (native engine resolution: the GL back buffer, or the software renderer's
8-bit frame through the palette), `<out>.json` and `<out>.log` (engine stdout). The JSON is also
printed to stdout. Exit code 0 means success. A run takes about 3 s.

- Weapons: `blaster shotgun supershotgun machinegun chaingun grenadelauncher rocketlauncher
  hyperblaster railgun bfg grenades`, or the bind keys `1`–`9`, `0` (BFG), or
  `bl sg ssg mg cg gl rl hb rg`, or the item name (`"Rocket Launcher"`).
- `--game xatrix|rogue`: a mission pack (`+set game`), its maps and its game module; `agent_ents`
  reads that module's edicts through its own copy of `agent_game.c` (below). `--game <mod>` runs a
  mod's folder beside baseq2 holding its own `game.so`; `agent_ents` then writes only what the
  server shares with any game (`"source": "engine"`, below).
- Other options: `--renderer gl|soft` (default gl, soft without a display), `--width/--height` (default 640x480, any size
  via a custom mode), `--skill 0-3`, `--fov`, `--nohud`, `--timeout`.
- Observing outcomes (numbers, not pictures):
  - `--ents T[,T...]`: at each level time T (seconds; `0` = the first frame of the level) write
    `<out>.ents.<T>.json` (the `agent_ents` format below; T printed with `%g`, so `3` not `3.0`).
    `--ents-filter PREFIX` keeps only classnames starting with PREFIX (e.g. `monster_`). The run
    quits once the last dump is written; the result JSON lists them under `ents`. Not with `--pause`
    (a paused world's clock stops).
  - `--shot-at T`: take the screenshot at level time T with the world running (instead of after the
    bench). Not with `--pause`.
  - `--fixed [MS]`: every engine frame advances exactly MS milliseconds (default 10), through the
    vanilla `fixedtime` cvar, so a run repeats exactly (same inputs, same dumps); without it the
    frame times follow the wall clock and runs differ. The level then runs faster than real time
    on a fast machine. The result JSON gets `fixedtime_ms`.
  - The first frame of a level is at level time **0.2 s** (the server runs the game twice while
    spawning, before the first client frame); the level clock moves in 0.1 s server frames.
  - god and notarget stay on by default (`--no-god`, `--no-notarget`): monsters ignore the player.
- `--pos` is the player **origin**; the eye is origin + 22 z when standing (`state.eye` in the JSON).
- `--angles` is pitch yaw roll in degrees: pitch > 0 looks **down**, yaw 0 = +X, 90 = +Y.
  Angles go through the protocol as 16-bit shorts (`ANGLE2SHORT`, 360/65536 degrees), so they come
  back almost exact (-14.996 for -15). Pitch is clamped to ±89 by `qcommon/pmove.c:PM_ClampAngles`.
- `--fov` above 90 hides the gun model: that is vanilla (`client/cl_ents.c:CL_AddViewWeapon`).
- Find coordinates with `getpos` in the console, or read `state.setpos` from a previous run's
  JSON: it is a ready-to-paste `setpos` line. The default spawn of base1 is `128 -320 24`, yaw 135.
  A point outside the map shows up as `view_contents` 1 (solid) and `view_cluster` -1.

JSON fields:
- `bench.fps`: real frame rate. It is **capped at 90** by `cl_maxfps` (`client/cl_main.c:CL_Frame`),
  which is vanilla. The tool turns vsync off (`gl_swapinterval 0`) so it is not capped by the display.
- `bench.fps_uncapped`: 1000 / (render_ms + present_ms).
- `bench.frame_ms`, `bench.render_ms` and `bench.present_ms`: avg/min/max. `render_ms` runs from the
  renderer's `BeginFrame` to `EndFrame` (3D view + 2D). With GL that is CPU time to issue the
  commands; the GPU finishes inside `present_ms` (`SDL_GL_SwapWindow`). With soft, `present_ms` is
  palette conversion + SDL.
- `bench.per_frame_avg` / `per_frame_max`: entities, dlights and particles in the refdef, plus the
  renderer's counters. GL: `brush_polys`, `alias_polys`, `visible_textures`, `visible_lightmaps`
  (what `r_speeds 1` prints). Soft: `polys`, `drawn_polys`, `whole_polys`, `faceclip`, `alias_models`,
  `edges`, `surfaces`, `surfcache_builds` (`c_surf`), `out_of_surfaces`, `out_of_edges`.
- `state`: the player **in the captured frame** (`agent_capture`'s state file; `bench_state` holds the
  same fields at the end of the bench): map, levelname, origin, eye, angles, `setpos`, weapon (and weapon_model), health, armor,
  ammo (current weapon only; Quake 2 sends no per-type ammo stats), frags, skill, time, paused,
  view leaf/cluster/area/contents, resolution, refdef rect, fov, viewsize, hud, renderer.
- Demo mode writes `{"timedemo": {demo, frames, seconds, fps}, "screenshot", "log"}`.

### Console commands (sdl/agent.c; not in vanilla Quake 2)

| Command | Effect |
|---|---|
| `setpos x y z [pitch yaw roll]` | Teleport the local player (needs a local server). Sets the entity origin and `ps.pmove` origin, zeroes `ps.pmove.velocity` and `delta_angles`, sets `PMF_TIME_TELEPORT` like a teleporter, and points the client view. The game's private `ent->velocity` is not reset. |
| `getpos` | Print the current position as a `setpos ...` line. |
| `agent_when_ready <cmds>` | Run `<cmds>` once the client is active, the level is drawn, the console has retracted, and `agent_settle` (default 10) frames have passed. |
| `agent_sleep <frames> <cmds>` | Run `<cmds>` after N presented frames. Quote multiple commands: `agent_sleep 10 "give Railgun; use Railgun"`. |
| `agent_capture <file.png> [state.json]` | Write the next finished frame as a PNG at native resolution (`.bmp` also works); with a second path, also write the state JSON (`{"state": {...}}`) of that same frame. |
| `agent_bench <frames> <file.json>` | Measure the next N frames and write bench + state JSON (also prints a summary line). |
| `agent_info [file.json]` | Write the state JSON (or print to stdout) and print a `setpos` line. |
| `agent_key <key>` | Press and release a key (key names as for `bind`: `ESCAPE`, `ENTER`, `MOUSE1`, ...), as if typed (`client/keys.c:Key_Event`). |
| `agent_quit` | Exit immediately: no `config.cfg` write. |
| `agent_ents <file.json> [prefix]` | Write every in-use game edict (only those whose classname starts with `prefix`, if given) as JSON and print `agent_ents: N entities -> file`. Read-only. Shape below. A mod's own game library (no agent code): the fields the server shares (`"source": "engine"`, below). |
| `agent_at <seconds> <cmds>` | Run `<cmds>` once the game's level time reaches `<seconds>` (checked after every engine frame; fires at once if already past). Up to 32 pending, run in the order queued. Can be queued before `map`: `+agent_at 0 "agent_ents /tmp/e.json"` fires on the level's first frame. Quote multiple commands. |
| `agent_hud 0\|1` | Hide/restore the status bar by clearing the client's copy of `CS_STATUSBAR` (vanilla Quake 2 has no `viewsize` above 100). |
| `agent_loadtimes 0\|1` | GE timing addition. With 1, the first frame drawn in a newly loaded map prints the map's load by stage, in ms: `load: <stage> <ms> ms <count>x` and `load: total`. Stages: `sv.start`, `sv.world` (the collision map), `sv.inline`, `sv.spawn` (the game's entities), `sv.settle` (two game frames, baselines), `cl.serverdata`, `cl.connect` (until the server's precache command: configstrings and baselines at 10 Hz), `cl.precache` (the file checks), `cl.sounds`, `cl.prep`, `cl.world` (the renderer's map), `cl.pics`, `cl.models`, `cl.images`, `cl.skins`, `cl.sky`, `cl.end`, `cl.screen`, `frame.first`. Set it before the map loads: `./quake2 +set vid_hidden 1 +set s_initsound 0 +set agent_loadtimes 1 +map base1 +agent_when_ready agent_quit`. A demo's load starts at `cl.serverdata`. |
| `+set vid_hidden 1` | Create the window hidden; rendering and capture still work. |
| `gl_mode -1` / `sw_mode -1` | Custom mode: `vid_customwidth` x `vid_customheight`. |

`agent_ents` JSON: `{"map", "skill", "time" (level time, s), "source", "entities": [{"num" (edict number),
"classname", "targetname", "target", "model" (strings or null), "origin", "angles", "mins", "maxs",
"velocity" ([x,y,z]), "health", "max_health", "takedamage", "deadflag", "movetype", "solid",
"flags" (number), "onground" (bool), "groundentity" (edict number or -1; 0 is the world),
"waterlevel", "frame", "nextthink" (level time, s), "enemy" (edict number or -1), "spawnflags"}]}`.
Floats are written with 9 significant digits, so they round-trip exactly. `"source"` is `"game"`
when the edicts were read with the game's own layout (baseq2 and the mission packs).

**Any mod (`"source": "engine"`).** A mod's own `game.so` (built from another tree, so it lacks
`Agent_Module_WriteEnts`, and its `edict_t` past the head the server knows is its own layout) gets
only what the server shares with every game (`game/game.h`: `edict_t` up to `owner`, a client's
`player_state_t`, the client slots), with the same keys: num, model (a brush model's `*N`), origin,
angles, mins, maxs, solid, frame, and for clients (classname `player`) velocity
(`ps.pmove.velocity` / 8), health (`STAT_HEALTH`) and onground (`PMF_ON_GROUND`). The rest is
`null`. `time` is the game's `level.time` when the library exports `level`, else the server's frame
count plus the two frames the map load runs (0.1 s each), which is the same number; `agent_at`
uses it too. A prefix filter can only match `player`. Checked with baseq2's library run as a mod:
every non-null field matched the full dump on base1 (358 edicts), the engine clock too.

Vanilla commands that are useful here: `god`, `notarget`, `noclip`, `give <item>|all|ammo|health`,
`use <item>`, `map`, `skill`, `pause` (`scr_showpause 0` hides the plaque), `fov`, `cl_gun 0`,
`crosshair`, `r_speeds 1`, `timedemo 1` + `demomap demo1.dm2`, `screenshot` (writes
`baseq2/scrnshot/quakeNN.tga`/`.pcx`).

You can also drive the engine by hand:
`./quake2 +set vid_hidden 1 +set s_initsound 0 +map base1 +agent_when_ready exec agent/x.cfg`.
Write the cfg into `baseq2/agent/`, and end it with `agent_quit`. Command-line text and cfg files
have no length problem, but a single token (e.g. an alias body in quotes) is cut at 128 characters
(`MAX_TOKEN_CHARS`), so chain cfg files instead of long aliases. The engine also refuses more than 50 command-line arguments (`MAX_NUM_ARGVS`;
it crashes on the way out), so put long setups (many `agent_at` lines) in a cfg and `+exec` it. Always make sure no `quake2`
process is left running (`pkill -x quake2`).

### The same in every reference (`../quake`, `../quake2`, `../quake3`, `../rtcw`)

The four reference repos keep one agent interface; this table is the same in each AGENTS.md, so keep
them in step when one changes. Where a game differs, the cell says how.

| Piece | Quake | Quake II | Quake III | RtCW |
|---|---|---|---|---|
| `agentshot.py` map run: `--map --pos --angles --weapon --skill --fov --nohud --settle --bench --pause --cmd --width --height --show --sound --timeout --out` | yes | yes | yes (`--skill` is the bots' skill) | yes |
| `--demo` (timedemo + a capture) | yes | yes | yes | yes |
| `--game` (a mission pack or mod beside the base folder) | `-game` | `game` | `fs_game` | `fs_game` |
| `--ents`, `--ents-filter`, `--shot-at` (game time, s) | `sv.time` (map loads at 1.2) | level time (first frame 0.2) | since map start | since map start |
| `--fixed` (runs repeat byte for byte) | `-agentstep` + 1/72 s | `fixedtime` MS | `-agentstep` MS | `-agentstep` MS |
| `agent_ents` under a mod's own game code (`"source"`: `"game"` = every field, `"engine"` = only what the engine shares with any game, the rest `null`) | every field in every mod (`entvars_t` is the same in every progs.dat) | mission packs: every field (their library has the agent code); other mods: `"engine"` | Team Arena: every field (its qagame is built from this source); other mods: `"engine"` | other mods: `"engine"` |
| `state` = the screenshot's frame, `bench_state` = end of the bench | yes | yes | yes | yes |
| Headless Linux with no display | software and GL run (SDL offscreen) | soft runs offscreen; GL starts `xvfb-run` itself | starts `xvfb-run` itself | starts `xvfb-run` itself |
| Commands `setpos getpos agent_when_ready agent_sleep agent_capture <png> [state.json] agent_bench agent_info agent_quit agent_ents agent_at agent_key agent_loadtimes` | yes | yes | yes | yes |
| Pausing the world | vanilla `pause` (`pausable 1`) | vanilla `pause` | `agent_pause` | `agent_pause` |
| Hiding the HUD | vanilla `viewsize 120` | `agent_hud 0` | vanilla `cg_draw2D 0` | vanilla `cg_draw2D 0` |
| Game-specific extras | `--renderer soft\|gl` | `--renderer soft\|gl` | `--bots`, `--gametype`, `--maxfps`, `--windowed` | `--mp --team --class`, `--save/--load`, `agent_pregame`, `agent_team`, `--maxfps`, `--windowed` |

## Deviations from upstream id source

To see the exact edits, diff against the pristine 3.21 import (the commit "chore: import id's Quake
II 3.21 GPL source release"). History: `git log` starts with id's GitHub tree (id-Software/Quake-2
372afde), which is the 3.19 code (`VERSION 3.19`); 3.21 replaced it because 3.19 lacks the 3.20
point release's fixes (spawn view angles, intermission joins, `needpass`, railgun through gibs, the
F-keys in demos, ...; `Quake-2/3.20_Changes.txt`, `3.21_Changes.txt`). The source zip and every
point release are archived at https://github.com/Jason2Brownlee/Quake2OfficialArchive (`bin/`).
The game data matches 3.20: its `pak2.pak` is the 45 KB one (3.19's patch shipped a 2.7 MB one).

Platform layer (new files in `Quake-2/sdl/`, replacing the `linux/` equivalents; one code base for
macOS and Linux, built by `Quake-2/Makefile.sdl`):
- `sys_sdl.c` (main, timing, game module loading `game.dylib`/`game.so`, chdir to the executable's
  directory via `_NSGetExecutablePath` or `/proc/self/exe`), `q_shsdl.c` (hunk memory).
- `vid_so.c` (renderer loading `ref_*.dylib`/`ref_*.so`, mode handling) and `vid_menu.c`.
- `in_sdl.c` (keyboard/mouse; mouse captured while playing, free in menus/console when windowed).
- `gl_sdl.c` (GLimp_*: SDL OpenGL 2.1 compatibility context; also `glw_state` and id's
  `Fake_glColorTableEXT` from `linux/gl_glx.c`, which is not built). QGL is id's `linux/qgl_linux.c`
  with `USE_SDL` edits: no GLX, the GL 1.1 entry points come from the system GL `ref_gl` links
  (`dlopen("libGL.so.1")`, OpenGL.framework on macOS) instead of the library `gl_driver` names, and
  `qwglGetProcAddress` is `SDL_GL_GetProcAddress`. As in 3.21 on every platform, `ref_gl/gl_rmain.c:R_Init`
  then uses the GL extensions the driver has (`GL_ARB_multitexture`, `GL_EXT_compiled_vertex_array`,
  `GL_EXT_point_parameters`; Mesa lists them all). 3.21 also sets `gl_finish 1` on Linux (vanilla).
- `rw_sdl.c` (SWimp_*: 8-bit buffer + palette for the software renderer, presented through SDL's
  OpenGL render driver with vsync off, like the original's immediate `XPutImage`; without a GL-capable
  display, e.g. `SDL_VIDEODRIVER=offscreen`/`dummy`, SDL falls back to its software renderer), `sdl_ref.h`.
- `snd_sdl.c` (SNDDMA_* over SDL audio), `cd_sdl.c` (`CDAudio_*` plays `baseq2/music/trackNN.ogg` via SDL_mixer).
- `sdl/include/GL`: GL header shims (`<OpenGL/gl.h>` on macOS, the system `<GL/gl.h>` on Linux; GLU is
  included but unused, so Linux needs no GLU package).
- No x86 assembly (`-DC_ONLY`). The C fallbacks are id's own.

Agent tooling (debug aids, not original; none of it changes game or renderer behavior):
- `agent.c` (commands above), `agent_sv.c` (server side of `setpos`/`getpos`, the game's edict
  list for `agent_ents`), `agent_game.c` (`agent_ents`/`agent_at`: compiled with the game's own
  `game/g_local.h` to read the edicts the unmodified game module gave the server, and its
  exported `level` for the level time; read-only), `agent_ref.c`
  (linked into both renderers: PNG/BMP capture, renderer counters via the `agent_rstats` cvar while
  `agent_stats` is 1).
- `agent_game.c` is also built into each mission pack's game module (`-DAGENT_IN_GAME`, against
  that pack's `g_local.h`, exporting `Agent_Module_WriteEnts`/`Agent_Module_LevelTime`); `agent.c`
  uses the module's copy when the loaded module has one, since a pack's edicts differ from baseq2's.
  A mod's own library has neither, so `agent_sv.c:Agent_SV_WriteSharedEnts` writes the shared
  fields and `Agent_SV_LevelTime` gives the level time when the library doesn't export `level`.
- `sys_sdl.c` calls `Agent_Init` in `Sys_Init` and `Agent_Frame` after every `Qcommon_Frame`,
  and adds `Sys_GameSymbol` (dlsym into the loaded game module) for `agent_game.c`.
- `vid_so.c` wraps the renderer's `BeginFrame`/`RenderFrame`/`EndFrame` to time frames, and adds
  custom mode -1 (`vid_customwidth`/`vid_customheight`); `vid_menu.c` maps it to a valid menu entry.
- `gl_sdl.c`/`rw_sdl.c`: capture and counters at `EndFrame`, `vid_hidden`.
- No id file was changed for the tooling, except the GE timing addition below.
- GE timing addition (map-load stages, `agent_loadtimes`): `Agent_LoadStage` in `sdl/agent.c`, its prototype in `qcommon/qcommon.h`, and one-line calls marked `// GE timing addition` in `server/sv_init.c` (`SV_SpawnServer`), `client/cl_parse.c` (`CL_ParseServerData`), `client/cl_main.c` (`CL_RequestNextDownload`, `CL_Precache_f`) and `client/cl_view.c` (`CL_PrepRefresh`). They read the clock only; game behaviour is unchanged.

Mission packs (`xatrix/`, `rogue/`; imported unchanged in their own commit, then):
- The same 64-bit and compiler fixes as `game/`: `FOFS`/`STOFS`/`LLOFS`/`CLOFS` use `offsetof`;
  armor index statics made global (`g_items.c`); `extern void SP_monster_makron`; the
  `q_shared.h` includes and the `true`/`false` undef.
- `rogue/g_local.h`: `<nan.h>` (IRIX) replaced by `<math.h>`, and `_isnan` is `isnan` (the shipped
  Windows build's `_isnan`; the old non-Windows `(a)==NAN` was never true).
- `rogue/m_flyer.c`: `flyer_blocked` returns `qboolean`, not `int`, the type of the `blocked` slot it
  fills (clang refuses the mismatched function pointer).
- Functions that end without a `return` are left as shipped (`-Wno-return-type` for the packs).
- `rogue/m_move2.c` (an older copy of `m_move.c` shipped beside it) is not built.

Engine/game edits:
- `ref_gl/qgl.h`: no GLX under `USE_SDL`, and the qgl_linux.c declarations on macOS too; `#undef GL_TEXTURE0`/`GL_TEXTURE1` (system GL headers define them; 3.21 uses them
  as variables); `ref_gl/gl_rmain.c`: `Fake_glColorTableEXT` cast to `qglColorTableEXT`'s type (clang).
- 64-bit fixes: `FOFS`/`STOFS`/`LLOFS`/`CLOFS` (`game/g_local.h`) and `STRUCT_FROM_LINK`
  (`server/sv_world.c`) use `offsetof`; pointer compares in `client/cl_scrn.c`; aligned casts in
  `ref_soft/r_edge.c`; surface cache blocks pointer-aligned (`ref_soft/r_surf.c`).
- `qcommon/md4.c`: `UINT4` is `unsigned int` on 64-bit hosts (was `unsigned long`, 8 bytes): the map
  checksum came out wrong, so joining any server ended in "Local map version differs from server".
- `game/q_shared.c` (and `xatrix/`, `rogue/`): `Info_RemoveKey` moves the text with `memmove`; `strcpy` on
  overlapping text scrambled the player's settings sent to a server.
- `server/sv_init.c:SV_Map`: `strcpy(level, level+1)` (overlapping, aborted under macOS
  `_FORTIFY_SOURCE` on New Game / `gamemap "*..."`) → `memmove`.
- `server/sv_ents.c`: fat PVS merge uses `int` instead of `long` (8-byte `long` overran the buffer).
- `ref_soft/r_poly.c`: `sizeof(pv)` → `sizeof(*pv)` (vertex stepping was wrong with 8-byte pointers).
  **Behavioral deviation:** `R_PolygonScanLeftEdge` now clamps vertices to the view rectangle,
  like the right edge does, and `R_PolygonDrawSpans` returns on an empty span list, to avoid a span
  overflow crash on ARM. Translucent/poly rendering at screen edges may differ marginally from the original.
  `R_PolygonScanRightEdge` writes no span count past the spans `R_PolygonScanLeftEdge` filled in:
  a polygon that is a hair non-convex (a right-edge vertex a fraction of a row above the one before
  it, as xatrix's xswamp water has) made it scan one row twice and end one span past them, and
  `R_PolygonDrawSpans` then drew a span read from uninitialized stack (a segfault in
  `--game xatrix --map xswamp` with the software renderer). Every span the original draws from
  initialized data is drawn the same.
- `client/snd_dma.c`: **default `s_khz` is 22 (original: 11).** For original-sounding mixing use `+set s_khz 11`.
- `ref_gl/gl_rmain.c`: `gl_config.allow_cds = true` so `vid_fullscreen 1` works at startup
  (an original bug on non-Windows).
- `client/ref.h`, `ref_soft/r_main.c`, `r_local.h`: renderer `Init` returns `int` (-1 on failure).
- Compiler fixes: missing return values (`client/menu.c`, `ref_gl/gl_image.c`, `ref_gl/gl_rmain.c`,
  `linux/net_udp.c`), missing prototypes and includes (`game/q_shared.h`, `game/m_boss31.c`,
  `linux/net_udp.c`), armor index statics made global (`game/g_items.c`), `qcommon/qcommon.h`
  BUILDSTRING/CPUSTRING for macOS and CPUSTRING `x86_64`/`aarch64` for Linux (version string only).

## Where things are

| Area | Files |
|---|---|
| Main loop, cvars, commands, filesystem (pak) | `qcommon/common.c`, `cvar.c`, `cmd.c`, `files.c` |
| Network protocol / delta compression | `qcommon/net_chan.c`, `qcommon/qcommon.h`, `client/cl_ents.c`, `server/sv_ents.c` |
| Player movement (shared client/server) | `qcommon/pmove.c` |
| Collision / BSP | `qcommon/cmodel.c`, `server/sv_world.c`, `qcommon/qfiles.h` (file formats) |
| Server | `server/sv_main.c`, `sv_game.c` (game import/export), `sv_init.c`, `sv_send.c`, `sv_user.c` |
| Client / prediction / effects | `client/cl_main.c`, `cl_parse.c`, `cl_pred.c`, `cl_view.c`, `cl_fx.c`, `cl_tent.c`, `cl_newfx.c` |
| HUD / menus / console | `client/cl_scrn.c` (status bar layout: `SCR_ExecuteLayoutString`), `cl_inv.c`, `menu.c`, `console.c`, `keys.c` |
| Cinematics | `client/cl_cin.c` |
| Sound | `client/snd_dma.c`, `snd_mix.c`, `snd_mem.c` |
| Game logic (game.dylib / game.so) | `game/g_*.c` (entities, items, combat, triggers, AI in `g_ai.c`), `p_*.c` (player: weapons, view, HUD stats), `m_*.c` (monsters, one per type) |
| Shared types / API | `game/q_shared.h`, `game/game.h`, `client/ref.h` (renderer API) |
| OpenGL renderer | `ref_gl/gl_rmain.c`, `gl_rsurf.c` (lightmaps), `gl_mesh.c`, `gl_image.c`, `gl_model.c`, `gl_warp.c` (sky, water) |
| Software renderer | `ref_soft/r_main.c`, `r_bsp.c`, `r_edge.c`, `r_surf.c`, `r_alias.c`, `r_poly.c`, `r_scan.c` |
