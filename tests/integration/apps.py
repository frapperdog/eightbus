#!/usr/bin/env python3
"""Checks that apps can be moved between strips, and that remembered ones find their way back. Makes no sound."""
import json
import os
import signal
import subprocess
import tempfile
import sys
import time

from rig import Session, tone, wait

s = Session(1024)
failures = 0


def check(ok, text):
    global failures
    failures += not ok
    print(("ok    " if ok else "FAIL  ") + text, flush=True)


def play(name, title="Song", **more):
    props = {"application.name": name, "application.process.binary": name.lower(), "media.name": title, "node.name": f"{name}.{title}", **more}
    return s.spawn("pw-play", "-P", json.dumps(props), s.dir + "/tone.wav")


def end(proc):
    proc.terminate()
    proc.wait(5)
    time.sleep(0.3)


def places(node):
    return {to for (out, to), n in s.links_between().items() if out == node and to}


def goes_to(node, place, timeout=6.0):
    """Waits for the place, then makes sure that it lasts."""
    try:
        wait(lambda: places(node) == {place}, "", timeout)
    except RuntimeError:
        print(f"      {node} is at {places(node)}, not {place}")
        return False
    time.sleep(0.5)
    if places(node) != {place}:
        print(f"      {node} left {place} for {places(node)}")
    return places(node) == {place}


def apps():
    return [line.split("  ") for line in s.ctl("apps").splitlines()]


def number(title):
    return next(str(o["id"]) for o in s.dump() if o["type"].endswith(":Node") and o["info"]["props"].get("node.name") == title)


