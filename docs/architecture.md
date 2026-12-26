# eightbus: architecture

Sections 9 to 13 list what has been checked by running it, with PipeWire 1.6.12 and WirePlumber 0.5.21.

## 1. Layers

```
 apps (browser, game, call)          microphones, interfaces
        │                                     │
        ▼                                     ▼
 ┌─────────────── PipeWire graph + WirePlumber ───────────────┐
 │  virtual sinks v1–v3    virtual sources b1–b3    ALSA nodes │
 └───────┬───────────────────────▲──────────────────▲─────────┘
         │ 34 input ports        │   64 output ports│
         ▼                       │                  │
 ┌───────────────────── eightbusd (daemon) ───────────────────┐
 │  engine: one pw_filter, one real-time callback             │
 │  control: device binding, links, state, JSON socket        │
 └──────────────▲───────────────────────────▲─────────────────┘
                │ Unix socket               │
        eightbus (Qt 6 UI)           eightbusctl (CLI)
 ─────────────────────────────────────────────────────────────
 kernel: existing ALSA drivers (USB, HDA, …). No module of ours.
```

**Why no kernel module is needed.** The kernel's ALSA drivers already run the hardware. PipeWire can create devices that exist only in user space, and apps see them as ordinary outputs and microphones, through the native, PulseAudio, JACK and ALSA interfaces. Limitation: a program that opens a raw `hw:` ALSA device bypasses PipeWire and therefore the mixer.

## 2. Node graph

| Node | How it is made | `media.class` |
|---|---|---|
| `eightbus.sink.v1`–`v3` | `adapter` factory with `support.null-audio-sink`, 8 channels | `Audio/Sink` |
| `eightbus.source.b1`–`b3` | same factory | `Audio/Source/Virtual` |
| `eightbus.engine` | `pw_filter` with one port per channel, 32-bit float | none, so it is not offered to apps |

- **Playback path:** app → virtual sink → its monitor ports → engine → ALSA sink.
- **Capture path:** ALSA source → engine → virtual source → app.
- Within one graph cycle each node runs after the nodes that feed it. The virtual devices should therefore add no extra buffer of delay.
- The daemon creates every engine link itself, matching channels by name. A stereo device gets only FL and FR of its bus, and the graph tells the engine so, which then folds the other channels into those two (D66 in [decisions.md](decisions.md)).
- If a program both records from a B bus and plays into a virtual strip as a single node, the graph contains a loop. PipeWire detects this and marks the link as feedback. Two separate streams, which most call apps use, do not form a loop.

### Device binding
- A binding stores the PipeWire `node.name`, never the numeric ID, which changes on every reconnect.
- The daemon watches the registry. When the named node disappears, the strip or bus shows "disconnected" and keeps its settings. When it returns, links are rebuilt.
- Two identical USB devices can swap names if they move ports. The UI will show the full name so this is visible.

### Moving apps
- The daemon moves a stream by writing its target to the session manager's `default` metadata, as desktop sound settings do. It works for native and PulseAudio programs. Streams marked `node.dont-move` or `node.dont-reconnect` stay.
- The target is the name of the virtual device, not its number. The app then finds its way back after the mixer was restarted, and WirePlumber does not store the move as its own.
- A stream is sent to its strip as soon as it appears, within some 20 ms in tests. WirePlumber may restore an older choice of its own just after that, so for 2 seconds the daemon repeats its own. A later move in the desktop's sound settings is respected until the app starts again.
- Each stream owns a single verification timer. A new move restarts it. After 300 ms with no outgoing links, the daemon can connect matching audio ports directly to the requested virtual sink. It never redirects a stream through another strip. A desktop move releases the repair links. Default routing remains with WirePlumber.
- Verification checks the set of linked destination nodes. Only a single destination matching the requested sink confirms a move. The default sink comes from WirePlumber’s `default.audio.sink` metadata. After five checks over about 4.5 seconds a missing or conflicting destination is unconfirmed. A subsequent link event can still confirm it. This checks the destination, not channel completeness or audibility.
- **Which app is it?** In this order: the sandbox's app id (Flatpak), the program's file name, for Electron apps the app's or settings' folder or the desktop's launcher unit, and the name that the app gives itself. See `daemon/identity.cpp`.
- Remembered apps are in `$XDG_STATE_HOME/eightbus/apps.json`, written like the main state.

