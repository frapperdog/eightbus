"""A private PipeWire session with its own runtime, config and state folders.

Nothing here can see or change the desktop's audio. PW_PREFIX selects a PipeWire
install other than the system one.
"""
import json
import math
import os
import shutil
import signal
import socket
import struct
import subprocess
import tempfile
import time

PREFIX = os.environ.get("PW_PREFIX", "")
BUILD = os.path.abspath(os.environ.get("EIGHTBUS_BUILD", "build"))
RATE = 48000
CHANNELS = "FL,FR,FC,LFE,RL,RR,SL,SR"
STRIPS = ["in1", "in2", "in3", "in4", "in5", "v1", "v2", "v3"]
BUSES = ["A1", "A2", "A3", "A4", "A5", "B1", "B2", "B3"]


class Session:
    def __init__(self, quantum=256, *, fixed_quantum=False):
        if quantum not in (64, 128, 256, 512, 1024, 2048):
            raise ValueError("Unsupported test quantum")
        self.dir = tempfile.mkdtemp(prefix="eightbus-")
        env = {k: v for k, v in os.environ.items() if not k.startswith(("PIPEWIRE", "PULSE", "XDG", "DBUS"))}
        for name in ("RUNTIME_DIR", "STATE_HOME", "CONFIG_HOME", "DATA_HOME", "CACHE_HOME"):
            env["XDG_" + name] = os.path.join(self.dir, name.lower())
            os.makedirs(env["XDG_" + name], mode=0o700)
        env["HOME"] = self.dir
        env["EIGHTBUS_QUANTUM"] = str(quantum)
        if PREFIX:
            env["PATH"] = f"{PREFIX}/bin:{env['PATH']}"
            env["LD_LIBRARY_PATH"] = f"{PREFIX}/lib"
        drop = os.path.join(env["XDG_CONFIG_HOME"], "pipewire", "pipewire.conf.d")
        os.makedirs(drop)
        # Pin only the private soak graph. No desktop settings or global metadata changes.
        maximum = f" default.clock.max-quantum = {quantum}" if fixed_quantum else ""
        with open(os.path.join(drop, "test.conf"), "w") as f:
            f.write("context.properties.rules = [ { matches = [ { cpu.vm.name = !null } ] actions = { update-props = {"
                    f" default.clock.min-quantum = {quantum} default.clock.quantum = {quantum}{maximum} }} }} }} ]\n"
                    f"context.properties = {{ default.clock.quantum = {quantum} default.clock.min-quantum = {quantum}{maximum} }}\n")
        # Without this WirePlumber would open the real sound cards, Bluetooth and cameras,
        # and compete with the desktop for them.
        drop = os.path.join(env["XDG_CONFIG_HOME"], "wireplumber", "wireplumber.conf.d")
        os.makedirs(drop)
        with open(os.path.join(drop, "no-hardware.conf"), "w") as f:
            f.write("wireplumber.profiles = { main = { hardware.audio = disabled hardware.bluetooth = disabled "
                    "hardware.video-capture = disabled } }\n")
        self.env = env
        self.procs = []
        self.pipewire = self.wireplumber = self.daemon = None
        self.log = open(os.path.join(self.dir, "log"), "w")
        self.start_pipewire()

    def use_pretend_screen(self):
        """Windows draw into memory, on a screen that is large enough for the default size."""
        path = os.path.join(self.dir, "screen.json")
        with open(path, "w") as f:
            json.dump({"screens": [{"name": "test", "x": 0, "y": 0, "width": 1920, "height": 1080, "logicalDpi": 96, "dpr": 1}]}, f)
        self.env.update(QT_QPA_PLATFORM=f"offscreen:configfile={path}", QT_QUICK_BACKEND="software")

    def spawn(self, *cmd, **kw):
        proc = subprocess.Popen(cmd, env=self.env, stdout=kw.pop("stdout", self.log), stderr=self.log, **kw)
        self.procs.append(proc)
        return proc

    def run(self, *cmd, check=True):
        r = subprocess.run(cmd, env=self.env, capture_output=True, text=True, timeout=40)
        if check and r.returncode:
            raise RuntimeError(f"{' '.join(cmd)}: {r.stderr or r.stdout}")
        return r.stdout

    def start_pipewire(self):
        self.pipewire = self.spawn("pipewire")
        wait(lambda: os.path.exists(os.path.join(self.env["XDG_RUNTIME_DIR"], "pipewire-0")), "pipewire")
        self.log.flush()
        self.wireplumber = self.spawn("dbus-run-session", "wireplumber", start_new_session=True)
        time.sleep(1)
        self.refuse_hardware()

    def refuse_hardware(self):
        """Stops the test at once if any real device turned up in the private session."""
        found = [o["info"]["props"].get("device.name") for o in self.dump() if o["type"].endswith(":Device")]
        with open(self.log.name) as f:
            monitors = [line.strip() for line in f if "createMonitor" in line]
        if found or monitors:
            self.close()
            raise RuntimeError(f"the private session looked for real hardware: {found or monitors[:2]}")

    def start_daemon(self):
        self.daemon = self.spawn(os.path.join(BUILD, "eightbusd"))
        wait(self.engine_ready, "virtual devices and links", 10)

    def ctl(self, *args, check=True):
        return self.run(os.path.join(BUILD, "eightbusctl"), *args, check=check)

    def dump(self):
        return json.loads(self.run("pw-dump", "-N") or "[]")

    def nodes(self, objects=None):
        return {o["info"]["props"].get("node.name"): o for o in objects or self.dump() if o["type"].endswith(":Node")}

    def links_between(self):
        """Counts active-or-idle links per (output node name, input node name)."""
        objects = self.dump()
        names = {o["id"]: o["info"]["props"].get("node.name") for o in objects if o["type"].endswith(":Node")}
        count = {}
        for o in objects:
            if o["type"].endswith(":Link"):
                pair = (names.get(o["info"]["output-node-id"]), names.get(o["info"]["input-node-id"]))
                count[pair] = count.get(pair, 0) + 1
        return count

    def engine_ready(self):
        links = self.links_between()
        return all(links.get((f"eightbus.sink.v{i}", "eightbus.engine")) == 8 and links.get(("eightbus.engine", f"eightbus.source.b{i}")) == 8
                   for i in (1, 2, 3))

    def make_device(self, name, media_class, channels):
        self.run("pw-cli", "create-node", "adapter",
                 "{ factory.name=support.null-audio-sink node.name=%s node.description=%s media.class=%s "
                 "object.linger=true audio.position=[%s] }" % (name, name, media_class, channels))

    def link(self, out_port, in_port):
        wait(lambda: subprocess.run(["pw-link", out_port, in_port], env=self.env, capture_output=True, text=True)
             .returncode == 0 or None, f"link {out_port} -> {in_port}")

    def stop_wireplumber(self):
        """dbus-run-session does not take its bus daemon down with it, so stop the whole group."""
        try:
            os.killpg(self.wireplumber.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
        self.wireplumber.wait(5)

    def close(self, keep=False):
        for proc in reversed(self.procs):
            if proc.poll() is None:
                proc.terminate()
        self.stop_wireplumber()
        for proc in self.procs:
            try:
                proc.wait(5)
            except subprocess.TimeoutExpired:
                proc.kill()
        self.log.close()
        if not keep:
            shutil.rmtree(self.dir, ignore_errors=True)


class Client:
    """A plain connection to the running mixer."""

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

    def app(self, key="player"):
        return next((a for a in self.request("apps")["apps"] if a["app"] == key), None)

    def close(self):
        self.io.close()
        self.sock.close()


def wait(condition, what, timeout=10.0):
    end = time.time() + timeout
    while time.time() < end:
        result = condition()
        if result:
            return result
        time.sleep(0.05)
    raise RuntimeError(f"timed out waiting for {what}")


def tone(path, frequencies, seconds, amplitude):
    """32-bit float WAV with one sine per channel."""
    frames = int(RATE * seconds)
    table = [[amplitude * math.sin(2 * math.pi * f * i / RATE) for i in range(RATE)] for f in frequencies]
    data = bytearray()
    second = b"".join(struct.pack(f"<{len(table)}f", *(row[i] for row in table)) for i in range(RATE))
    for _ in range(math.ceil(seconds)):
        data += second
    data = bytes(data[: frames * 4 * len(frequencies)])
    n = len(frequencies)
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " +
                struct.pack("<IHHIIHH", 16, 3, n, RATE, RATE * 4 * n, 4 * n, 32) + b"data" + struct.pack("<I", len(data)) + data)


