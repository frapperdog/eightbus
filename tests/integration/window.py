#!/usr/bin/env python3
"""Checks the window: keyboard, mouse, sync, and that sound does not depend on it. Shows nothing on screen."""
import os
import subprocess
import sys

from rig import BUILD, Session, Tap, time

QUANTUM = int(sys.argv[1]) if len(sys.argv) > 1 else 1024
failures = 0


def check(ok, text):
    global failures
    failures += not ok
    print(("ok    " if ok else "FAIL  ") + text, flush=True)


s = Session(QUANTUM)
s.env.update(QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software")
try:
    s.make_device("test.output", "Audio/Sink", "FL,FR")
    # A file, not a pipe: the mixer it starts would hold a pipe open after the test ends.
    with open(s.dir + "/window.log", "w+") as log:
        r = subprocess.run([BUILD + "/window-test"], env=s.env, stdout=log, stderr=log, timeout=60)
        log.seek(0)
        print(log.read())
    check(r.returncode == 0, "keyboard, mouse and sync tests")
    check(s.ctl("status") != "", "the mixer started by the window keeps running after the window is gone")
    s.ctl("stop")
    time.sleep(1)
finally:
    s.close()

s = Session(QUANTUM)
s.env.update(QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software")
try:
    for i in range(1, 6):
        s.make_device(f"test.out{i}", "Audio/Sink", "FL,FR,FC,LFE,RL,RR,SL,SR")
    s.start_daemon()
    s.ctl("bind", "A1", "test.out1")
    s.ctl("set", "strip.v1.route.A1.on", "on", "strip.v1.route.B1.on", "on")
    s.spawn(BUILD + "/tonegen")
    s.link("tonegen:out", "eightbus.sink.v1:playback_FL")
    tap = Tap(s)
    time.sleep(1)

    def gaps(during):
        """Counts places where a steady 1 kHz tone stops repeating itself, on A1 and B1."""
        start = tap.position()
        during()
        end = tap.position()
        data = tap.read(start, end - start)[:, [0, 40]]
        assert abs(data).max() > 0.02, "no tone"
        broken = (abs(data[48:] - data[:-48]) > 1e-4).any(axis=1)
        return int((broken[1:] & ~broken[:-1]).sum() + broken[0]), (end - start) / 48000

    def open_and_close():
        window = subprocess.Popen([BUILD + "/eightbus"], env=s.env)
        time.sleep(1.5)
        assert window.poll() is None, "the window did not stay open"
        window.terminate()
        window.wait(5)
        time.sleep(0.3)

    for attempt in range(3):
        results = [gaps(open_and_close) for _ in range(5)]
        quiet = [gaps(lambda: time.sleep(1.9)) for _ in range(5)]
        n, idle = sum(g for g, _ in results), sum(g for g, _ in quiet)
        print(f"      opening and closing 5 times: {n} gaps in {sum(t for _, t in results):.0f} s. No window: {idle} gaps in {sum(t for _, t in quiet):.0f} s")
        if n == 0:
            break
    check(n == 0, "sound is unbroken while the window opens and closes")
finally:
    s.close()
sys.exit(bool(failures))