### Stereo apps on 8-channel devices
A stereo app playing into an 8-channel sink stays on front left and right. PipeWire spreads it to the other channels only if you have turned up-mixing on in your own config. We leave that choice alone.

### Life cycle
| Event | Result |
|---|---|
| Login | systemd starts the daemon as a user service |
| Normal start | Create or adopt virtual devices, load state, start engine, link |
| UI closed | Nothing. The daemon does not depend on it |
| Daemon crash | Virtual devices stay (`object.linger`), apps go silent instead of jumping to the speakers. systemd restarts the daemon, which re-adopts the devices by name |
| Normal stop | Links and virtual devices are destroyed |
| PipeWire restart | Daemon reconnects with backoff and rebuilds everything |
| Uninstall | The package stops the service for everyone who is logged in, which removes the devices. `eightbusctl cleanup` removes leftovers |

## 3. Threads

| Thread | Work | May block? |
|---|---|---|
| PipeWire data loop (real-time) | the entire mix and all DSP | never |
| Main (Qt Core loop) | socket, JSON, state, parameter checks, and PipeWire's control events | briefly |
| Recorder, player (one each, while in use) | WAV files | yes |
| Network (once a stream was switched on) | VBAN sockets, clock matching | yes |
| Message bus | answers from the desktop's shortcut service | yes |

The engine is created with `PW_FILTER_FLAG_RT_PROCESS`. Without that flag PipeWire runs the callback on the main loop and schedules it asynchronously, which adds a cycle of latency.

### Rules inside the callback
1. No allocation, locks, logging, system calls or exceptions.
2. All buffers are allocated up front for 8192 frames, PipeWire's default upper limit.
3. Unlinked ports have no buffer. They are treated as silence. A strip or bus with nothing switched on skips all processing and passes audio through bit for bit.
4. Denormal numbers are flushed to zero.

### Data exchange
- **Parameters:** the main thread validates a change and pushes a fixed-size message into a single-producer, single-consumer ring. Repeated changes to one parameter are merged before pushing. The audio thread turns it into filter coefficients, which takes well under a microsecond per band and avoids any doubt about the current sample rate. If the ring is full the main thread keeps the message and retries; the callback never waits.
- **Smoothing:** gains, mutes, solos and routes ramp over 10 ms. EQ coefficients cross-fade over 20 ms.
- **Meters:** the callback writes peaks to atomics. The main thread reads and resets them 30 times a second.
- **Delay lines:** allocated once at start, 32 MiB for 64 channels of 500 ms at up to 192 kHz.
- **Large state:** noise removal models, voice histories, reverb and echo memory are all allocated at start, so nothing has to be handed over later. Together with the bus delays this takes about 43 MiB.
- **Rate change:** the audio thread recalculates every setting at the start of the first cycle at the new rate.

- **Recorder, player and network:** each stream has its own ring of samples (`engine/passage.hpp`). The audio thread copies a bus into it after the limiter, or adds it to a strip as if a device had sent it. A full ring drops sound and counts it, an empty one fades out within milliseconds. The other thread opens and closes the ring, and waits for the audio thread to leave it, never the other way round.
- **MIDI:** the engine has one MIDI input port. The audio thread copies the messages into a ring, and the main thread empties it every 10 ms.

### Enforcement
A test build replaces `malloc`, `free` and mutex locking with versions that abort when called on the audio thread. Offline tests drive the same `process()` function with no PipeWire present, so DSP is testable without hardware.

## 4. Clocks

Every sound device runs on its own crystal, so two devices at "48 kHz" slowly drift apart.

- PipeWire puts all linked nodes in one group with one **driver**, which sets the pace. Because the engine links to everything, all bound devices share one group.
- The other ALSA devices are followers. PipeWire resamples them continuously to match the driver. We therefore need no resampler of our own, and long sessions should not drift.
- Devices that share a clock can skip this resampling if they carry the same `clock.name`.
- With no hardware bound, PipeWire's built-in dummy driver keeps the engine running.

**Which device is the clock.** PipeWire picks the device with the highest `priority.driver`, and WirePlumber gives capture devices about 1000 more than playback devices. So a bound microphone usually becomes the clock, not A1. Sync is still correct, but A1 is then the one being resampled. Making A1 the clock needs a WirePlumber rule in your config. It would be opt-in (D24).