class Tap:
    """Hears all eight buses at once, sample-accurately. A buses are read from the stand-in outputs."""

    FRAMES = 48000 * 4

    def __init__(self, session):
        import numpy
        self.np = numpy
        path = tempfile.mktemp(prefix="eightbus-tap-", dir="/dev/shm")
        session.spawn(os.path.join(BUILD, "tap"), path)
        wait(lambda: "tap" in session.nodes(), "the tap")
        self.session = session
        for bus in range(8):
            self.link_bus(bus)
        self.head = numpy.memmap(path, dtype="<i8", mode="r", shape=(1,))
        self.ring = numpy.memmap(path, dtype="<f4", mode="r", offset=4096, shape=(self.FRAMES, 64))
        os.unlink(path)

    def link_bus(self, bus):
        source = f"test.out{bus + 1}:monitor_" if bus < 5 else f"eightbus.source.b{bus - 4}:capture_"
        for c, name in enumerate(CHANNELS.split(",")):
            self.session.link(source + name, f"tap:{bus * 8 + c}")

    def position(self):
        return int(self.head[0])

    def read(self, start, frames):
        """Frames [start, start+frames) of all 64 channels."""
        wait(lambda: self.position() >= start + frames, "audio to arrive")
        data = self.np.array(self.ring[self.np.arange(start, start + frames) % self.FRAMES])
        if self.position() - start > self.FRAMES:
            raise RuntimeError("read too late, audio was overwritten")
        return data

    def next_second(self, settle=0.6):
        """One second of audio that starts well after now, so earlier changes have taken effect."""
        return self.read(self.position() + int(settle * RATE), RATE)


def levels(signal, frequencies):
    """Amplitude of each whole-number frequency in one second of a signal."""
    import numpy
    spectrum = numpy.abs(numpy.fft.rfft(signal[:RATE])) * 2 / RATE
    return [float(spectrum[f]) for f in frequencies]
