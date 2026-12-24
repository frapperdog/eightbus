#!/usr/bin/env python3
"""Checks the mixer with real devices in the live desktop session.

Usage: devices.py --out <node.name> --mic <node.name> [--seconds 60] [--noise]

Without --noise nothing is played. The microphone is routed only to B1, never to an output,
and only its peak level is printed. Default devices and volumes are compared before and after.
Refuses to start while an app is playing or recording, because that may be a call.
"""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import time

BUILD = os.path.abspath(os.environ.get("EIGHTBUS_BUILD", "build"))
parser = argparse.ArgumentParser()
parser.add_argument("--out", required=True)
parser.add_argument("--mic", required=True)
parser.add_argument("--seconds", type=int, default=60)
parser.add_argument("--noise", action="store_true", help="play quiet noise bursts on --out to measure the delay to --mic")
args = parser.parse_args()
# A throwaway state folder, so the test leaves no saved mixer settings behind.
state = tempfile.TemporaryDirectory(prefix="eightbus-state-")
env = {**os.environ, "XDG_STATE_HOME": state.name, "LC_ALL": "C"}
failures = 0


def check(ok, text):
    global failures
    failures += not ok
    print(("ok    " if ok else "FAIL  ") + text, flush=True)


def run(*cmd):
    return subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=20).stdout


def dump():
    return [o for o in json.loads(run("pw-dump", "-N") or "[]") if o.get("info")]


def nodes():
    return {o["info"]["props"].get("node.name"): o for o in dump() if o["type"].endswith(":Node")}


def snapshot():
    """Default devices, and volume and mute of every device that is not ours."""
    defaults = sorted(re.findall(r"key:'(default\.[^']*)' value:'([^']*)'", run("pw-metadata", "-n", "default")))
    volumes = {}
    for name, o in nodes().items():
        if o["info"]["props"].get("media.class") in ("Audio/Sink", "Audio/Source") and not name.startswith("eightbus."):
            props = (o["info"].get("params", {}).get("Props") or [{}])[0]
            volumes[name] = (props.get("volume"), props.get("mute"), props.get("channelVolumes"))
    return defaults, volumes


def wait(condition, what, timeout=10):
    end = time.time() + timeout
    while time.time() < end:
        if condition():
            return
        time.sleep(0.1)
    raise RuntimeError(f"timed out waiting for {what}")


def links(a, b):
    objects = dump()
    names = {o["id"]: o["info"]["props"].get("node.name") for o in objects if o["type"].endswith(":Node")}
    return sum(1 for o in objects if o["type"].endswith(":Link") and
               (names.get(o["info"]["output-node-id"]), names.get(o["info"]["input-node-id"])) == (a, b))


def link(a, b):
    wait(lambda: subprocess.run(["pw-link", a, b], env=env, capture_output=True).returncode == 0, f"{a} -> {b}")


present = nodes()
missing = [n for n in (args.out, args.mic) if n not in present]
if missing:
    sys.exit(f"not found: {', '.join(missing)}")
if any(n and n.startswith("eightbus.") for n in present):
    sys.exit("a mixer is already running, so this test will not start")
# A muted or listening-only call has no running recording, so playback counts as well.
busy = [o["info"]["props"].get("application.name") or n for n, o in present.items()
             if o["info"]["props"].get("media.class") in ("Stream/Input/Audio", "Stream/Output/Audio") and o["info"].get("state") == "running"]
if busy:
    sys.exit(f"apps are playing or recording, so you may be on a call: {', '.join(busy)}. Nothing was started.")

