## Eightbus 0.7.1

**Fixed**

- Voices and other sounds no longer go missing on stereo headphones and speakers when a game, film or show plays surround sound. An output now folds the channels that its device lacks into those it has. Before, it played front left and right only, unless you had chosen a fold-down.

To set it yourself, open an output's sound settings and choose **Output**. **Automatic** is the new default, and **Keep channels as they are** is the old behavior. An output already set to fold down stays as it is.

## Install or upgrade on Arch Linux

Download the package and `SHA256SUMS` into an empty folder, then run the following there.

```sh
sha256sum -c SHA256SUMS && sudo pacman -U ./eightbus-0.7.1-1-x86_64.pkg.tar.zst
```

After a first install the mixer starts at once and at every login. Your default devices are not changed.

Upgrading leaves the previous mixer running. Finish recording, quit Eightbus from the tray and run `systemctl --user restart eightbus`. Reopen Eightbus after the brief audio interruption. Your saved assignments are retained.

A confirmed link identifies the destination. Check the routing matrix and output levels before going live.

Not yet tried: real MIDI controllers, global hotkeys on a real desktop, and network audio with other programs.
