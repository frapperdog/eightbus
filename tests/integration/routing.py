#!/usr/bin/env python3
"""Routing, crash recovery, unplugging and clean stop. Exits non-zero on failure."""
import os
import signal
import sys
import time

from rig import BUSES, CHANNELS, STRIPS, Session, Tap, levels, tone, wait

AMPLITUDE = 10 ** (-30 / 20)
SILENCE = AMPLITUDE * 1e-3  # 60 dB below the tone
failures = []


def check(ok, text):
    print(("ok    " if ok else "FAIL  ") + text, flush=True)
    if not ok:
        failures.append(text)


def strip_channels(strip):
    return 8 if strip.startswith("v") else 2


frequencies = {}
for name in STRIPS:
    for c in range(strip_channels(name)):
        frequencies[name, c] = 200 + 100 * len(frequencies)
ALL = list(frequencies.items())

s = Session()
try:
    # Stand-ins for hardware: five microphones and five outputs.
    for i in range(1, 6):
        s.make_device(f"test.mic{i}", "Audio/Source/Virtual", "FL,FR")
        s.make_device(f"test.out{i}", "Audio/Sink", CHANNELS)
    s.start_daemon()
    nodes = s.nodes()
    status = s.run("wpctl", "status")
    check(all(f"Eightbus {x}" in status for x in ("V1", "V2", "V3", "B1", "B2", "B3")), "wpctl lists 3 virtual sinks and 3 virtual sources")
    for i in range(1, 6):
        s.ctl("bind", f"in{i}", f"test.mic{i}")
        s.ctl("bind", f"A{i}", f"test.out{i}")
    wait(lambda: s.links_between().get(("eightbus.engine", "test.out5")) == 8, "bus links")

    for strip in STRIPS:
        n = strip_channels(strip)
        path = f"{s.dir}/{strip}.wav"
        tone(path, [frequencies[strip, c] for c in range(n)], 120, AMPLITUDE)
        virtual = strip.startswith("v")
        s.spawn("pw-play", "--target", f"eightbus.sink.{strip}" if virtual else "0", "--channel-map",
                CHANNELS if virtual else "FL,FR", "-P", "{ node.name=play.%s }" % strip, path)
        if not virtual:
            for ch in ("FL", "FR"):
                s.link(f"play.{strip}:output_{ch}", f"test.mic{strip[2]}:input_{ch}")
    tap = Tap(s)
    audio = None

    def settle():
        global audio
        audio = tap.next_second()

    def heard(bus):
        b = BUSES.index(bus) * 8
        return levels(audio[:, b:b + 8].sum(axis=1), [f for _, f in ALL])

    def per_channel(bus):
        b = BUSES.index(bus) * 8
        return [levels(audio[:, b + c], [f for _, f in ALL]) for c in range(8)]

    def misrouted(shift):
        bad = []
        for b, bus in enumerate(BUSES):
            strip = STRIPS[(b - shift) % 8]
            for c, found in enumerate(per_channel(bus)):
                for ((source, sc), _), level in zip(ALL, found):
                    wanted = source == strip and sc == c
                    if wanted and abs(level / AMPLITUDE - 1) > 0.001 or not wanted and level > SILENCE:
                        bad.append(f"{source}.{sc} on {bus} ch{c}: {level:.6f}")
        return bad

    def verify(shift, label):
        """Strip s feeds only bus s+shift. Every bus must carry that strip and nothing else.

        A dropout smears the measurement, so a bad second is measured again and reported.
        Wrong routing would fail every time. Dropouts themselves are soak.py's job.
        """
        for attempt in range(1, 4):
            settle()
            bad = misrouted(shift)
            if not bad:
                break
        note = f" (measured {attempt} times because of dropouts)" if attempt > 1 and not bad else ""
        check(not bad, f"{label}: every bus carries only its own strip{note}" + (": " + "; ".join(bad[:4]) if bad else ""))

    for shift in range(8):
        for b, bus in enumerate(BUSES):
            s.ctl("set", *[x for i, st in enumerate(STRIPS) for x in (f"strip.{st}.route.{bus}.on", "on" if (i + shift) % 8 == b else "off")])
        verify(shift, f"routing pattern {shift + 1} of 8")

    # The last pattern is still active: strip s feeds bus s+7.
    s.ctl("set", "strip.v1.gain", "-6", "strip.v2.mute", "on", "bus.A1.gain", "-12")
    settle()
    v1, v2, a1 = heard("A5")[10], heard("B1")[18], heard("A1")[2]
    check(abs(v1 / AMPLITUDE / 10 ** (-6 / 20) - 1) < 0.002, "strip gain of -6 dB is -6 dB")
    check(v2 < SILENCE, "mute silences a strip")
    check(abs(a1 / AMPLITUDE / 10 ** (-12 / 20) - 1) < 0.002, "bus gain of -12 dB is -12 dB")
    s.ctl("set", "strip.v1.solo", "on")
    settle()
    check(heard("A5")[10] > AMPLITUDE / 3 and heard("A1")[2] < SILENCE, "solo silences the other strips")
    s.ctl("set", "strip.v1.solo", "off")

    before = s.ctl("get")
    ids = {n: o["id"] for n, o in s.nodes().items() if n and n.startswith(("eightbus.sink", "eightbus.source"))}
    time.sleep(0.7)
    s.daemon.send_signal(signal.SIGKILL)
    s.daemon.wait()
    time.sleep(1)
    links = s.links_between()
    after_crash = {n: o["id"] for n, o in s.nodes().items() if n and n.startswith(("eightbus.sink", "eightbus.source"))}
    check(after_crash == ids, "virtual devices survive kill -9")
    check(links.get(("play.v1", "eightbus.sink.v1")) == 8, "apps stay on their virtual sink during the crash")
    s.start_daemon()
    check(s.ctl("get") == before, "routing, gains and devices are restored after kill -9")
    again = {n: o["id"] for n, o in s.nodes().items() if n and n.startswith(("eightbus.sink", "eightbus.source"))}
    check(again == ids, "the restarted daemon adopts the same devices, without duplicates")
    wait(lambda: s.links_between().get(("eightbus.engine", "test.out5")) == 8, "links after restart")
    settle()
    check(abs(heard("A5")[10] / AMPLITUDE / 10 ** (-6 / 20) - 1) < 0.002, "audio flows again at the restored level")

    # Unplug and replug an output.
    s.run("pw-cli", "destroy", str(s.nodes()["test.out3"]["id"]))
    wait(lambda: "A3=-" in s.ctl("status"), "A3 to show as disconnected")
    check(True, "an unplugged output shows as disconnected")
    s.make_device("test.out3", "Audio/Sink", CHANNELS)
    wait(lambda: s.links_between().get(("eightbus.engine", "test.out3")) == 8, "A3 to be linked again")
    check(True, "it is linked again when it returns")

    # A stereo app must stay stereo.
    path = f"{s.dir}/stereo.wav"
    tone(path, [5000, 5100], 20, AMPLITUDE)
    s.ctl("set", "strip.v1.gain", "0")
    s.spawn("pw-play", "--target", "eightbus.sink.v1", "-P", "{ node.name=play.stereo }", path)
    time.sleep(1)
    settle()
    spread = [max(levels(audio[:, 32 + c], [5000, 5100])) for c in range(8)]
    check(min(spread[:2]) > AMPLITUDE * 0.99 and max(spread[2:]) < SILENCE,
          "a stereo app stays on front left and right" + f" (levels {[round(x / AMPLITUDE, 3) for x in spread]})")

    # Surround sound on a stereo device: nothing but LFE may go missing.
    s.run("pw-cli", "destroy", str(s.nodes()["test.out5"]["id"]))
    wait(lambda: "A5=-" in s.ctl("status"), "A5 to show as disconnected")
    s.make_device("test.out5", "Audio/Sink", "FL,FR")
    wait(lambda: s.links_between().get(("eightbus.engine", "test.out5")) == 2, "the stereo device to be linked")
    for c, name in enumerate(("FL", "FR")):
        s.link(f"test.out5:monitor_{name}", f"tap:{32 + c}")
    settle()
    fold = 10 ** (-3 / 20)
    wanted = [[1, 0, fold, 0, fold, 0, fold, 0], [0, 1, fold, 0, 0, fold, 0, fold]]
    found = [[x / AMPLITUDE for x in levels(audio[:, 32 + c], [frequencies["v1", i] for i in range(8)])] for c in range(2)]
    check(all(abs(f - w) < 0.002 for fs, ws in zip(found, wanted) for f, w in zip(fs, ws)),
          f"a stereo device plays the center and surrounds too (left {[round(x, 3) for x in found[0]]})")

    r = s.ctl("set", "strip.v1.gain", "-3", "strip.v2.gain", "99", check=False)
    check("strip.v1.gain 0\n" in s.ctl("get", "strip.v1.gain"), "a bad value rejects the whole change")
    s.ctl("bind", "in1", "eightbus.source.b1", check=False)
    check("test.mic1" in s.ctl("get", "strip.in1.device"), "a strip cannot be bound to our own device")

    # PipeWire itself restarts.
    s.pipewire.terminate()
    s.pipewire.wait()
    s.stop_wireplumber()
    time.sleep(0.5)
    s.start_pipewire()
    wait(s.engine_ready, "recovery after a PipeWire restart", 15)
    check(s.daemon.poll() is None, "the daemon rebuilds everything after PipeWire restarts")

    s.daemon.send_signal(signal.SIGKILL)
    s.daemon.wait()
    out = s.ctl("cleanup")
    check("removed 6" in out and not any(n and n.startswith("eightbus.") for n in s.nodes()), "cleanup removes devices left by a crash")
    s.start_daemon()
    s.daemon.send_signal(signal.SIGTERM)
    code = s.daemon.wait(10)
    check(code == 0 and not any(n and n.startswith("eightbus.") for n in s.nodes()), "a normal stop leaves no devices behind")
except Exception as error:  # noqa: BLE001 - report and keep the log
    check(False, f"{type(error).__name__}: {error}")
finally:
    if failures:
        s.log.flush()
        with open(f"{s.dir}/log") as f:
            print("".join(line for line in f if "wp-" not in line and "s-monitors" not in line)[-3000:])
    s.close()
print(f"\n{len(failures)} failure(s)")
sys.exit(bool(failures))
