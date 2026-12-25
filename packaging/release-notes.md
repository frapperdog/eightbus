## Eightbus 0.7.0

Everything new since 0.6.0. Versions 0.6.1 to 0.6.3 were not released separately.

**Apps**

- Give an app its own name and icon, and let it start at a remembered volume or mute. Right-click it and choose **App preferences…**.
- See the level of each app with **Settings → Metering → App peak meters**.
- The Apps panel says when a move is pending, confirmed or unconfirmed, and when an app does not let itself be moved.
- An app that lost its connection is reconnected directly, never by way of another strip.
- `eightbusctl level spotify volume 60` sets a whole app, its remembered volume included.

**Sound and diagnostics**

- Choose the buffer size in **Settings → Diagnostics** or with `eightbusctl buffer`. It changes at once and is kept.
- Diagnostics also shows the mixer's processor use, dropouts and the delay each input adds.

**Reliability**

- Meters pause while the window is minimised or hidden, on Wayland too.
- Changes to remembered volumes survive a disk that is full for a while.

## Install or upgrade on Arch Linux

Download the package and `SHA256SUMS` into an empty folder, then run the following there.

```sh
sha256sum -c SHA256SUMS && sudo pacman -U ./eightbus-0.7.0-1-x86_64.pkg.tar.zst
```

After a first install the mixer starts at once and at every login. Your default devices are not changed.

Upgrading leaves the previous mixer running. Finish recording, quit Eightbus from the tray and run `systemctl --user restart eightbus`. Reopen Eightbus after the brief audio interruption. Your saved assignments are retained.

A confirmed link identifies the destination. Check the routing matrix and output levels before going live.

Not yet tried: real MIDI controllers, global hotkeys on a real desktop, and network audio with other programs.
