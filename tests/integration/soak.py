#!/usr/bin/env python3
"""Runs every strip into every bus and watches for dropouts.

Usage: soak.py [seconds] [buffer size] [busy|mic|extras]      default: 600 256
With "busy" every EQ band, limiter, gate, compressor, bus delay, denoiser, pitch shifter and effect is switched on,
and the input strips process a tone that is not routed, so that V1 can still be checked.
With "mic" one microphone strip has everything on, and V1 uses reverb.
With "extras" bus B1 is recorded, a file plays, and eight streams go out and come back in over the local network interface.
"""
import os
import re
import subprocess
import sys
import time

from rig import BUILD, BUSES, CHANNELS, STRIPS, Session, Tap, tone

seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 600
quantum = int(sys.argv[2]) if len(sys.argv) > 2 else 256
FREQUENCY = 1000
s = Session(quantum=quantum, fixed_quantum=True)
failed = False
try:
    for i in range(1, 6):
        s.make_device(f"test.mic{i}", "Audio/Source/Virtual", "FL,FR")
        s.make_device(f"test.out{i}", "Audio/Sink", CHANNELS)
    s.start_daemon()
    for i in range(1, 6):
        s.ctl("bind", f"in{i}", f"test.mic{i}")
        s.ctl("bind", f"A{i}", f"test.out{i}")
    # Everything routed everywhere, but only V1 plays, so every bus can be checked sample by sample.
    s.ctl("set", *[x for st in STRIPS for b in BUSES for x in (f"strip.{st}.route.{b}.on", "on")])
    if "busy" in sys.argv:
        values = [v for b in BUSES for v in (f"bus.{b}.eq.on", "on", f"bus.{b}.limiter.on", "on")]
        for b in BUSES:
            for ch in CHANNELS.split(","):
                values += [f"bus.{b}.delay.{ch}", "20"]
                for n in range(1, 7):
                    values += [f"bus.{b}.eq.{ch}.{n}.gain", "1"]
        for st in STRIPS[:5]:
            values += [x for p in ("gate", "comp", "eq", "denoise", "pitch") for x in (f"strip.{st}.{p}.on", "on")]
            values += [x for n in range(1, 7) for x in (f"strip.{st}.eq.{n}.gain", "1")]
            values += [f"strip.{st}.pitch.shift", "5"] + [x for b in BUSES for x in (f"strip.{st}.route.{b}.on", "off")]
        # A steady tone stays a clean sine through reverb and echo, once they have settled.
        values += ["reverb.decay", "0.5"] + [x for e in ("reverb", "delay") for x in (f"strip.v1.send.{e}", "5")]
        values += [x for b in BUSES for e in ("reverb", "delay") for x in (f"bus.{b}.return.{e}", "5")]
        for st in STRIPS[5:]:
            values += [x for band in ("low", "mid", "high") for x in (f"strip.{st}.eq3.{band}", "1")]
        s.ctl("set", *values)
    if "mic" in sys.argv:
        values = [x for p in ("gate", "comp", "eq", "denoise") for x in (f"strip.in1.{p}.on", "on")]
        values += [x for n in range(1, 7) for x in (f"strip.in1.eq.{n}.gain", "1")] + [x for b in BUSES for x in (f"strip.in1.route.{b}.on", "off")]
        s.ctl("set", *values, "reverb.decay", "0.5", "strip.v1.send.reverb", "5", "bus.A1.return.reverb", "5")
    if "extras" in sys.argv:
        # What comes back is heard by nobody, so that V1 can still be checked.
        values = [x for st in ("v2", "v3") for b in BUSES for x in (f"strip.{st}.route.{b}.on", "off")]
        for n in range(1, 9):
            values += [f"net.out.{n}.bus", BUSES[n - 1], f"net.out.{n}.to", "127.0.0.1", f"net.out.{n}.port", "26980", f"net.out.{n}.on", "on"]
            values += [f"net.in.{n}.strip", "v2" if n % 2 else "v3", f"net.in.{n}.on", "on"]
        s.ctl("set", "net.port", "26980", "player.strip", "v3", "player.loop", "on", "recorder.bus", "B1", "recorder.channels", "8", *values)
        tone(s.dir + "/file.wav", [300, 400], 5, 0.03)
        s.ctl("play", s.dir + "/file.wav")
    loaded = "busy" in sys.argv or "mic" in sys.argv
    s.spawn(os.path.join(BUILD, "tonegen"))
    s.link("tonegen:out", "eightbus.sink.v1:playback_FL")
    if loaded:
        for i in range(1, 6):
            s.link("tonegen:out", f"test.mic{i}:input_FL")
    tap = Tap(s)
    time.sleep(6 if loaded else 3)
    top_path = f"{s.dir}/top"
    top = s.spawn("pw-top", "-b", "-n", str(seconds), stdout=open(top_path, "w"))
    pid = s.daemon.pid

    def cpu():
        with open(f"/proc/{pid}/stat") as f:
            fields = f.read().rsplit(")", 1)[1].split()
        return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")

    if "extras" in sys.argv:
        recording = s.ctl("record").split("recording to ")[1].strip()
    policy = subprocess.run(["ps", "-L", "-o", "cls,rtprio,comm", "-p", str(pid)], capture_output=True, text=True).stdout
    start, used = time.time(), cpu()
    # A clean sine always satisfies x[n+1] + x[n-1] = 2 cos(w) x[n]. A gap or repeat does not.
    import numpy
    position, checked, breaks, peak, tail = tap.position(), 0, [], 0.0, None
    fronts = [b * 8 for b in range(8)]
    while checked < seconds * 48000:
        block = tap.read(position, 48000)[:, fronts].astype("float64")
        joined = block if tail is None else numpy.vstack([tail, block])
        residue = numpy.abs(joined[2:] + joined[:-2] - 2 * numpy.cos(2 * numpy.pi * FREQUENCY / 48000) * joined[1:-1])
        if (residue > 1e-5).any():
            first_bad = position + int(numpy.nonzero((residue > 1e-5).any(axis=1))[0][0])
            when = time.monotonic() - (tap.position() - first_bad) / 48000
            breaks.append((round(when, 2), sorted(BUSES[i] for i in numpy.nonzero((residue > 1e-5).any(axis=0))[0])))
        peak = max(peak, float(numpy.abs(block).min(axis=1).max()))
        tail = block[-2:]
        position += 48000
        checked += 48000
    used = (cpu() - used) / (time.time() - start)

    top.wait(timeout=10)
    first, last, quanta = {}, {}, set()
    with open(top_path) as f:
        for line in f:
            m = re.match(r"^[A-Z!]\s+(\d+)\s+(\d+)\s+(\d+)\s+\S+\s+\S+\s+\S+\s+\S+\s+(\d+)\s+.*?(\S+)\s*$", line.strip())
            # Rows with a "+" follow another node. The row above them shows the buffer size in use.
            if m and int(m[2]) and " + " not in line:
                quanta.add((int(m[2]), int(m[3])))
            if m and m[5].startswith("eightbus."):
                first.setdefault(m[5], int(m[4]))
                last[m[5]] = int(m[4])
    errors = {n: last[n] - first[n] for n in last}

    print("audio thread scheduling:\n" + policy)
    print(f"ran {seconds} s, buffer/rate seen: {sorted(quanta)}")
    print(f"pw-top errors on our nodes: {errors}")
    print(f"checked every sample on all 8 buses for {checked // 48000} s, peak {peak:.5f}, {len(breaks)} gaps (monotonic time, buses): {breaks[:20]}")
    print(f"daemon CPU: {used * 100:.1f} % of one core")
    broken = 0
    if "extras" in sys.argv:
        print("recorder: " + s.ctl("record", "stop").replace(s.dir, "").strip())
        print(s.ctl("net").strip())
        with open(recording, "rb") as f:
            f.seek(104)  # the length of our header
            size, before = 8 * 3 * 48000, None
            while len(raw := f.read(size)) >= 8 * 3 * 100:
                x = numpy.frombuffer(raw[: len(raw) // 24 * 24], dtype="u1").reshape(-1, 24)[:, :3].astype("i4")
                x = (x[:, 0] << 8 | x[:, 1] << 16 | x[:, 2] << 24) / 2 ** 31
                x = x if before is None else numpy.concatenate([before, x])
                broken += int((numpy.abs(x[2:] + x[:-2] - 2 * numpy.cos(2 * numpy.pi * FREQUENCY / 48000) * x[1:-1]) > 1e-5).any())
                before = x[-2:]
        print(f"seconds of the recording with a gap in them: {broken}")
        failed = "lost" in s.ctl("net").replace("0 packets lost", "") or broken > len(breaks)
    if top.returncode or quanta != {(quantum, 48000)}:
        print(f"FAIL expected only {quantum} frames at 48000 Hz, observed {sorted(quanta)}, pw-top exit {top.returncode}")
        failed = True
    failed |= len(errors) < 7 or any(errors.values()) or bool(breaks) or peak < 0.03
finally:
    s.close()
print("FAIL" if failed else "ok")
sys.exit(failed)