**Buffer size.** The engine requests 256 frames through `node.latency`, or the size chosen in the settings. This is a request: another app may lower or raise the shared value, and the callback handles any size up to 8192. PipeWire's defaults use a minimum of 1024 frames in virtual machines.

## 5. Latency budget

Estimates at 48 kHz, except where marked. Real round-trip latency needs real sound hardware and has not been measured yet.

| Stage | Estimate |
|---|---|
| Capture buffer, 256 frames | 5.3 ms |
| Engine, virtual sinks and sources | 0 extra (measured) |
| Playback buffer, 256 frames | 5.3 ms |
| USB and converter overhead | device dependent, often several ms |
| Gate, compressor, EQ, limiters | 0 extra (measured) |
| Reverb and echo on the direct sound | 0 extra |
| Noise removal, when on, its strip only | 30 ms (measured) |
| Pitch, when on, its strip only | 21.5 ms (measured) |

RNNoise handles 480-sample frames at 48 kHz. At other graph rates the strip is resampled around it, which adds under 2 ms. Strips start their frames at different times, so that five denoisers do not all work in the same cycle. The Arch package `rnnoise` provides the library and its model.

## 6. Control protocol (version 1)

- Socket: `$XDG_RUNTIME_DIR/eightbus/control.sock`, readable only by the user.
- One JSON object per line, UTF-8, at most 64 KiB. The first message must be `hello`.
- Device bindings are ordinary values: `strip.in1.device` and `bus.A1.device` hold a `node.name`, or an empty string.
- Topics: `changes`, `devices`, `apps`, `meters` and `extras`. Subscribing to `devices` or `apps` sends the current list at once.
- Playing apps are the values `app.<id>.volume` (0 to 100) and `app.<id>.mute`. They live in PipeWire, so they are not saved by the mixer.
- The `apps` event and operation hold two lists. `apps` has one entry per playing stream: its `id`, the `app` it belongs to, `name`, `icon`, `media`, `strip` (empty outside the mixer), `playing`, `movable`, `volume` and `mute`. `saved` has the remembered apps: `app`, `name`, `icon`, `strip` and `running`.
- Since 0.6.1, stream entries include a string `serial` (PipeWire object serial), `target` (the requested destination), and `route` (`moving`, `connected`, `unconfirmed` or empty when externally managed). A paused stream without links can still show the requested strip. Include the serial with a stream move to reject a recycled node ID. App-wide move replies include `streams` and `skipped` counts. A successful reply acknowledges the request. Check the apps event for link confirmation.
- `app.move` takes a `strip` (`v1` to `v3`, or `default`) and either a `stream`, which is an id, or an `app`, which moves all its streams. `app.remember` takes an `app` and optionally a `strip`, by default where it plays now. The app need not run. `app.forget` takes an `app`.
- Since 0.6.2, `app.profile` replaces an app’s optional `label`, theme `icon`, `volume` (0–100) and `mute` settings. Send an empty `profile` object to clear them. The startup settings live in `app-profiles.json` alongside `apps.json`. Changes to opted-in levels use `app.level` with `app`, `field` and `value`. The daemon coalesces disk writes for 300 ms. On failure it keeps the latest values, retries every five seconds and makes one final attempt at shutdown. Meter diagnostics report `profileSaveFailed` during recovery.
- Since 0.7.0, `app.set` takes an `app` and `levels` with `volume`, `mute` or both. It changes every stream of that app, keeping their proportions, and the saved level where one is remembered. The app need not run if the level is remembered. `app.level` only changes what is saved: the window uses it while it moves the streams itself.
- Since 0.7.0, `buffer` tells which buffer size is requested and, with `frames`, changes and saves it. `fixed` means that `EIGHTBUS_QUANTUM` decides. Diagnostics carry the same `buffer` object.
- A meter subscription with `appPeaks: true` enables input-only passive filters for up to 32 streams. Their links are excluded from destination checks and recovery. Each audio callback reduces up to eight channels to an atomic peak. Only dBFS readings keyed by stream serial go into `peaks`. The last subscriber leaving removes these filters.
- Meter frames include `diagnostics` about once per second. CPU uses the process CPU clock divided by monotonic elapsed time. Xruns count interruptions of the mixer: the graph's position jumped since the last cycle, or the next cycle began while the mixer was still busy. A run of missed cycles counts once and a new driver starts afresh. See `engine/cycle_watch.hpp`. The `added` map uses the same processing delays as `status`.
- `meters` arrives 30 times a second: peak dB per channel `before` and `after` the strip faders and per `bus` channel, -100 for silence. A client that reads too slowly misses updates instead of queueing them.
- `status` includes `added_ms`: how much later each strip is heard because of noise removal or pitch. Strips without a delay are left out.
- `extras` reports the recorder, player, network streams, MIDI, hotkeys and scenes. It is an operation, and as a topic it is sent whenever something in it changes, at most five times a second while time is counting.
- `toggle` takes a `key`. `scene.save`, `scene.load` and `scene.delete` take a `name`. `record.start` and `play.start` take a `path`, which is optional for recording. `record.stop`, `play.stop` and `hotkeys.configure` take nothing. `midi.learn` takes the `key` to learn, or an empty one to give up. It gives up by itself after 30 seconds.
- `stop` ends the daemon and removes its devices.

