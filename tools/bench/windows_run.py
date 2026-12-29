#!/usr/bin/env python3
"""One measured or scripted run of the game on Windows: boots with a COPY of a save, plays a route
(tools/audit/routes) and reports frame pacing, CPU use and memory.

  python tools/bench/windows_run.py --exe build/game/wwhd.exe --game <extracted game> --save <save folder> \\
      --route tools/audit/routes/importsave_questlog.txt --fps 60 --from 90 --seconds 150 --out build/runs/60

Nothing outside --out is written: the save is copied there, and the settings, shader caches, save states and APPDATA of
the run are there too (--cache shares the shader caches between runs, so that later ones start with them filled).
Route times are game seconds (30 logic steps); --from is where the measurement starts.
"""
import argparse
import ctypes
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import time

BITS = dict(A=0x8000, B=0x4000, X=0x2000, Y=0x1000, LEFT=0x800, RIGHT=0x400, UP=0x200, DOWN=0x100, ZL=0x80, ZR=0x40,
            L=0x20, R=0x10, PLUS=8, MINUS=4, HOME=2, STICK_R=0x20000, STICK_L=0x40000)


def read_route(path):
    press, stick, rstick = [], [], []
    for line in open(path, encoding="utf-8") if path else ():
        f = line.split("#")[0].split()
        if not f:
            continue
        if f[1] in ("STICK", "RSTICK"):
            (stick if f[1] == "STICK" else rstick).append("%s:%s:%s" % (f[0], f[2], f[3]))
        else:
            press.append("%s:%x" % (f[0], sum(BITS[b] for b in f[1].split("+"))))
    return {k: ",".join(v) for k, v in (("WWHD_TEST_PRESS", press), ("WWHD_TEST_STICK", stick), ("WWHD_TEST_RSTICK", rstick)) if v}


class Memory(ctypes.Structure):  # PROCESS_MEMORY_COUNTERS_EX
    _fields_ = [("cb", ctypes.c_uint32), ("faults", ctypes.c_uint32)] + [(n, ctypes.c_size_t) for n in (
        "peak_working_set", "working_set", "a", "b", "c", "d", "pagefile", "peak_pagefile", "private")]


def sample(proc):
    k = ctypes.windll.kernel32
    m = Memory(cb=ctypes.sizeof(Memory))
    h = ctypes.c_void_p(int(proc._handle))
    k.K32GetProcessMemoryInfo(h, ctypes.byref(m), m.cb)
    t = [ctypes.c_uint64() for _ in range(4)]
    k.GetProcessTimes(h, *(ctypes.byref(x) for x in t))
    n = ctypes.c_uint32()
    k.GetProcessHandleCount(h, ctypes.byref(n))
    return {"working_set_mb": m.working_set / 2**20, "private_mb": m.private / 2**20,
            "cpu_s": (t[2].value + t[3].value) / 1e7, "handles": n.value}


def gpu():
    try:
        out = subprocess.run(["nvidia-smi", "--query-gpu=utilization.gpu,memory.used", "--format=csv,noheader,nounits"],
                             capture_output=True, text=True, timeout=5).stdout.split(",")
        return {"gpu_pct": float(out[0]), "gpu_mem_mb": float(out[1])}
    except (OSError, ValueError, IndexError, subprocess.TimeoutExpired):
        return {}


