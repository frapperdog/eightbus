## Eightbus 0.6.1 · Application routing

- Repair lost app links directly on the selected virtual input. Recovery no longer sends audio through a second strip.
- See when a move is pending, confirmed or unconfirmed. The Apps panel and CLI report streams that an app prevents from moving.
- Undo checks a stream’s identity before restoring its route. Moving a bookmarked app saves the new destination before changing the live mix.

## Install or upgrade on Arch Linux

Download the package and `SHA256SUMS` into an empty folder, then run the following there.

```sh
sha256sum -c SHA256SUMS && sudo pacman -U ./eightbus-0.6.1-1-x86_64.pkg.tar.zst
```

Upgrading leaves the previous mixer running. Finish recording, quit Eightbus from the tray and run `systemctl --user restart eightbus`. Reopen Eightbus after the brief audio interruption. Your saved assignments are retained.

A confirmed link identifies the destination. Check the routing matrix and output levels before going live.
