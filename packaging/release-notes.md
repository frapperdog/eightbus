## Eightbus 0.6.3 · Performance and reliability

- Minimizing the mixer pauses meter updates. Restoring it resumes them automatically.
- App level changes survive temporary write failures in memory. Diagnostics shows a warning while the mixer retries.
- An invalid subscription topic leaves the previous subscriptions intact.
- The daemon accepts an optional `EIGHTBUS_QUANTUM` buffer request. The default stays at 256 frames at 48 kHz.
- Real-time checks now cover the engine and passive meters in checked builds. Private soak tests flag missing or mismatched buffer readings.

## Install or upgrade on Arch Linux

Download the package and `SHA256SUMS` into an empty folder, then run the following there.

```sh
sha256sum -c SHA256SUMS && sudo pacman -U ./eightbus-0.6.3-1-x86_64.pkg.tar.zst
```

Upgrading leaves the previous mixer running. Finish recording, quit Eightbus from the tray and run `systemctl --user restart eightbus`. Reopen Eightbus after the brief audio interruption. Your saved assignments are retained.

A confirmed link identifies the destination. Check the routing matrix and output levels before going live.
