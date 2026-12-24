A virtual mixing console for Linux, built on PipeWire.

**Install on Arch Linux (x86_64):** download the `.pkg.tar.zst` file below, then run this in the folder it is in:

```
sudo pacman -Syu
sudo pacman -U eightbus-*-x86_64.pkg.tar.zst
```

The mixer starts at once and at every login. Your default devices are not changed. To remove it, run `sudo pacman -R eightbus`.

Not yet tried: real MIDI controllers, global hotkeys on a real desktop, and network audio with other programs.
