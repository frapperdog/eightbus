#!/usr/bin/env python3
"""The dropout counter and the buffer size. About 30 seconds."""
import json
import os
import signal
import time

from rig import Client, Session, wait


def xruns(client):
    """The next reading. Meter updates carry one about once a second."""
    while True:
        event = json.loads(client.io.readline())
        if "diagnostics" in event:
            return event["diagnostics"]["xruns"]


def fresh(client):
    xruns(client)
    return xruns(client)


s = Session()
try:
    for name in ("test.one", "test.two"):
        s.make_device(name, "Audio/Sink", "FL,FR")
    s.start_daemon()
    s.ctl("bind", "A1", "test.one")
    time.sleep(1)
    c = Client(s)
    c.request("subscribe", topics=["meters"])
    before = fresh(c)
    for _ in range(3):
        os.kill(s.daemon.pid, signal.SIGSTOP)
        time.sleep(0.3)
        os.kill(s.daemon.pid, signal.SIGCONT)
        time.sleep(0.7)
    held = fresh(c) - before
    assert 3 <= held <= 12, f"three interruptions counted as {held}"
    print(f"ok   three interruptions are counted ({held})")
    # A busy computer may drop a cycle by itself, so try up to three times.
    for attempt in range(3):
        start = fresh(c)
        for device in ("test.two", "test.one"):
            s.ctl("bind", "A1", device)
            wait(lambda: s.links_between().get(("eightbus.engine", device)), "the new output")
            time.sleep(0.5)
        changed = fresh(c) - start
        if changed == 0:
            break
    assert changed == 0, f"changing the output counted {changed}"
    print("ok   changing the output device is not a dropout")
finally:
    s.close()

# The buffer size. The daemon must not get it from the environment here.
s = Session(64)
del s.env["EIGHTBUS_QUANTUM"]
try:
    s.make_device("test.one", "Audio/Sink", "FL,FR")
    s.start_daemon()
    s.ctl("bind", "A1", "test.one")

    def used():
        """The size PipeWire runs the engine at, as pw-top shows it."""
        lines = [line.split() for line in s.run("pw-top", "-b", "-n", "2").splitlines() if "eightbus.engine" in line]
        return int(lines[-1][2]) if lines else 0

    wait(lambda: used() == 256, "the default size")
    c = Client(s)
    c.request("subscribe", topics=["meters"])
    before = fresh(c)
    s.ctl("buffer", "128")
    wait(lambda: used() == 128, "the new size")
    print(f"ok   a new size is used at once, dropouts counted: {fresh(c) - before}")
    try:
        s.ctl("buffer", "100")
        raise AssertionError("accepted 100")
    except RuntimeError as e:
        assert "unknown choice" in str(e), e
    s.ctl("stop")
    s.daemon.wait(5)
    s.start_daemon()
    wait(lambda: used() == 128, "the size after a restart")
    print("ok   the size is kept")
    s.ctl("stop")
    s.daemon.wait(5)
    s.env["EIGHTBUS_QUANTUM"] = "512"
    s.start_daemon()
    wait(lambda: used() == 512, "the size from the environment")
    try:
        s.ctl("buffer", "64")
        raise AssertionError("changed a size that the environment sets")
    except RuntimeError as e:
        assert "environment" in str(e), e
    print("ok   the environment wins")
finally:
    s.close()
