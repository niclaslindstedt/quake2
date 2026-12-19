#!/usr/bin/env python3.12
"""agentshot.py -- drive vanilla Quake 2 from scripts: load a map, place the player,
pick a weapon, take a screenshot and collect fps / renderer statistics.
Same interface as the Quake 1 tool (quake/tools/agentshot.py).

Examples
  tools/agentshot.py --map base1 --out /tmp/base1
  tools/agentshot.py --map base1 --pos 128 -320 24 --angles 0 135 0 --weapon railgun \\
      --pause --bench 120 --out /tmp/shot
  tools/agentshot.py --map base1 --renderer soft --width 800 --height 600 --nohud --out /tmp/x
  tools/agentshot.py --demo demo1 --out /tmp/demo1      # timedemo benchmark
  tools/agentshot.py --map base1 --fixed --ents 0,3 --ents-filter monster_ --out /tmp/e
      # entity dumps at level times 0 (the first frame) and 3 s: /tmp/e.ents.0.json, /tmp/e.ents.3.json

Headless Linux: the software renderer needs no display (SDL_VIDEODRIVER=offscreen
is set automatically when neither DISPLAY nor WAYLAND_DISPLAY is set). Without
--renderer, the tool uses gl when there is a display and soft when there is none
(it says so on stderr); --renderer gl with no display runs the engine under xvfb-run
(Mesa llvmpipe) by itself.

Outputs <out>.png (native engine resolution), <out>.json (bench + state), <out>.log
(engine stdout). Prints the JSON to stdout. Exit status 0 on success.
Positions are the player origin (eye is origin + 22 z when standing). Angles are
pitch yaw roll in degrees (pitch > 0 looks down, yaw 0 = +x, 90 = +y).
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINE = os.path.join(ROOT, "quake2")
AGENT_DIR = os.path.join(ROOT, "baseq2", "agent")   # cfg scratch files (exec'd as agent/*.cfg)
SHLIBEXT = ".dylib" if sys.platform == "darwin" else ".so"

# name -> (item name for give/use, default bind key in vanilla)
WEAPONS = {
    "blaster": ("Blaster", 1),
    "shotgun": ("Shotgun", 2),
    "supershotgun": ("Super Shotgun", 3),
    "machinegun": ("Machinegun", 4),
    "chaingun": ("Chaingun", 5),
    "grenadelauncher": ("Grenade Launcher", 6),
    "rocketlauncher": ("Rocket Launcher", 7),
    "hyperblaster": ("HyperBlaster", 8),
    "railgun": ("Railgun", 9),
    "bfg": ("BFG10K", 0),
    "grenades": ("Grenades", None),
}
WEAPON_ALIASES = {"bl": "blaster", "sg": "shotgun", "ssg": "supershotgun", "mg": "machinegun",
                  "cg": "chaingun", "gl": "grenadelauncher", "rl": "rocketlauncher",
                  "hb": "hyperblaster", "hyper": "hyperblaster", "rg": "railgun", "rail": "railgun",
                  "bfg10k": "bfg", "hg": "grenades", "handgrenades": "grenades"}


def parse_args():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--map", help="map to load, e.g. base1, q2dm1")
    p.add_argument("--demo", help="run a timedemo instead (e.g. demo1) and report fps")
    p.add_argument("--pos", nargs=3, type=float, metavar=("X", "Y", "Z"), help="player origin")
    p.add_argument("--angles", nargs=3, type=float, metavar=("PITCH", "YAW", "ROLL"), help="view angles")
    p.add_argument("--weapon", help="blaster shotgun supershotgun machinegun chaingun grenadelauncher "
                                    "rocketlauncher hyperblaster railgun bfg grenades (or 1-9, 0 = bfg, "
                                    "sg/ssg/mg/cg/gl/rl/hb/rg, or the item name)")
    p.add_argument("--skill", type=int, default=1, help="0-3 (default 1)")
    p.add_argument("--game", help="a mission pack's game folder: xatrix (The Reckoning) or rogue "
                                  "(Ground Zero); its pak0.pak goes in that folder (git-ignored); or a "
                                  "mod's folder beside baseq2 holding its game library")
    p.add_argument("--no-god", action="store_true", help="don't enable god mode")
    p.add_argument("--no-notarget", action="store_true", help="don't enable notarget")
    p.add_argument("--pause", action="store_true", help="freeze the world before measuring/capturing")
    p.add_argument("--nohud", action="store_true", help="hide the status bar (agent_hud 0)")
    p.add_argument("--fov", type=float, help="field of view (default 90)")
    p.add_argument("--settle", type=int, default=90,
                   help="frames to wait after setup (default 90: a Quake 2 weapon switch takes ~0.8 s)")
    p.add_argument("--bench", type=int, default=60, help="frames to measure (default 60)")
    p.add_argument("--width", type=int, default=640)
    p.add_argument("--height", type=int, help="default: width * 3/4")
    p.add_argument("--renderer", choices=["gl", "soft"],
                   help="default gl; soft when there is no display (headless Linux)")
    p.add_argument("--cmd", action="append", default=[], help="extra console command (repeatable), run after setup")
    p.add_argument("--show", action="store_true", help="show the window (default: hidden)")
    p.add_argument("--sound", action="store_true", help="enable sound/music (default: off)")
    p.add_argument("--ents", metavar="T[,T...]",
                   help="dump the game's entities at these level times (seconds; 0 = the first frame) "
                        "to <out>.ents.<T>.json")
    p.add_argument("--ents-filter", metavar="PREFIX", help="only entities whose classname starts "
                                                          "with PREFIX, e.g. monster_")
    p.add_argument("--shot-at", type=float, metavar="T",
                   help="take the screenshot at level time T (seconds), world not paused")
    p.add_argument("--fixed", nargs="?", type=int, const=10, metavar="MS",
                   help="fixed engine step of MS milliseconds (vanilla cvar fixedtime; default 10) "
                        "so runs repeat")
    p.add_argument("--timeout", type=float, default=90)
    p.add_argument("--out", required=True, help="output path without extension")
    a = p.parse_args()
    if not a.map and not a.demo:
        p.error("--map or --demo is required")
    if a.angles and not a.pos:
        p.error("--angles requires --pos")
    if a.renderer is None:
        headless = sys.platform.startswith("linux") and not (os.environ.get("DISPLAY")
                                                             or os.environ.get("WAYLAND_DISPLAY"))
        a.renderer = "soft" if headless else "gl"
        if headless:
            print("agentshot: no display, using --renderer soft", file=sys.stderr)
    a.ents_times = []
    if a.ents:
        try:
            a.ents_times = [float(t) for t in a.ents.split(",") if t.strip()]
        except ValueError:
            p.error("--ents takes level times in seconds, e.g. --ents 0,3")
    if a.demo and (a.ents_times or a.shot_at is not None):
        p.error("--ents and --shot-at need --map")
    if a.pause and a.ents_times:
        p.error("--pause stops the level clock that --ents waits on; drop --pause")
    if a.pause and a.shot_at is not None:
        p.error("--shot-at keeps the world running; drop --pause")
    if a.renderer == "soft" and (a.width > 1600 or (a.height or 0) > 1200):
        p.error("the software renderer is limited to 1600x1200")
    return a


def weapon_cmds(name):
    if name is None:
        return []
    key = name.lower().replace(" ", "").replace("-", "")
    if key.isdigit():
        n = int(key)
        key = next((k for k, v in WEAPONS.items() if v[1] == n), key)
    key = WEAPON_ALIASES.get(key, key)
    if key not in WEAPONS:
        sys.exit(f"unknown weapon {name!r}; choose from {', '.join(WEAPONS)}")
    item = WEAPONS[key][0]
    return [f"give {item}", "give ammo", f"use {item}"]


def write_cfg(name, lines):
    with open(os.path.join(AGENT_DIR, name), "w") as f:
        f.write("\n".join(lines) + "\n")


def run(args):
    if not os.path.exists(ENGINE):
        subprocess.run(["make", "-s", "-C", ROOT], check=True)
    if not os.path.exists(os.path.join(ROOT, "baseq2", "pak0.pak")):
        sys.exit("baseq2/pak0.pak missing: run 'make data'")
    os.makedirs(AGENT_DIR, exist_ok=True)
    out = os.path.abspath(args.out)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    png, js, log = out + ".png", out + ".json", out + ".log"
    shot_state = out + ".shot.json"   # the state of the screenshot's frame (agent_capture)
    for f in (png, js, shot_state):
        if os.path.exists(f):
            os.remove(f)
    tag = f"{os.getpid()}"
    height = args.height or args.width * 3 // 4

    cmdline = [ENGINE, "+set", "vid_ref", args.renderer, "+set", "vid_fullscreen", "0",
               "+set", "gl_mode", "-1", "+set", "sw_mode", "-1",
               "+set", "vid_customwidth", str(args.width), "+set", "vid_customheight", str(height),
               "+set", "gl_swapinterval", "0"]
    if not args.show:
        cmdline += ["+set", "vid_hidden", "1"]
    if not args.sound:
        cmdline += ["+set", "s_initsound", "0", "+set", "cd_nocd", "1"]
    if args.fixed:
        cmdline += ["+set", "fixedtime", str(args.fixed)]
    if args.game:
        if args.game in ("xatrix", "rogue") and not os.path.exists(os.path.join(ROOT, args.game, "pak0.pak")):
            sys.exit(f"{args.game}/pak0.pak missing: copy the mission pack's pak0.pak there")
        if not os.path.exists(os.path.join(ROOT, args.game, "game" + SHLIBEXT)):
            sys.exit(f"{args.game}/game{SHLIBEXT} missing: run make")
        cmdline += ["+set", "game", args.game]

    if args.demo:
        # timedemo: engine prints "N frames, S seconds: F fps"; capture a frame on the way
        demo = args.demo if args.demo.endswith(".dm2") else args.demo + ".dm2"
        write_cfg(f"d{tag}.cfg", [f"agent_capture {png}"])
        cmdline += ["+set", "timedemo", "1", "+demomap", demo,
                    "+agent_sleep", "200", "exec", f"agent/d{tag}.cfg"]
    else:
        setup = []
        if not args.no_god:
            setup.append("god")
        if not args.no_notarget:
            setup.append("notarget")
        setup += weapon_cmds(args.weapon)
        if args.fov:
            setup.append(f"fov {args.fov}")
        if args.nohud:
            setup.append("agent_hud 0")
        setpos = ""
        if args.pos:
            ang = " ".join(str(v) for v in args.angles) if args.angles else ""
            setpos = f"setpos {' '.join(str(v) for v in args.pos)} {ang}".strip()
        if setpos:
            setup.append(setpos)
        setup += args.cmd
        setup.append(f"agent_sleep {args.settle} exec agent/b{tag}.cfg")
        write_cfg(f"a{tag}.cfg", setup)

        # re-apply the position right before freezing, so falling/sliding doesn't move it.
        # Quake 2's client stops predicting while paused, so let the new position
        # arrive (2 frames) before pausing.
        p2 = []
        if setpos:
            p2.append(setpos)
        if args.pause:
            p2.append(f"agent_sleep 2 exec agent/p{tag}.cfg")
            write_cfg(f"p{tag}.cfg", ["set scr_showpause 0", "pause", f"agent_sleep 5 exec agent/c{tag}.cfg"])
        else:
            p2.append(f"agent_sleep 5 exec agent/c{tag}.cfg")
        write_cfg(f"b{tag}.cfg", p2)

        write_cfg(f"c{tag}.cfg", [
            f"agent_bench {args.bench} {js}",
            f"agent_sleep {args.bench + 2} exec agent/e{tag}.cfg",
        ])
        # entity dumps and a timed screenshot are queued before the map loads, so time 0
        # fires on the first frame of the level; the run quits once the last one has run
        timed = []
        ents_files = {}
        for t in args.ents_times:
            name = f"{out}.ents.{t:g}.json"
            ents_files[f"{t:g}"] = name
            if os.path.exists(name):
                os.remove(name)
            filt = f" {args.ents_filter}" if args.ents_filter else ""
            timed.append(f'agent_at {t:g} "agent_ents {name}{filt}"')
        last = max(args.ents_times + ([args.shot_at] if args.shot_at is not None else []), default=None)
        if args.shot_at is not None:
            timed.append(f'agent_at {args.shot_at:g} "agent_capture {png} {shot_state}"')
            write_cfg(f"e{tag}.cfg", [f"agent_at {last:g} agent_sleep 3 agent_quit"])
        elif last is not None:
            write_cfg(f"e{tag}.cfg", [f"agent_capture {png} {shot_state}", f"agent_at {last:g} agent_sleep 3 agent_quit"])
        else:
            write_cfg(f"e{tag}.cfg", [f"agent_capture {png} {shot_state}", "agent_sleep 3 agent_quit"])
        # a cfg, not +set and +agent_at arguments: the engine refuses more than 50 argv
        # entries (and crashes on the way out)
        write_cfg(f"t{tag}.cfg", ["set scr_conspeed 100000", "set con_notifytime 0"] + timed)
        cmdline += ["+exec", f"agent/t{tag}.cfg"]

        cmdline += ["+set", "skill", str(args.skill), "+map", args.map,
                    "+agent_when_ready", "exec", f"agent/a{tag}.cfg"]

    start = time.time()
    demo_re = re.compile(r"(\d+) frames, ([\d.]+) seconds: ([\d.]+) fps")
    demo_result = None
    lines = []

    def reader(stream):
        for line in stream:
            lines.append(line)

    env = os.environ.copy()
    if sys.platform.startswith("linux") and not (env.get("DISPLAY") or env.get("WAYLAND_DISPLAY")):
        if args.renderer == "gl":
            if not shutil.which("xvfb-run"):
                sys.exit("no display for the GL renderer and no xvfb-run: install xvfb (apt install xvfb xauth) "
                         "or use --renderer soft")
            w = args.width or 640
            h = args.height or w * 3 // 4
            cmdline = ["xvfb-run", "-a", "-s", f"-screen 0 {max(w, 1024)}x{max(h, 768)}x24"] + cmdline
        else:
            env.setdefault("SDL_VIDEODRIVER", "offscreen")   # headless software renderer
    if sys.platform.startswith("linux") and not args.sound:
        env.setdefault("SDL_AUDIODRIVER", "dummy")       # no ALSA errors on machines without sound

    with open(log, "w") as logf:
        proc = subprocess.Popen(cmdline, cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                stdin=subprocess.DEVNULL, text=True, errors="replace")
        t = threading.Thread(target=reader, args=(proc.stdout,), daemon=True)
        t.start()
        try:
            while proc.poll() is None:
                if args.demo:
                    m = demo_re.search("".join(lines[-5:]))
                    if m:
                        demo_result = {"frames": int(m.group(1)), "seconds": float(m.group(2)),
                                       "fps": float(m.group(3))}
                        time.sleep(0.5)     # let a pending screenshot finish
                        break
                # the engine drops to the console on these and would just sit there
                fatal = next((l.strip() for l in lines[-20:]
                              if l.startswith(("Can't find maps/", "ERROR:", "Error:"))), None)
                if fatal:
                    print(f"engine error: {fatal}; see {log}", file=sys.stderr)
                    break
                if time.time() - start > args.timeout:
                    print(f"timeout after {args.timeout}s; see {log}", file=sys.stderr)
                    break
                time.sleep(0.05)
        finally:
            if proc.poll() is None:
                proc.kill()
            proc.wait()
            t.join(timeout=2)
            logf.write("".join(lines))

    for f in os.listdir(AGENT_DIR):
        if tag in f:
            os.remove(os.path.join(AGENT_DIR, f))

    if args.demo:
        if demo_result is None:
            return 1
        result = {"timedemo": dict(demo=args.demo, **demo_result),
                  "screenshot": png if os.path.exists(png) else None, "log": log}
        with open(js, "w") as f:
            json.dump(result, f, indent=2)
        print(json.dumps(result, indent=2))
        return 0

    if not os.path.exists(js):
        print(f"no stats written; see {log}", file=sys.stderr)
        return 1
    with open(js) as f:
        result = json.load(f)
    result["screenshot"] = png if os.path.exists(png) else None
    if args.ents_times:
        result["ents"] = {t: (f if os.path.exists(f) else None) for t, f in ents_files.items()}
        missing = [t for t, f in result["ents"].items() if not f]
        if missing:
            print(f"entity dumps not written for level times {', '.join(missing)}; see {log}", file=sys.stderr)
    if args.fixed:
        result["fixedtime_ms"] = args.fixed
    result["log"] = log
    # "state" describes the screenshot's frame; the state at the end of the bench is kept
    # as "bench_state"
    if os.path.exists(shot_state):
        with open(shot_state) as f:
            shot = json.load(f)["state"]
        os.remove(shot_state)
        result["bench_state"] = result.get("state")
        result["state"] = shot
    with open(js, "w") as f:
        json.dump(result, f, indent=2)
    print(json.dumps(result, indent=2))
    ok = result["screenshot"] and all(result.get("ents", {}).values())
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(run(parse_args()))
