# Development

## Build without installing

Needs: `base-devel meson qt6-base qt6-declarative qt6-svg pipewire rnnoise catch2` (`python-numpy` only for the integration tests).

```
meson setup build --buildtype=release
ninja -C build
meson test -C build
```

Run `build/eightbus` and press **Start mixer**. A mixer started from a build folder ends when you log out, and may end when its terminal is closed. Stop an installed one first with `systemctl --user stop eightbus`.

The programs are `eightbusd` (the mixer), `eightbus` (the window) and `eightbusctl` (the terminal tool). The last two talk to the first over a local socket, described in [architecture.md](architecture.md).

If the daemon is killed hard, its devices stay so that apps do not jump to your speakers. Start it again to pick them up, or run `eightbusctl cleanup`.

## Buffer requests

The mixer requests 256 frames at 48 kHz by default. Choose another size in **Settings → Diagnostics** or with `eightbusctl buffer`, which keep it in `$XDG_STATE_HOME/eightbus/settings.json`. For tests, set `EIGHTBUS_QUANTUM` in the daemon environment to 64, 128, 256, 512, 1024 or 2048 before startup, for example `env EIGHTBUS_QUANTUM=128 build/eightbusd` when no other Eightbus daemon is running. It wins over the saved choice, which then cannot be changed. The request expresses a duration at a 48 kHz reference rate. PipeWire negotiates the actual graph size.

## Build the Arch package

Needs `base-devel` and `git`. `makepkg` offers to install everything else.

```
git clone https://github.com/frapperdog/eightbus
cd eightbus
packaging/make-package.sh
cd packaging/out && makepkg -si
```

Pushing a tag such as `v0.5.0` makes GitHub build the same package on a clean Arch system, test it and publish it as a release.

## Tests

Run `bash tests/integration/audit.sh` from the checkout to build in a temporary directory, check the control protocol, app profiles, diagnostics, routing, both window tests, and the recorder, network, MIDI and hotkeys, then run two minutes of mic processing at 128 frames and ten minutes of heavy processing at 256 frames. The runner logs to your home directory. The soak tests pin only their private graph and fail if pw-top does not confirm the requested quantum at 48 kHz.

`meson test -C build` runs the unit suite when Catch2 is available and the offscreen routing tests when Meson finds Qt 6’s QML test runner. The private PipeWire tests below require a session that can create local sockets. The app recovery test monitors `target.object` during forced link loss to catch even a brief move to an unrelated strip.

`build/unit-tests "[timing]"` runs one more test that needs a computer with nothing else to do: a network stream between two mixers whose clocks differ.

`tests/integration/` starts its own private PipeWire session and makes no sound. Network tests stay on this computer, and the MIDI controller and the desktop's shortcut service are stand-ins.

```
ninja -C build tap tonegen latency-probe window-test apps-window-test midi-source fake-portal
python3 tests/integration/routing.py       # about 30 seconds
python3 tests/integration/protocol.py
python3 tests/integration/window.py        # the window, without showing it
python3 tests/integration/apps.py          # moving and remembering apps, about 90 seconds
python3 tests/integration/app_profiles.py # remembered levels, peak taps and diagnostics
python3 tests/integration/apps_window.py   # the Apps panel, without showing it
python3 tests/integration/diagnostics.py  # the dropout counter and the buffer size
python3 tests/integration/latency.py
python3 tests/integration/extras.py        # scenes, recorder, network, MIDI and hotkeys
python3 tests/integration/soak.py 600 256  # 10 minutes: dropouts at a 256-frame buffer
```

`tests/hardware/devices.py` uses your real devices in the desktop session, so read its header first. It plays nothing unless you add `--noise`, and it will not start while an app is playing or recording. It needs `ninja -C build roundtrip`.

`meson setup build-check -Drt_check=true` enables allocation, free and mutex checks in the daemon’s process and peak callbacks. The unit suite always compiles the engine with the guard and verifies that the callback enters it.