def pct(values, p):
    return sorted(values)[min(len(values) - 1, int(len(values) * p))] if values else None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--save", help="copied into the run (default: an empty save folder)")
    ap.add_argument("--route")
    ap.add_argument("--fps", type=int, choices=(30, 60, 120, 240), default=30)
    ap.add_argument("--from", dest="start", type=float, default=0)
    ap.add_argument("--seconds", type=float, required=True, help="length of the run after its first frame")
    ap.add_argument("--env", action="append", default=[], metavar="NAME=VALUE")
    ap.add_argument("--cache")
    ap.add_argument("--audio", action="store_true")
    ap.add_argument("--hidden", action="store_true", help="no windows; nothing is presented, so no pacing is measured")
    ap.add_argument("--every", type=float, default=5, help="seconds between memory samples")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    if os.path.exists(out):
        sys.exit("%s exists already: every run needs a new folder" % out)
    os.makedirs(os.path.join(out, "appdata"))
    save = os.path.join(out, "save")
    shutil.copytree(a.save, save) if a.save else os.makedirs(save)
    cache = os.path.abspath(a.cache or os.path.join(out, "cache"))
    os.makedirs(cache, exist_ok=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith("WWHD_")}
    env.update(APPDATA=os.path.join(out, "appdata"), LOCALAPPDATA=os.path.join(out, "appdata"),
               WWHD_SETTINGS=os.path.join(out, "settings.ini"), WWHD_STATE_DIR=os.path.join(out, "states"),
               WWHD_SHADER_CACHE=os.path.join(cache, "shaders.bin"), WWHD_VK_SHADER_CACHE=os.path.join(cache, "vkshaders"),
               WWHD_VK_PIPELINE_CACHE=os.path.join(cache, "vkpipelines.bin"),
               WWHD_NO_HOST_INPUT="1", WWHD_NO_CRASH_DIALOG="1", WWHD_PROFILE="1", WWHD_VK_CPU_ONLY_STATS="1", WWHD_LOG_SLOW_SWAP="40", WWHD_FRAME_LOG=os.path.join(out, "frames.csv"),
               WWHD_TEST_ORIGIN="1", WWHD_INTERP="0" if a.fps == 30 else "1", WWHD_INTERP_FPS=str(a.fps))
    env.update(read_route(a.route))
    if not a.audio:
        env["WWHD_NO_AUDIO"] = "1"
    if a.hidden:
        env["WWHD_HIDDEN_WINDOWS"] = "1"
    env.update(e.split("=", 1) for e in a.env)

    samples, log_path = [], os.path.join(out, "log.txt")
    with open(log_path, "wb") as log:
        proc = subprocess.Popen([os.path.abspath(a.exe), "--game", os.path.abspath(a.game), "--save", save], cwd=out, env=env,
                                stdout=log, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        t0, status = time.time(), "alive at the end"
        while time.time() - t0 < a.seconds:
            try:
                code = proc.wait(timeout=min(a.every, max(0.05, a.seconds - (time.time() - t0))))
                status = "exited with %d (0x%08x) after %.1f s" % (code, code & 0xFFFFFFFF, time.time() - t0)
                break
            except subprocess.TimeoutExpired:
                samples.append(dict(t=round(time.time() - t0, 1), **sample(proc), **gpu()))
        if proc.poll() is None:
            proc.kill()
            proc.wait()
    text = open(log_path, encoding="utf-8", errors="replace").read()
    first = int(a.start * a.fps)  # TV frame the measurement starts at
    windows, pacing, frame = [], [], 0
    for line in text.splitlines():
        if m := re.search(r"\[vulkan perf\] frame (\d+) ([\d.]+) fps", line):
            frame = int(m[1])
            if frame > first:
                windows.append(float(m[2]))
        elif (m := re.search(r"\[vulkan pacing\] \d+ intervals p50 ([\d.]+) ms p95 ([\d.]+) ms max ([\d.]+) ms; >40 ms (\d+)", line)) and frame > first:
            pacing.append([float(m[1]), float(m[2]), float(m[3]), int(m[4])])
    late = [s for s in samples if s["t"] >= a.start]
    r = {"status": status, "fps_setting": a.fps, "windows": len(windows)}
    if windows:
        r.update(fps_mean=statistics.fmean(windows), fps_min_window=min(windows))
    if pacing:
        r.update(p50_ms=statistics.median(p[0] for p in pacing), p95_ms_median=statistics.median(p[1] for p in pacing),
                 p95_ms_worst=max(p[1] for p in pacing), max_ms=max(p[2] for p in pacing), over_40_ms=sum(p[3] for p in pacing))
    csv = os.path.join(out, "frames.csv")  # WWHD_FRAME_LOG: time of every presented frame
    if os.path.isfile(csv):
        t = [float(x) for x in open(csv).read().split()[first:]]
        d = [b - c for b, c in zip(t[1:], t)]
        if d:
            r.update(frames=len(d), frame_mean_ms=statistics.fmean(d), frame_stdev_ms=statistics.pstdev(d), frame_p99_ms=pct(d, .99),
                     frame_p999_ms=pct(d, .999), frame_max_ms=max(d), pct_under_18_ms=100 * sum(x < 18 for x in d) / len(d))
    if len(late) > 1:
        dt = late[-1]["t"] - late[0]["t"]
        r.update(cpu_cores=(late[-1]["cpu_s"] - late[0]["cpu_s"]) / dt, private_mb_first=late[0]["private_mb"],
                 private_mb_last=late[-1]["private_mb"], private_mb_peak=max(s["private_mb"] for s in late),
                 handles_first=late[0]["handles"], handles_last=late[-1]["handles"])
        for k in ("gpu_pct", "gpu_mem_mb"):
            v = [s[k] for s in late if k in s]
            if v:
                r[k] = statistics.fmean(v)
    r["errors"] = [l for l in text.splitlines() if re.search(r"unimplemented|fatal|exception|TEST FAILED|validation", l, re.I)][:20]
    with open(os.path.join(out, "result.json"), "w") as f:
        json.dump({"result": r, "samples": samples}, f, indent=1)
    print(json.dumps(r, indent=1))


if __name__ == "__main__":
    main()