```json
{"id":1,"op":"hello","protocol":1,"client":"eightbusctl"}
{"id":1,"ok":true,"protocol":1,"server":"0.1.0"}
{"id":2,"op":"set","values":{"strip.v1.gain":-6.0,"strip.v1.route.A1.on":true}}
{"id":2,"ok":true,"rev":118}
{"event":"changed","rev":118,"origin":4,"values":{"strip.v1.gain":-6.0,"strip.v1.route.A1.on":true}}
{"id":3,"op":"get","keys":["strip.v1.*"]}
{"id":4,"op":"subscribe","topics":["changes","devices"]}
{"id":5,"ok":false,"error":{"code":"out_of_range","key":"strip.v1.gain","min":-60,"max":12}}
```

- A `set` is all or nothing: one bad value rejects the whole request.
- A `subscribe` request with `"enabled":false` removes the listed topics for that client. The tray uses this to pause meter traffic while keeping mixer settings in sync.
- Every accepted change goes to all subscribers at once, which is how the UI and CLI stay within 100 ms of each other.
- A client that falls more than 1 MiB behind is disconnected. It can never hold up the daemon.
- An unsupported `protocol` gets a clear error listing the supported versions.

Command examples: `eightbusctl set strip.v1.gain -6`, `eightbusctl route v1 A1 on`, `eightbusctl bind A1 <node.name>`, `eightbusctl status --json`.

## 7. State

- `$XDG_STATE_HOME/eightbus/state.json` holds the live mixer, written 500 ms after the last change to a temporary file, then renamed, so a crash cannot leave half a file.
- `$XDG_CONFIG_HOME/eightbus/scenes/*.json` holds scenes, in the same format.
- Both carry a schema version. An unreadable state file is set aside and defaults are loaded. An unreadable scene is refused and left as it is.

## 8. Source layout

```
meson.build
src/dsp/       pure processing, no PipeWire or Qt
src/engine/    callback, rings, meters
src/media/     WAV files, recorder, player, VBAN
src/daemon/    PipeWire nodes, links, devices, socket, state, scenes, MIDI, hotkeys
src/protocol/  parameter table and JSON shared by all three programs
src/cli/       eightbusctl
src/ui/        eightbus, Qt 6/QML
tests/         Catch2 unit and offline render tests
tests/integration/  tests against a private PipeWire session
```

One parameter table defines each name, range, default and smoothing time. The daemon, CLI, UI and tests all read it, so they cannot disagree.

## 9. Verified: routing

| Check | Result |
|---|---|
| A virtual device is re-adopted after `kill -9` | Yes: same devices, no duplicates, apps stay connected |
| Stereo apps on 8-channel sinks | Stay stereo by default, so no workaround is needed |
| Extra delay from virtual devices and engine | None: 256 samples with or without the mixer in the path |
| 98 ports in one callback | Work. The mix takes a median of 21 µs of the 5333 µs available at 256 frames |
| 10 minutes without errors at 256 frames | Yes, on a desktop PC running Arch, with virtual devices: every sample on all 8 buses checked, no dropouts, no `pw-top` errors, 2.1 % of one core. The cloud machine drops audio even without the mixer, so it is not used for this check. |
| Real devices | One minute on a desktop PC with one sound device on A1 and another on `in1`: linked, microphone reached B1, no errors, 256 frames at 48 kHz. As predicted in section 4, the input device drove the clock and the output followed. Nothing was played, so sound out of A1 and true latency are still open |
| Per-stream volume visible in other mixers | The mixer sets the stream volume that PipeWire itself keeps, so other mixers should show the same value. Confirmed by measured level only, not in another mixer yet |