def median_delay(report):
    """Median delay in ms, and how many bursts were heard out of how many."""
    delays = [int(d) for d in re.findall(r"burst delay (-?\d+)", report)]
    good = sorted(d for d in delays if d >= 0)
    rate = int(re.search(r"rate (\d+)", report)[1])
    return (good[len(good) // 2] / rate * 1000 if good else None), len(good), len(delays)


def first_port(node, direction):
    """The first port of a device, by name: front left, or the only channel."""
    objects = dump()
    number = next(o["id"] for o in objects if o["type"].endswith(":Node") and o["info"]["props"].get("node.name") == node)
    ports = [o["info"]["props"] for o in objects if o["type"].endswith(":Port") and
             o["info"]["props"].get("node.id") == number and o["info"]["direction"] == direction]
    ports.sort(key=lambda q: q.get("port.id", 0))
    return f"{node}:{ports[0]['port.name']}"


before = snapshot()
daemon = probe = top = None
direct = None
try:
    if args.noise:
        # The same devices without the mixer, to tell its delay apart from the hardware's.
        probe = subprocess.Popen([os.path.join(BUILD, "roundtrip"), "12", "--noise"], env=env, stdout=subprocess.PIPE, text=True)
        link(first_port(args.mic, "output"), "probe.receive:in")
        link("probe.send:out", first_port(args.out, "input"))
        direct = median_delay(probe.communicate(timeout=30)[0])[0]
        check(direct is not None, "noise bursts come back without the mixer")
    daemon = subprocess.Popen([os.path.join(BUILD, "eightbusd")], env=env)
    ctl = os.path.join(BUILD, "eightbusctl")
    wait(lambda: links("eightbus.engine", "eightbus.source.b3") == 8, "the virtual devices")
    run(ctl, "bind", "A1", args.out)
    run(ctl, "bind", "in1", args.mic)
    run(ctl, "route", "in1", "B1", "on")
    if args.noise:
        run(ctl, "route", "v1", "A1", "on")
    wait(lambda: links("eightbus.engine", args.out) >= 1 and links(args.mic, "eightbus.engine") >= 1, "the real devices")
    check(True, f"both devices are linked ({links('eightbus.engine', args.out)} output, {links(args.mic, 'eightbus.engine')} input links)")

    probe = subprocess.Popen([os.path.join(BUILD, "roundtrip"), str(args.seconds + 5)] + ["--noise"] * args.noise,
                             env=env, stdout=subprocess.PIPE, text=True)
    link("eightbus.source.b1:capture_FL", "probe.receive:in")
    if args.noise:
        link("probe.send:out", "eightbus.sink.v1:playback_FL")  # left only, which is output 1
    time.sleep(3)
    top = subprocess.Popen(["pw-top", "-b", "-n", str(args.seconds + 1)], env=env, stdout=subprocess.PIPE, text=True)
    text = top.communicate(timeout=args.seconds + 30)[0]
    report = probe.communicate(timeout=30)[0]

    first, last, driver, current = {}, {}, None, None
    # The first reading always shows 0 errors, so counting starts from the second.
    readings = re.split(r"(?m)^S\s+ID\s.*$", text)[2:]
    for line in "\n".join(readings).splitlines():
        m = re.match(r"^\S\s+\d+\s+(\d+)\s+(\d+)\s+\S+\s+\S+\s+\S+\s+\S+\s+(\d+)\s+.*?(\S+)\s*$", line.strip())
        if not m:
            continue
        if " + " not in line:
            current = (m[4], int(m[1]), int(m[2]))
        if m[4] == "eightbus.engine":
            driver = current
        if m[4].startswith("eightbus.") or m[4] in (args.out, args.mic):
            first.setdefault(m[4], int(m[3]))
            last[m[4]] = int(m[3])
    errors = {n: last[n] - first[n] for n in last}
    check("eightbus.engine" in errors and not any(errors.values()), f"no new pw-top errors in {args.seconds} s: {errors}")
    print(f"info  clock: {driver}")
    peak = re.search(r"peak (\S+) dBFS", report)
    check(bool(peak) and float(peak[1]) > -120, f"the microphone reaches B1 (peak {peak and peak[1]} dBFS)")
    if args.noise:
        through, heard, sent = median_delay(report)
        check(heard >= 3, f"noise bursts come back through the mixer ({heard} of {sent})")
        if through is not None:
            print(f"info  round trip through the mixer: {through:.1f} ms")
        if through is not None and direct is not None:
            print(f"info  same devices without the mixer: {direct:.1f} ms, so the mixer adds {through - direct:.1f} ms")
except Exception as error:  # noqa: BLE001 - always go on to clean up
    check(False, f"{type(error).__name__}: {error}")
finally:
    for proc in (top, probe, daemon):
        if proc and proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(10)
            except subprocess.TimeoutExpired:
                proc.kill()
time.sleep(1)
check(not any(n and n.startswith(("eightbus.", "probe.")) for n in nodes()), "nothing is left behind")
after = snapshot()
check(after[0] == before[0], "default devices are unchanged")
check(after[1] == before[1], "device volumes are unchanged")
print(f"\n{failures} failure(s)")
sys.exit(bool(failures))
