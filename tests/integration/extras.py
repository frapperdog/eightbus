#!/usr/bin/env python3
"""Checks scenes, recorder, player, network streams, MIDI learn and global hotkeys in the running mixer.

Network packets stay on this computer. The MIDI controller and the desktop's shortcut portal are stand-ins.
"""
import json
import os
import socket
import struct
import subprocess
import sys
import time

import numpy

from rig import BUILD, RATE, Session, Tap, levels, tone, wait

s = Session()
failures = 0
LEVEL = 10 ** (-30 / 20)


def check(ok, text):
    global failures
    failures += not ok
    print(("ok    " if ok else "FAIL  ") + text, flush=True)


def value(key):
    return s.ctl("get", key).split(" ", 1)[1].strip()


def refused(*args):
    r = subprocess.run([os.path.join(BUILD, "eightbusctl"), *args], env=s.env, capture_output=True, text=True, timeout=10)
    return r.stderr if r.returncode else ""


def close(measured, expected):
    return abs(measured / expected - 1) < 0.02


def read_wav(path):
    """Finds the sound by itself, without any of the mixer's code. 24-bit only."""
    data = open(path, "rb").read()
    assert data[:4] == b"RIFF" and struct.unpack("<I", data[4:8])[0] == len(data) - 8
    at = 12
    while data[at:at + 4] != b"data":
        if data[at:at + 4] == b"fmt ":
            _, channels, rate, _, _, bits = struct.unpack("<HHIIHH", data[at + 8:at + 24])
        at += 8 + struct.unpack("<I", data[at + 4:at + 8])[0]
    raw = numpy.frombuffer(data[at + 8:], dtype="u1").reshape(-1, 3)
    whole = raw[:, 0].astype("i4") << 8 | raw[:, 1].astype("i4") << 16 | raw[:, 2].astype("i4") << 24
    return channels, rate, bits, (whole / 2 ** 31).reshape(-1, channels)


