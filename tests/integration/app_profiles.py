"""0.6.2 app preferences and live meters in the private session used by apps.py."""
import json
import os
import time

from rig import Client, Session, tone, wait


def play():
    props = {"application.name": "Player", "application.process.binary": "player", "node.name": "Player.Audio"}
    return s.spawn("pw-play", "-P", json.dumps(props), s.dir + "/tone.wav")


s = Session()
try:
    s.make_device("test.speakers", "Audio/Sink", "FL,FR")
    tone(s.dir + "/tone.wav", [500, 1000], 60, 0.1)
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
    # Switching the meters must not disturb what is said about the route.
    time.sleep(1)
    watcher = Client(s)
    watcher.request("subscribe", topics=["apps"])
    for on in [False, True] * 10:
        m.request("subscribe", topics=["meters"], appPeaks=on)
        time.sleep(0.3)
    watcher.sock.settimeout(0.5)
    routes = []
    try:
        while True:
            routes += [x["route"] for x in json.loads(watcher.io.readline()).get("apps", []) if x["app"] == "player"]
    except TimeoutError:
        pass
    watcher.close()
    assert routes and set(routes) == {"connected"}, f"routes seen while switching the meters: {routes}"
    print("ok   the route stays confirmed while the meters are switched")
    m.close()
    wait(lambda: not any(n and n.startswith("eightbus.peak.") for n in s.nodes()), "passive meter teardown")
    assert c.app()["route"] == "connected"
    # One command for the whole app: what plays now and what is remembered.
    s.ctl("level", "player", "volume", "40")
    s.ctl("level", "player", "mute", "on")
    wait(lambda: abs(c.app()["volume"] - 40) < 0.5 and c.app()["mute"], "the app's new levels")
    assert c.app()["profile"]["volume"] == 40 and c.app()["profile"]["mute"] is True
    s.ctl("set", f'app.{c.app()["id"]}.volume', "70")
    wait(lambda: abs(c.app()["volume"] - 70) < 0.5, "the stream's own volume")
    assert c.app()["profile"]["volume"] == 40, "a single stream changed what is remembered"
    for wrong in (("nobody", "volume", "40"), ("player", "volume", "101"), ("player", "mute", "3")):
        try:
            s.ctl("level", *wrong)
        except RuntimeError:
            continue
        raise AssertionError(f"accepted {wrong}")
    second = play()
    wait(lambda: len([a for a in c.request("apps")["apps"] if a["app"] == "player" and abs(a["volume"] - 40) < 0.5]) == 1, "a second stream at the remembered level")
    s.ctl("level", "player", "volume", "35")
    wait(lambda: sorted(round(a["volume"]) for a in c.request("apps")["apps"] if a["app"] == "player") == [20, 35], "both streams in proportion")
    second.terminate()
    second.wait(5)
    print("ok   eightbusctl level changes the app and what is remembered")
    c.request("app.profile", app="player", profile={})
    assert not c.app()["profile"]
    c.close()
    print("ok   moving, meter teardown and profile reset")
finally:
    s.close()
