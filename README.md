# Eightbus

**A PipeWire mixer for Linux.** Put games, music and calls on separate faders. Choose what reaches your headphones, speakers, recordings and voice chat from one window.

[Install on Arch](#install-on-arch-linux) · [Set up a mix](#first-steps) · [Route apps](#route-your-apps) · [Build from source](docs/development.md) · [Releases](https://github.com/frapperdog/eightbus/releases)

![Eightbus mixer with eight input strips, a routing matrix and eight output buses](docs/images/mixer.png)

## How a mix works

An app plays into a **strip**. Each lit socket in that strip’s column sends its audio to an **output bus**. A1–A5 go to physical devices. B1–B3 appear as microphones that other apps can record.

For example, if you want to hear a private call while streaming a game, set A1 to your headphones and choose **Eightbus B1** as an audio input in your streaming software.

| Source | Strip | A1 · Headphones | B1 · Stream |
|---|---|---|---|
| Game | V1 | On | On |
| Music | V2 | On | Off |
| Voice chat | V3 | On | Off |
| Microphone | Input 1 | Off | On |

Check that the streaming software isn’t also capturing all desktop audio. Make a short test recording before going live.

## What it does

- **Eight strips in, eight buses out, in any combination.** Five strips take microphones or other inputs. Three are virtual outputs (Eightbus V1 to V3) that apps can play to.
- **Virtual microphones.** Buses B1 to B3 show up as microphones, so a call or recording can hear exactly the mix you choose.
- **Sound shaping.** Input strips have noise removal, a gate, pitch and formant shift, a compressor and a 6-band EQ. Virtual strips have bass, middle and treble. Every strip has balance, mono and a limiter.
- **Reverb and echo.** Every strip can send to them, and every bus chooses how much of them it hears.
- **Per-output control.** Each bus has its own EQ, limiter, surround fold-down, and a level and delay for every channel.
- **Every app where you want it.** Send a playing app to a virtual strip from the Apps panel, or drag it there. The mixer can remember that for each app, and sets its volume and mute too.
- **Scenes.** Save the whole mix under a name and bring it back with one click.
- **Record and play.** Record any bus to a WAV file, and play WAV files into a virtual strip.
- **Network audio.** Send and receive up to eight VBAN streams each way, for example to a second computer.
- **MIDI controllers and global hotkeys.** Teach a knob or button to move a fader, mute or solo, and mute, solo, route or change scenes with keys that work in every app.
- **Always there.** The mixer starts when you log in and runs in the background. Closing the window keeps audio running. On desktops with a system tray, click the Eightbus icon or launch Eightbus again to restore the same window. Right-click the icon to show or hide the window, open settings, or start, stop or restart the mixer. **Restart mixer** briefly interrupts audio and ends active recordings. **Quit Eightbus** exits the interface and leaves the mixer running. Turn off **Settings → General → Close to system tray** to exit the interface on close.
- **Processing latency.** In tests, the mixer, EQ and limiters add 0 samples on top of PipeWire's own buffer. Only two processors need time, and only on the strip that uses them: noise removal takes 30 ms and pitch 21.5 ms.

## Install on Arch Linux

Download the x86_64 package and `SHA256SUMS` from the [latest release](https://github.com/frapperdog/eightbus/releases/latest) into the same empty folder. Open a terminal there and verify the download before installing.

```sh
sha256sum -c SHA256SUMS && sudo pacman -U ./eightbus-*-x86_64.pkg.tar.zst
```

The package starts the mixer at login for each desktop user. It leaves your default devices alone. On an upgrade, the previous mixer keeps running until you restart it. Finish any recording, quit the interface from the tray, then run `systemctl --user restart eightbus` and reopen Eightbus. Audio will briefly cut out.

To build the package yourself, or to use another distribution, see [building and testing](docs/development.md). It needs PipeWire 1.4 and Qt 6.4 or newer, and has only been used on Arch so far.

## First steps

1. Open **Eightbus** from your app menu.
2. Next to **A1**, choose your headphones.
3. Click the socket where the **Virtual 1** column meets the **A1** row.
4. Play something. In the **Apps** panel, set that app to **V1**.

To use your microphone in a call, choose it at the top of **Input 1**, connect that strip to **B1**, and pick **Eightbus B1** as the microphone in the call app.

## Route your apps

The **Apps** panel lists every app that plays sound, with its own icon and the colour of its strip. Choose **V1**, **V2** or **V3** from an app's list, or drag the app onto the strip. **Default** gives it back to your desktop's default output. From there the routing grid decides which buses hear it.

- **Remember it.** Press the bookmark next to an app, and it goes to that strip whenever it starts, also after a restart and with the window closed. Without the bookmark, a move lasts until the app is closed.
- **Apps with several streams**, such as a browser with more than one tab playing, open with the arrow on the left. Move, mute or change each stream alone, or use the app's own row for all of them.
- **Find things** with the search field, show only the apps that are or are not in the mixer, or group them by strip.
- **Right-click** an app for all of its actions in one menu. **Undo** at the bottom takes back the last change.
- **Saved** lists the remembered apps, running or not. Change where they go or forget them there.

### App preferences

Right-click an app in **Playing** and choose **App preferences…**. You can also right-click a bookmarked app in **Saved** when it is offline.

- Set a display name or enter an installed theme icon name such as `audio-headphones`. Clear either field to return to automatic detection.
- Turn on **Remember volume** or **Remember mute** to restore that setting when a new stream appears. The app row updates the saved level. `eightbusctl level` does the same. Individual stream controls, `eightbusctl set app.<id>.volume` and the desktop’s own sound settings only affect the current stream.
- **Reset** followed by **Save** clears the app preferences. The routing bookmark stays independent.

These preferences are off by default. They apply after Eightbus identifies each stream. For privacy, use the routing matrix to exclude private apps from recordings and broadcasts.

### App peak meters

Enable **Settings → Metering → App peak meters** to see playback peaks below app volume controls. The app row shows the highest peak across its streams. Expand an app to see individual streams. Eightbus monitors up to 32 playback streams and eight channels per stream. It removes the passive meter connections when you leave the Playing list, minimise the window or close it to the tray.

### Check a move

Starting with 0.6.1, the Apps panel reports what PipeWire has linked. A destination in the picker can still be pending, especially when playback is paused.

| Status | What to check |
|---|---|
| Moving… | Eightbus has requested the destination and is waiting for a link. |
| Connected | The stream links to the requested destination. If you hear nothing, check mute, the fader, the routing grid and the output device. |
| Unconfirmed | Resume playback, expand the app and check each stream. If necessary, select the destination again. |
| Some streams could not be moved | The application restricts those streams. Expand the row to see which controls are disabled. |

If a move loses all links, Eightbus tries to repair the connection directly to the selected virtual input. It never uses a different live strip for recovery. **Default** leaves routing to the desktop. Use `eightbusctl apps` to inspect individual streams from a terminal.

![Dragging an app onto a virtual strip: the strips it can go to light up](docs/images/apps.png)

## Audio diagnostics

Open **Settings → Diagnostics** to see the sample rate, buffer size and time represented by one buffer. The five input readings show extra delay from pitch processing and noise removal. Hardware and round-trip latency require a separate measurement.

**Mixer CPU** is the daemon’s CPU time as a percentage of one core. **Mixer xruns** counts the times since the daemon started that the mixer missed an audio cycle or was still busy with one when the next began. A longer interruption counts once, so `pw-top` can show a higher number. A dash means the reading is unavailable.

**Requested buffer** is the size that Eightbus asks PipeWire for, in frames at 48 kHz. A smaller buffer shortens the delay and raises the risk of dropouts. The choice takes effect at once, may click while you change it, and is kept. PipeWire settles on one size for everything that plays, so **Buffer size** can differ. In a terminal, use `eightbusctl buffer 128`.

## Shape the sound

The **Sound** button on a strip opens its noise removal, gate, pitch, compressor, EQ and output settings. Click a bus name, such as **A1**, for its own.

For reverb or echo, set how much a strip sends on its **Output** page. Then open **Effects** at the top of the window and choose the buses to hear it on.

![A microphone's six-band EQ, with points to drag on the curve](docs/images/eq.png)

![The reverb settings, with a level for every bus it can be heard on](docs/images/effects.png)

## Extras

**Extras** at the top of the window has five pages.

- **Scenes** keep every level, route and sound setting. Your devices and strip names stay as they are when you load one.
- **Record** saves a bus to `Eightbus` in your music folder. While it runs, the time is shown at the top of the window.
- **Network** exchanges sound with other computers over VBAN. Give both ends the same stream name, and enter the other computer's address to send to it. A firewall on the receiving side must let UDP port 6980 in. VBAN is not encrypted, so use it on networks you trust.
- **MIDI**: press **Learn**, then move a knob or push a button on your controller. Use buttons that send on every push.
- **Hotkeys**: pick what should have one, and your desktop asks which keys to use. This needs a desktop with the global shortcuts portal, such as KDE Plasma. On others, bind a command such as `eightbusctl toggle strip.in1.mute` in the desktop's own settings.

## Mouse and keyboard

Everything can be reached with Tab. Dragging an app does the same as choosing from its list.

| Where | Mouse | Keyboard |
|---|---|---|
| Fader | drag, wheel, double-click for 0 dB | Up/Down 1 dB, Shift for 0.1 dB, Page Up/Down 6 dB, 0 for 0 dB, End for off, Left/Right to the next strip |
| Routing grid | click to connect, wheel to set that route's level | arrows to move, Space to connect, + and - for its level, 0 to reset it |
| Strip name | click and type | Tab to it, type, Enter |
| App | drag it onto a strip, right-click for its menu | choose from its list, Menu key for its menu, Escape cancels a drag |

On bus faders, Left/Right also change the level.

In the sound settings, arrows step a slider, Shift steps finely, and 0 or a double-click returns to the default. On the EQ curve, 1 to 6 pick a band and the arrows move it. Escape closes the panel.

## From a terminal

```
eightbusctl devices                     # list what can be bound
eightbusctl bind A1 <output node.name>
eightbusctl route v1 A1 on              # apps playing to "Eightbus V1" now reach that output
eightbusctl apps                        # stream IDs, destinations and routing status
eightbusctl move spotify v2             # and: move spotify default
eightbusctl remember spotify v2         # whenever it starts. And: forget spotify, remembered
eightbusctl level spotify volume 60     # the whole app, and its remembered volume if you use that
eightbusctl set strip.v1.gain -6
eightbusctl set strip.in1.gate.on on strip.in1.gate.threshold -45
eightbusctl set strip.in1.denoise.on on
eightbusctl set strip.in1.send.reverb 6 bus.B1.return.reverb 10
eightbusctl get 'strip.in1.comp.*'      # every setting and its value
eightbusctl toggle strip.in1.mute
eightbusctl scene save "Late night"     # and: scene load, scene delete, scenes
eightbusctl record                      # then: eightbusctl record stop
eightbusctl play song.wav
eightbusctl learn strip.v1.gain         # then move a knob on a MIDI controller
eightbusctl set net.out.1.bus A1 net.out.1.to 192.168.1.20 net.out.1.on on
eightbusctl status
eightbusctl stop                        # removes all virtual devices again
```

Run `eightbusctl help` for all commands. Nothing is routed on first start, and your default devices are not changed.

## Manage it

| To | Run |
|---|---|
| See whether it is running | `systemctl --user status eightbus` |
| Switch to a newly installed version | `systemctl --user restart eightbus` |
| Stop it from starting for you | `systemctl --user mask --now eightbus` |
| Undo that | `systemctl --user unmask eightbus` |
| Uninstall | `sudo pacman -R eightbus` |

Uninstalling also removes the virtual devices. Your settings stay in `~/.local/state/eightbus` and your scenes in `~/.config/eightbus`.

## More

- [Building and testing](docs/development.md)
- [Feature and parameter spec](docs/spec.md), [architecture](docs/architecture.md) and [design decisions](docs/decisions.md)

## Licence

Copyright (C) 2026 frapperdog

[GNU General Public License, version 3](LICENSE) (GPL-3.0-only). You may use, change and share it. If you share it or a changed version, pass on the source code under the same licence. It comes with no warranty.

Forks and pull requests are welcome.
