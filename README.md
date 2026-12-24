# Eightbus

A virtual mixing console for Linux, built on PipeWire. Send any microphone or app to any mix of headphones, speakers and virtual microphones, and shape the sound on the way.

![The mixer: eight strips on top, the routing grid below them, and the outputs on the right](docs/images/mixer.png)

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
- **No added delay.** In tests, the mixer, EQ and limiters add 0 samples on top of PipeWire's own buffer. Only two processors need time, and only on the strip that uses them: noise removal takes 30 ms and pitch 21.5 ms.

## Install on Arch Linux

1. Download the file ending in `.pkg.tar.zst` from the [latest release](https://github.com/frapperdog/eightbus/releases/latest).
2. Install it from the folder it is in. `pacman` fetches everything else it needs.

```
sudo pacman -Syu
sudo pacman -U eightbus-*-x86_64.pkg.tar.zst
```

The mixer starts at once, and at every login for every user of the computer. Your default devices are not changed.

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

A few programs do not let their sound be moved. Their list is greyed out.

![Dragging an app onto a virtual strip: the strips it can go to light up](docs/images/apps.png)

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
eightbusctl apps                        # what plays, and where
eightbusctl move spotify v2             # and: move spotify default
eightbusctl remember spotify v2         # whenever it starts. And: forget spotify, remembered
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
