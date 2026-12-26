#!/usr/bin/env python3
"""Checks the control socket: greeting, errors, and how fast changes reach other clients."""
import json
import os
import socket
import stat
import sys
import time

from rig import Session, tone, wait

s = Session()
failures = 0


def check(ok, text):
    global failures
    failures += not ok
    print(("ok    " if ok else "FAIL  ") + text)


class Client:
    def __init__(self, hello=True):
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.settimeout(3)
        self.sock.connect(path)
        self.file = self.sock.makefile("rwb")
        if hello:
            self.ask(op="hello", protocol=1)

    def ask(self, **message):
        self.file.write(json.dumps(message).encode() + b"\n")
        self.file.flush()
        return self.read()

    def read(self):
        return json.loads(self.file.readline())


try:
    s.start_daemon()
    path = os.path.join(s.env["XDG_RUNTIME_DIR"], "eightbus", "control.sock")
    check(stat.S_IMODE(os.stat(path).st_mode) & 0o077 == 0, "the socket is private to the user")
    c = Client(hello=False)
    check(c.ask(op="get")["error"]["code"] == "hello_first", "a greeting is required")
    check(c.ask(op="hello", protocol=9)["error"] == {"code": "unsupported_protocol", "supported": [1]}, "unknown versions are refused")
    c.file.write(b"nonsense\n")
    c.file.flush()
    check(c.read()["error"]["code"] == "bad_json", "bad JSON gets an error")
    a, b = Client(), Client()
    for values, code in (({"nope": 1}, "unknown_key"), ({"strip.v1.gain": 13}, "out_of_range"), ({"strip.v1.gain": "x"}, "wrong_type"),
                         ({"strip.v1.mute": 1}, "wrong_type"), ({"strip.in1.device": "eightbus.sink.v1"}, "own_device")):
        check(a.ask(op="set", values=values)["error"]["code"] == code, f"{values} is refused as {code}")
    b.ask(op="subscribe", topics=["changes"])
    rejected = b.ask(op="subscribe", topics=["changes", "invalid"], enabled=False)
    check(rejected["error"]["code"] == "unknown_topic", "invalid subscription rejected")
    # The following changes must still reach b after the rejected unsubscribe.
    worst = 0
    for i in range(200):
        start = time.perf_counter()
        a.ask(op="set", values={"strip.v1.gain": -i / 10})
        event = b.read()
        worst = max(worst, time.perf_counter() - start)
        assert event["event"] == "changed" and event["values"] == {"strip.v1.gain": -i / 10}, event
    check(worst < 0.1, f"changes reach other clients in time (slowest of 200: {worst * 1000:.1f} ms)")
    big = Client()
    big.sock.sendall(b"x" * 200000)
    try:
        closed = big.sock.recv(10) == b""
    except ConnectionError:
        closed = True
    check(closed, "an endless line is cut off")
    check("already running" in s.run(os.environ.get("EIGHTBUS_BUILD", "build") + "/eightbusd", check=False) or s.daemon.poll() is None,
          "a second daemon does not disturb the first")
    check(a.ask(op="status")["ok"], "the daemon still answers")

    refused = a.ask(op="set", values={"bus.A1.mode": "loud"})["error"]
    check(refused["code"] == "unknown_choice" and refused["choices"] == ["direct", "downmix-a", "downmix-b", "auto"], "an unknown choice is refused with the valid ones")
    check(a.ask(op="set", values={"strip.in1.eq.2.type": "low-shelf"})["ok"] and
          a.ask(op="get", keys=["strip.in1.eq.2.type"])["values"] == {"strip.in1.eq.2.type": "low-shelf"}, "a choice is kept as its name")
    check(a.ask(op="set", values={"strip.v1.gate.on": True})["error"]["code"] == "unknown_key", "virtual strips have no gate")

    check(a.ask(op="set", values={"strip.v1.label": "x" * 33})["error"]["code"] == "too_long", "a long strip name is refused")
    check(a.ask(op="set", values={"strip.v1.label": "Björk"})["ok"] and
          a.ask(op="get", keys=["strip.v1.label"])["values"] == {"strip.v1.label": "Björk"}, "a strip name is kept")
    check(a.ask(op="set", values={"app.999999.mute": True})["error"]["code"] == "unknown_app", "an app that is gone is refused")

    # An app plays -30 dBFS into V1. The levels must show it, then follow its volume.
    tone(s.dir + "/app.wav", [1000, 1000], 30, 10 ** (-30 / 20))
    a.ask(op="set", values={"strip.v1.gain": -10, "strip.v1.route.B1.on": True, "bus.B1.gain": -5})
    s.spawn("pw-play", "--target", "eightbus.sink.v1", "-P", '{ application.name="Test app" }', s.dir + "/app.wav")

    def app():
        return next((x for x in a.ask(op="apps")["apps"] if x["name"] == "Test app" and x["strip"] == "v1"), None)

    playing = wait(app, "the app to be listed in V1")
    m = Client()
    m.ask(op="subscribe", topics=["meters"])

    def levels():
        """Before the fader, after it, and on bus B1."""
        time.sleep(0.4)
        m.sock.setblocking(True)
        end = time.time() + 0.4
        while time.time() < end:
            event = m.read()
        return event["before"][10], event["after"][10], event["bus"][40]

    def near(expected):
        got = levels()
        return all(abs(x - y) < 0.3 for x, y in zip(got, expected)), got

    def level_check(expected, text):
        ok, got = near(expected)
        check(ok, f"{text}: {got}")

    level_check((-30, -40, -45), "meters before the fader, after it and on the bus")
    a.ask(op="set", values={"strip.v1.limiter.ceiling": -36, "bus.B1.trim.FL": 3})
    level_check((-36, -46, -48), "strip limiter and bus trim in the running mixer")
    a.ask(op="set", values={"strip.v1.limiter.ceiling": 12, "bus.B1.trim.FL": 0})
    time.sleep(1.5)  # the limiter lets go slowly
    key = f"app.{playing['id']}."
    a.ask(op="set", values={key + "volume": 50})
    level_check((-48.1, -58.1, -63.1), "an app at 50 % is 18 dB quieter, as on the desktop's slider")
    check(app()["volume"] == 50, "the new app volume is reported")
    a.ask(op="set", values={key + "mute": True})
    level_check((-100, -100, -100), "a muted app is silent")
    a.ask(op="set", values={key + "mute": False, key + "volume": 100})
    level_check((-30, -40, -45), "the app is back at full volume")

    s.ctl("stop")
    s.daemon.wait(5)
    left = [n for n in s.nodes() if n and n.startswith("eightbus.")]
    check(s.daemon.returncode == 0 and not left, f"exit {s.daemon.returncode}, left {left}: stop ends the daemon and removes its devices")
finally:
    s.close()
sys.exit(bool(failures))