try:
    bus_address = "unix:path=" + s.dir + "/bus"
    # Without service folders, so that the desktop's own shortcut service is not started in here.
    with open(s.dir + "/bus.conf", "w") as f:
        f.write(f'<busconfig><type>session</type><listen>{bus_address}</listen><policy context="default">'
                '<allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>')
    s.spawn("dbus-daemon", "--nofork", "--config-file=" + s.dir + "/bus.conf")
    wait(lambda: os.path.exists(s.dir + "/bus"), "the message bus")
    s.env["DBUS_SESSION_BUS_ADDRESS"] = bus_address
    s.start_daemon()
    for i in range(5):
        s.make_device(f"test.out{i + 1}", "Audio/Sink", "FL,FR,FC,LFE,RL,RR,SL,SR")
        s.ctl("bind", f"A{i + 1}", f"test.out{i + 1}")
    tap = Tap(s)

    print("scenes")
    s.ctl("set", "strip.v1.gain", "-6", "strip.v1.route.A2.on", "on", "strip.in1.eq.2.type", "low-shelf", "strip.v1.label", "Music", "recorder.bus", "B2")
    s.ctl("scene", "save", "Late night / Ünïque. ")
    s.ctl("set", "strip.v1.gain", "0", "strip.v1.route.A2.on", "off", "strip.in1.eq.2.type", "notch", "strip.v2.mute", "on", "strip.v1.label", "Game")
    s.ctl("scene", "load", "Late night / Ünïque.")
    check([value(k) for k in ("strip.v1.gain", "strip.v1.route.A2.on", "strip.in1.eq.2.type", "strip.v2.mute")] == ["-6", "on", "low-shelf", "off"],
          "a scene brings back what it held and resets the rest")
    check([value(k) for k in ("bus.A2.device", "strip.v1.label", "recorder.bus")] == ["test.out2", "Game", "B2"], "devices, names and extras are left alone")
    check(s.ctl("scenes") == "Late night / Ünïque.\n", "its name can hold any character")
    check("unknown scene" in refused("scene", "load", "nope") and "too long" in refused("scene", "save", "x" * 33) and "no name" in refused("scene", "save", " "), "bad names are refused")
    folder = s.env["XDG_CONFIG_HOME"] + "/eightbus/scenes/"
    check(len(os.listdir(folder)) == 1, "the scene stays inside its folder")
    open(folder + "Broken.json", "w").write("{ half")
    check("unreadable scene" in refused("scene", "load", "Broken") and value("strip.v1.gain") == "-6", "a damaged scene changes nothing")
    s.ctl("scene", "delete", "Broken")
    s.ctl("set", "strip.v1.gain", "0", "strip.v1.route.A2.on", "off")

    print("player and recorder")
    tone(s.dir + "/tone.wav", [500, 700], 3, LEVEL)
    s.ctl("set", "strip.v1.route.B2.on", "on", "strip.v1.route.A1.on", "on", "player.loop", "on")
    s.ctl("play", s.dir + "/tone.wav")
    heard = tap.next_second()
    left, right = levels(heard[:, 0], [500])[0], levels(heard[:, 1], [700])[0]
    check(close(left, LEVEL) and close(right, LEVEL), f"a file plays into V1: {left:.4f} {right:.4f}")
    path = s.ctl("record").split("recording to ")[1].strip()
    check("already recording" in refused("record"), "one recording at a time")
    time.sleep(2.5)
    line = s.ctl("record", "stop")
    channels, rate, bits, sound = read_wav(path)
    check(path.endswith(" B2.wav") and (channels, rate, bits) == (2, RATE, 24) and len(sound) > 2.3 * RATE, line.strip().replace(s.dir, ""))
    left, right = levels(sound[:RATE, 0], [500])[0], levels(sound[:RATE, 1], [700])[0]
    check(close(left, LEVEL) and close(right, LEVEL), f"the recording holds bus B2: {left:.4f} {right:.4f}")
    check("File exists" in refused("record", path) and "No such file" in refused("play", "/nope.wav") and "not a WAV" in refused("play", __file__), "files are never overwritten, and unusable ones are refused")
    s.ctl("play", "stop")
    s.ctl("set", "strip.v1.gain", "-60")

    print("network")
    listener = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    listener.bind(("127.0.0.1", 0))
    listener.settimeout(3)
    free = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    free.bind(("127.0.0.1", 0))
    port = free.getsockname()[1]
    free.close()
    check("wrong address" in refused("set", "net.out.1.to", "999.1.1.1") and "too long" in refused("set", "net.out.1.name", "x" * 17), "bad addresses and names are refused")
    s.ctl("set", "strip.v1.gain", "0", "net.out.1.bus", "B2", "net.out.1.to", "127.0.0.1", "net.out.1.port", str(listener.getsockname()[1]),
          "net.out.1.name", "Desk", "net.out.1.format", "24-bit", "net.out.1.on", "on")
    s.ctl("play", s.dir + "/tone.wav")
    time.sleep(0.5)
    listener.setblocking(False)
    try:
        while listener.recv(2000):
            pass
    except BlockingIOError:
        pass
    listener.settimeout(3)
    packets = [listener.recv(2000) for _ in range(300)]
    # Checked against the published packet layout: rate 3 is 48000 Hz, sample type 2 is 24-bit.
    check(all(p[:4] == b"VBAN" and p[4] == 3 and p[6] == 1 and p[7] == 2 and p[8:24] == b"Desk" + bytes(12) and len(p) == 28 + (p[5] + 1) * 6 for p in packets), "packets have the published layout")
    numbers = [struct.unpack("<I", p[24:28])[0] for p in packets]
    check(numbers == list(range(numbers[0], numbers[0] + 300)), "packets are numbered without gaps")
    raw = numpy.frombuffer(b"".join(p[28:] for p in packets), dtype="u1").reshape(-1, 3)
    sent = ((raw[:, 0].astype("i4") << 8 | raw[:, 1].astype("i4") << 16 | raw[:, 2].astype("i4") << 24) / 2 ** 31).reshape(-1, 2)
    left, right = levels(sent[:, 0], [500])[0], levels(sent[:, 1], [700])[0]
    check(close(left, LEVEL) and close(right, LEVEL), f"they carry bus B2: {left:.4f} {right:.4f}")

    # Round trip: the mixer hears its own stream on V2.
    s.ctl("set", "net.port", str(port), "net.in.3.name", "Desk", "net.in.3.strip", "v2", "strip.v2.route.A3.on", "on", "net.in.3.on", "on", "net.out.1.port", str(port))
    time.sleep(1)
    heard = tap.next_second()
    # Its loudness, because the pitch may be off by a hair while the two clocks settle.
    left = float(numpy.sqrt((heard[:, 16] ** 2).mean() * 2))
    check(close(left, LEVEL), f"a received stream is heard on its strip: {left:.4f}")
    print("      " + s.ctl("net").strip().replace("\n", "\n      "))
    s.ctl("set", "net.in.3.from", "10.0.0.9")
    time.sleep(1)
    check("in 3  Desk  waiting" in s.ctl("net") and abs(tap.next_second()[:, 16]).max() < 1e-5, "a stream from another address is ignored")
    for junk in (b"", b"VBAN", b"VBAN" + bytes(24), b"VBAN\x03\xff\xff\x01Desk" + bytes(40), os.urandom(1400)):
        listener.sendto(junk, ("127.0.0.1", port))
    s.ctl("set", "net.in.3.on", "off", "net.out.1.on", "off")
    s.ctl("play", "stop")
    check(s.daemon.poll() is None, "broken packets do no harm")

    print("MIDI")
    check("no MIDI controller" in refused("learn", "strip.v1.gain"), "learning without a controller says so")
    controller = s.spawn(os.path.join(BUILD, "midi-source"), stdin=subprocess.PIPE)
    wait(lambda: "test.midi" in s.nodes(), "the controller")
    check(s.links_between().get(("test.midi", "eightbus.engine")) is None, "a controller is not touched before it is needed")

    def midi(*lines):
        controller.stdin.write(("\n".join(lines) + "\n").encode())
        controller.stdin.flush()
        time.sleep(0.15)

    def learn(key, *lines):
        p = s.spawn(os.path.join(BUILD, "eightbusctl"), "learn", key, stdout=subprocess.PIPE)
        wait(lambda: s.links_between().get(("test.midi", "eightbus.engine")), "the controller to be heard")
        time.sleep(0.3)
        midi(*lines)
        return p.communicate(timeout=5)[0].decode()

    check("follows cc 1 7" in learn("strip.v1.gain", "90 24 7f", "b0 07 10"), "a fader learns a knob, and ignores a key")
    check("follows note 1 36" in learn("strip.v1.mute", "b0 07 10", "90 24 7f"), "a mute learns a button")
    check("follows bend 2" in learn("bus.A1.gain", "e1 00 40"), "a bus fader learns a motor fader")
    check(value("strip.v1.mute") == "off", "the push that teaches does not switch")
    midi("b0 07 7f")
    check(value("strip.v1.gain") == "12", "a knob at its end is +12 dB")
    midi("ub0 07 00", "u90 24 40")
    check(value("strip.v1.gain") == "-60" and value("strip.v1.mute") == "on", "messages in the newer packet format work too")
    midi("80 24 00", "90 24 00", "90 24 50", "e1 7f 7f")
    check(value("strip.v1.mute") == "off" and value("bus.A1.gain") == "12", "a second push switches back, letting go does nothing")
    s.ctl("set", "strip.v1.gain", "0")
    learn("strip.v2.gain", "b0 07 40")
    midi("b0 07 50")
    check(value("strip.v1.gain") == "0" and value("strip.v2.gain") != "0" and value("midi.strip.v1.gain") == "", "a control that is learned again moves over")
    check("wrong control" in refused("set", "midi.strip.v1.mute", "bend 1") and "cannot learn" in refused("learn", "strip.v1.limiter.ceiling"), "impossible pairs are refused")
    sock = socket.socket(socket.AF_UNIX)
    sock.connect(s.env["XDG_RUNTIME_DIR"] + "/eightbus/control.sock")
    f = sock.makefile("rwb")

    def ask(**m):
        f.write(json.dumps(m).encode() + b"\n")
        f.flush()
        return json.loads(f.readline())

    ask(op="hello", protocol=1)
    s.ctl("set", "strip.v2.gain", "0")
    # 100 moves a second for a second, and how soon the last one counts.
    slowest = 0
    for i in range(20):
        start = time.perf_counter()
        controller.stdin.write(f"b0 07 {i + 1:02x}\n".encode())
        controller.stdin.flush()
        before = ask(op="get", keys=["strip.v2.gain"])["values"]
        while ask(op="get", keys=["strip.v2.gain"])["values"] == before and time.perf_counter() - start < 0.5:
            pass
        slowest = max(slowest, time.perf_counter() - start)
    check(slowest < 0.1, f"a move counts within {slowest * 1000:.0f} ms")

    print("hotkeys")
    s.ctl("set", "hotkey.strip.in1.mute", "on", "hotkey.scene.Late night / Ünïque.", "on")
    time.sleep(1)
    check("does not offer" in refused("hotkeys"), "a desktop without the service is reported")
    portal = s.spawn(os.path.join(BUILD, "fake-portal"), stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    lines = [portal.stdout.readline().decode().strip() for _ in range(3)]
    check(lines == ["ready", "register eightbus", 'bind [scene.Late night / Ünïque.|Load scene "Late night / Ünïque."] [strip.in1.mute|Mute Input 1]'],
          "the mixer signs in once the service appears: " + lines[2])
    time.sleep(0.3)
    check(s.ctl("hotkeys").split("\n")[1] == "strip.in1.mute  Ctrl+F2", "the chosen keys are shown")

    def press(line):
        portal.stdin.write((line + "\n").encode())
        portal.stdin.flush()
        time.sleep(0.2)

    press("press strip.in1.mute")
    check(value("strip.in1.mute") == "on", "a hotkey mutes")
    press("press strip.in1.mute")
    check(value("strip.in1.mute") == "off", "and unmutes")
    s.ctl("set", "strip.v1.gain", "-20")
    press("press scene.Late night / Ünïque.")
    check(value("strip.v1.gain") == "-6", "a hotkey loads a scene")
    press("keys")
    check("Meta+M" in s.ctl("hotkeys"), "keys changed in the desktop's settings are shown")
    s.ctl("set", "hotkey.strip.v1.route.A1.on", "on")
    line = portal.stdout.readline().decode().strip()
    line = portal.stdout.readline().decode().strip() if line == "Close" else line
    check("[strip.v1.route.A1.on|Connect Game to A1]" in line and line.count("[") == 3, "a new hotkey is added with a new session: " + line)
    s.ctl("scene", "delete", "Late night / Ünïque.")
    portal.stdout.readline()
    check(portal.stdout.readline().decode().count("[") == 2, "a deleted scene gives up its hotkey")

    print("restart")
    path = s.ctl("record").split("recording to ")[1].strip()
    time.sleep(0.5)
    s.ctl("stop")
    s.daemon.wait(5)
    check(s.daemon.returncode == 0 and len(read_wav(path)[3]) > 0.3 * RATE, "stopping the mixer finishes a recording")
    s.start_daemon()
    midi("b0 07 7f")
    wait(lambda: s.links_between().get(("test.midi", "eightbus.engine")), "the controller")
    midi("b0 07 7e")
    check(value("strip.v2.gain") not in ("0", "-6"), "learned controls work after a restart")
    check(value("net.out.1.name") == "Desk" and value("hotkey.strip.in1.mute") == "on", "network and hotkey settings are kept")
finally:
    s.close()
print(f"{failures} failures")
sys.exit(bool(failures))
