#!/usr/bin/env python3
"""The dropout counter: it counts when the mixer is held up, and not when devices change. About 20 seconds."""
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