V1, V2, V3 = (f"eightbus.sink.v{i}" for i in (1, 2, 3))
OUT, OTHER = "test.speakers", "test.headset"
try:
    s.make_device(OUT, "Audio/Sink", "FL,FR")
    s.make_device(OTHER, "Audio/Sink", "FL,FR")
    tone(s.dir + "/tone.wav", [1000, 1000], 90, 0.01)
    s.start_daemon()
    s.run("pw-metadata", "0", "default.configured.audio.sink", json.dumps({"name": OUT}), "Spa:String:JSON")

    print("moving")
    spotify = play("Spotify")
    check(goes_to("Spotify.Song", OUT), "an app nobody assigned plays where the desktop sends it")
    s.ctl("move", "spotify", "v2")
    check(goes_to("Spotify.Song", V2), "a whole app moves to V2")
    check(["v2", "spotify"] in [a[1:3] for a in apps()], "and is listed there")
    s.ctl("move", number("Spotify.Song"), "v3")
    check(goes_to("Spotify.Song", V3), "one stream moves by its number")
    # The session manager now and then leaves a moved stream without links. The mixer has to notice that.
    song = number("Spotify.Song")
    for link in [str(o["id"]) for o in s.dump() if o["type"].endswith(":Link") and str(o["info"]["output-node-id"]) == song]:
        s.run("pw-cli", "destroy", link)
    wait(lambda: places("Spotify.Song") == set(), "links did not go away")
    # Sample the entire metadata history. Checking only the final destination misses a brief detour.
    with tempfile.TemporaryFile(mode="w+") as history:
        monitor = s.spawn("stdbuf", "-oL", "pw-metadata", "-m", song, "target.object", stdout=history)
        try:
            wait(lambda: os.fstat(history.fileno()).st_size > 0, "metadata monitor did not start")
            s.ctl("move", song, "v3")
            check(goes_to("Spotify.Song", V3), "a stream that lost its links gets them back")
            check(any(a[0] == "app." + song and a[-1] == "connected" for a in apps()), "the link is confirmed")
        finally:
            monitor.terminate()
            monitor.wait(5)
        history.seek(0)
        targets = history.read()
        check(V3 in targets and V1 not in targets and V2 not in targets, "repair never targets another strip")
    s.ctl("move", "spotify", "default")
    check(goes_to("Spotify.Song", OUT), "default gives it back to the desktop")
    s.ctl("move", "spotify", "v2")
    goes_to("Spotify.Song", V2)
    end(spotify)
    spotify = play("Spotify")
    check(goes_to("Spotify.Song", OUT), "a move that was not remembered ends with the app")

    print("several streams")
    firefox = [play("Firefox", "Tab1"), play("Firefox", "Tab2")]
    goes_to("Firefox.Tab1", OUT), goes_to("Firefox.Tab2", OUT)
    s.ctl("move", number("Firefox.Tab1"), "v1")
    check(goes_to("Firefox.Tab1", V1) and places("Firefox.Tab2") == {OUT}, "one of two streams moves alone")
    s.ctl("move", "firefox", "v3")
    check(goes_to("Firefox.Tab1", V3) and goes_to("Firefox.Tab2", V3), "the whole app moves together")
    for p in firefox:
        end(p)

    print("remembering")
    s.ctl("move", "spotify", "v2")
    goes_to("Spotify.Song", V2)
    s.ctl("remember", "spotify")
    s.ctl("remember", "vesktop", "v3")
    check("spotify  v2  Spotify  playing" in s.ctl("remembered") and "vesktop  v3" in s.ctl("remembered"), "both are listed, also the one that never ran")
    end(spotify)
    spotify, vesktop = play("Spotify"), play("Vesktop", "Call")
    check(goes_to("Spotify.Song", V2) and goes_to("Vesktop.Call", V3), "Spotify starts in V2 and Vesktop in V3")
    s.ctl("move", "spotify", "v1")
    end(spotify)
    spotify = play("Spotify")
    check(goes_to("Spotify.Song", V1), "moving a remembered app changes what is remembered")

    print("against the desktop's own choice")
    other = next(str(o["info"]["props"]["object.serial"]) for n, o in s.nodes().items() if n == OTHER)
    time.sleep(2)
    s.run("pw-metadata", number("Spotify.Song"), "target.object", other, "Spa:Id")
    check(goes_to("Spotify.Song", OTHER), "the desktop's sound settings can still move it")
    end(spotify)
    spotify = play("Spotify")
    check(goes_to("Spotify.Song", V1), "the next start goes back to the remembered strip")

    print("restarts")
    os.kill(s.daemon.pid, signal.SIGKILL)
    s.daemon.wait()
    s.start_daemon()
    check(goes_to("Spotify.Song", V1), "still in V1 after the mixer crashed and came back")
    s.ctl("stop")
    s.daemon.wait(5)
    check(goes_to("Spotify.Song", OUT), "with the mixer stopped, the app is heard on the desktop's output")
    s.start_daemon()
    check(goes_to("Spotify.Song", V1) and goes_to("Vesktop.Call", V3), "both return when the mixer starts again")
    end(vesktop)
    s.stop_wireplumber()
    s.wireplumber = s.spawn("dbus-run-session", "wireplumber", start_new_session=True)
    check(goes_to("Spotify.Song", V1, 10), "still in V1 after the session manager restarted")
    vesktop = play("Vesktop", "Call")
    check(goes_to("Vesktop.Call", V3), "and newly started apps are still sent to their strip")

    print("forgetting")
    s.ctl("forget", "spotify")
    check(goes_to("Spotify.Song", V1), "a forgotten app stays until it is closed")
    end(spotify)
    spotify = play("Spotify")
    check(goes_to("Spotify.Song", OUT), "and then starts where the desktop sends it")
    check("spotify" not in s.ctl("remembered"), "it is off the list")

    print("a program that uses PulseAudio")
    pulse = s.spawn("pipewire-pulse")
    wait(lambda: os.path.exists(os.path.join(s.env["XDG_RUNTIME_DIR"], "pulse", "native")), "pipewire-pulse")
    s.ctl("remember", "game", "v1")
    game = s.spawn("paplay", "--client-name=Game", "--stream-name=Engine", "--property=application.process.binary=game", "--property=node.name=Game.Engine", s.dir + "/tone.wav")
    name = wait(lambda: next((n for n in s.nodes() if n and n.startswith("Game")), None), "the game's stream")
    check(goes_to(name, V1), "starts in V1")
    end(game)

    print("mistakes")
    for args, words in ((("move", "nobody", "v1"), "unknown app"), (("move", "spotify", "in1"), "unknown strip"), (("forget", "nobody"), "unknown app"),
                        (("remember", "nobody"), "unknown app"), (("remember", "spotify", "A1"), "unknown strip")):
        try:
            s.ctl(*args)
            check(False, " ".join(args) + " should be refused")
        except RuntimeError as error:
            check(words in str(error), f"{' '.join(args)}: {words}")
finally:
    s.close()
print(f"{failures} failures")
sys.exit(bool(failures))