Tests run in a private PipeWire session with its own runtime folder, and with hardware detection switched off, so they do not touch real sound cards. The rig refuses to run if a real device turns up. PipeWire's `pw-record` and `pw-play` skipped samples by themselves in these tests, so the test programs record and play from the audio thread instead.

## 10. References

- PipeWire: [graph scheduling](https://docs.pipewire.org/page_scheduling.html), [pw_filter](https://docs.pipewire.org/group__pw__filter.html), [node properties](https://man.archlinux.org/man/pipewire-props.7.en), [1.6.12 source](https://github.com/PipeWire/pipewire/tree/1.6.12)
- WirePlumber: [device priority script, 0.5.17](https://github.com/PipeWire/wireplumber/blob/0.5.17/src/scripts/monitors/alsa.lua)
- [GlobalShortcuts portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.GlobalShortcuts.html)
- [RNNoise](https://github.com/xiph/rnnoise)

## 11. Verified: dynamics and EQ

| Check | Result |
|---|---|
| EQ against its calculated curve | Within 0.1 dB for all 7 shapes at 44.1, 48 and 96 kHz |
| Limiter ceiling | Never exceeded, including by samples far above full scale |
| Everything off | Bit-identical, also after having been used |
| Extra delay from EQ and limiters | None. A 10 ms bus delay measures 480 samples |
| Time per 256-frame cycle (5333 µs available), cloud machine | Median 75 µs with everything routed, 160 µs with a full microphone chain and one bus EQ, 905 µs with every processor on every channel |
| Dropouts | Not settled at 256 frames: the cloud machine drops audio by itself |

## 12. Verified: effects

| Check | Result |
|---|---|
| Noise removal, steady hiss | Each step takes 4 dB off, within 1.5 dB. Step 10 takes off more than 25 dB. A speech-like signal keeps its level within 1.5 dB |
| Pitch | Within 5 cents of the asked interval from an octave down to an octave up, with the formant within 10 %. At zero, noise comes out as it went in, 21.5 ms later |
| Reverb time | Within 10 % of the setting at 44.1, 48 and 96 kHz |
| Echo | Every repeat exact to the sample and the level asked for |
| Everything off | Bit-identical, also after having been used |
| Added delay in the running mixer | Noise removal 1440 samples, pitch 1032, everything else 0 |
| Time per 256-frame cycle (5333 µs available), cloud machine | Median 416 µs with noise removal on one stereo strip, 127 µs with pitch on one, 160 µs with reverb and echo, 1.5 ms with every processor on every channel |
| 10 minutes at 256 frames with every processor on | **Not passed on the cloud machine:** about 150 gaps. A constant calculation of the same length, with no audio in it, overran as often there (13 of 4400 cycles each), so the machine cannot settle this. It has to be checked on a real PC |
| 80 seconds at 1024 frames with every processor on | No gaps |

## 13. Verified: extras

| Check | Result |
|---|---|
| Recording | Every sample of the bus, compared with what the bus played. A file above 4 GiB reads back complete |
| Network streams | Packets match the published layout. A stream between two mixers with different sample rates, buffer sizes and clocks (0.05 % apart) played without a gap. Not yet tried against other VBAN programs or over Wi-Fi |
| MIDI | Learned controls work with a stand-in controller, in both of PipeWire's message formats, within 10 ms. Not yet tried with a real one |
| Global hotkeys | Work with a stand-in for the desktop's service. Not yet tried on a real desktop |
| Added delay | Still none from the mixer |
| Time per 256-frame cycle (5333 µs available), cloud machine | The recorder, the player and 16 eight-channel streams raise the median from 52 to 100 µs |
| 10 minutes at 256 frames with the recorder, the player and 16 streams | **Not passed on the cloud machine:** 21 gaps. That machine drops audio without the mixer too, so this has to be checked on a real PC |
| 30 seconds at 1024 frames with the same load | No gaps |
