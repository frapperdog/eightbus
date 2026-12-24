#!/usr/bin/env python3
"""Measures the delay the mixer itself adds, with a pulse. No sound hardware is involved."""
import os

from rig import BUILD, Session

s = Session()
try:
    s.start_daemon()
    s.ctl("route", "v1", "B1", "on")
    s.make_device("test.plain", "Audio/Sink", "FL,FR")

    def measure(out_port, in_port):
        import subprocess
        probe = s.spawn(os.path.join(BUILD, "latency-probe"), stdout=subprocess.PIPE, text=True)
        # The probe closes a loop, which PipeWire breaks by delaying one link by a buffer.
        # Linking the return first puts that delay on the pulse link, outside the measured path.
        s.link(in_port, "probe:return")
        s.link("probe:pulse", out_port)
        delay, quantum = map(int, probe.communicate(timeout=20)[0].split())
        return delay, quantum

    base, quantum = measure("test.plain:playback_FL", "test.plain:monitor_FL")
    full, _ = measure("eightbus.sink.v1:playback_FL", "eightbus.source.b1:capture_FL")
    # Every processor of the path that would not change when the pulse arrives.
    s.ctl("set", "strip.v1.eq3.low", "3", "strip.v1.eq3.high", "-3", "strip.v1.limiter.ceiling", "-1", "strip.v1.pan.y", "0.5",
          "bus.B1.eq.on", "on", "bus.B1.eq.FL.1.gain", "4", "bus.B1.limiter.on", "on", "bus.B1.trim.FL", "1")
    busy, _ = measure("eightbus.sink.v1:playback_FL", "eightbus.source.b1:capture_FL")
    s.ctl("set", "bus.B1.delay.FL", "10")
    late, _ = measure("eightbus.sink.v1:playback_FL", "eightbus.source.b1:capture_FL")
    # Noise removal at its lowest step lets the pulse through. Pitch at zero leaves it alone.
    s.make_device("test.mic", "Audio/Source/Virtual", "FL,FR")
    s.ctl("bind", "in1", "test.mic")
    s.ctl("route", "in1", "B2", "on")
    mic, _ = measure("test.mic:input_FL", "eightbus.source.b2:capture_FL")
    s.ctl("set", "strip.in1.denoise.on", "on", "strip.in1.denoise.amount", "0.1")
    clean, _ = measure("test.mic:input_FL", "eightbus.source.b2:capture_FL")
    s.ctl("set", "strip.in1.denoise.on", "off", "strip.in1.pitch.on", "on")
    pitch, _ = measure("test.mic:input_FL", "eightbus.source.b2:capture_FL")
    print(f"buffer size                                   {quantum} samples")
    print(f"probe through one plain virtual sink          {base} samples ({base / 48:.2f} ms)")
    print(f"probe through sink V1, the engine, source B1  {full} samples ({full / 48:.2f} ms)")
    print(f"added by the mixer                            {full - base} samples")
    print(f"added by EQ and limiters                      {busy - full} samples")
    print(f"added by a 10 ms bus delay                    {late - busy} samples")
    print(f"added by noise removal                        {clean - mic} samples ({(clean - mic) / 48:.2f} ms)")
    print(f"added by pitch                                {pitch - mic} samples ({(pitch - mic) / 48:.2f} ms)")
finally:
    s.close()
