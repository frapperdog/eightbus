"""0.6.2 app preferences and live meters in the private session used by apps.py."""
import json
import os
import socket
import time

from rig import Session, tone, wait


class Client:
    def __init__(self, session):
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.settimeout(5)
        self.sock.connect(os.path.join(session.env["XDG_RUNTIME_DIR"], "eightbus", "control.sock"))
        self.io = self.sock.makefile("rwb")
        self.request("hello", protocol=1)

    def request(self, op, **fields):
        self.io.write(json.dumps(dict(fields, op=op, id=1)).encode() + b"\n")
        self.io.flush()
        while True:
            reply = json.loads(self.io.readline())
            if "event" not in reply:
                assert reply["ok"], reply
                return reply

    def app(self):
        return next((a for a in self.request("apps")["apps"] if a["app"] == "player"), None)

    def close(self):
        self.io.close()
        self.sock.close()


def play():
    props = {"application.name": "Player", "application.process.binary": "player", "node.name": "Player.Audio"}
    return s.spawn("pw-play", "-P", json.dumps(props), s.dir + "/tone.wav")


s = Session()
try:
    s.make_device("test.speakers", "Audio/Sink", "FL,FR")
    tone(s.dir + "/tone.wav", [500, 1000], 45, 0.1)
    s.start_daemon()
    c = Client(s)
    profile = dict(label="Voice chat", icon="audio-headphones", volume=55, mute=True)
    c.request("app.profile", app="player", profile=profile)
    c.request("app.level", app="player", field="volume", value=65)
    c.request("stop")
    s.daemon.wait(5)
    c.close()
    s.start_daemon()
    c = Client(s)
    player = play()
    wait(c.app, "test stream")
    wait(lambda: c.app()["mute"] and abs(c.app()["volume"] - 65) < 0.5, "restored mute and volume")
    assert c.app()["profile"]["label"] == "Voice chat"
    print("ok   profiles survive restart and apply to a new stream")
    a = c.app()
    c.request("set", values={f'app.{a["id"]}.mute': False})
    c.request("app.move", app="player", strip="v2")
    wait(lambda: c.app()["route"] == "connected", "initial route")
    m = Client(s)
    m.request("subscribe", topics=["meters"], appPeaks=True)
    deadline = time.monotonic() + 6
    peak = stats = False
    while time.monotonic() < deadline and not (peak and stats):
        event = json.loads(m.io.readline())
        peak |= event.get("peaks", {}).get(a["serial"], -100) > -90
        diag = event.get("diagnostics", {})
        stats |= diag.get("cpu", -1) >= 0 and "added" in diag
    assert peak, "no peak from the playing stream"
    assert stats, "missing CPU and processing data"
    assert c.app()["route"] == "connected" and c.app()["strip"] == "v2"
    print("ok   live peak and CPU samples, V2 route still confirmed")
    c.request("app.move", app="player", strip="v3")
    wait(lambda: c.app()["route"] == "connected" and c.app()["strip"] == "v3", "move with meter active")
    m.close()
    wait(lambda: not any(n and n.startswith("eightbus.peak.") for n in s.nodes()), "passive meter teardown")
    assert c.app()["route"] == "connected"
    c.request("app.profile", app="player", profile={})
    assert not c.app()["profile"]
    c.close()
    print("ok   moving, meter teardown and profile reset")
finally:
    s.close()
