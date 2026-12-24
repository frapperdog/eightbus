## Eightbus 0.6.2 · App preferences and diagnostics

- Give each app a display name and theme icon. Remember volume and mute separately from its routing bookmark.
- Enable passive app peak meters in **Settings → Metering**. Expand an app to compare its streams.
- Check mixer CPU use, xruns, sample rate, buffer duration and input processing delays in **Settings → Diagnostics**.
- Destination menus now highlight the selected strip colour. Pending and unconfirmed routes stand out in the Apps panel.

## Install or upgrade on Arch Linux

Download the package and `SHA256SUMS` into an empty folder, then run the following there.

```sh
sha256sum -c SHA256SUMS && sudo pacman -U ./eightbus-0.6.2-1-x86_64.pkg.tar.zst
```

Upgrading leaves the previous mixer running. Finish recording, quit Eightbus from the tray and run `systemctl --user restart eightbus`. Reopen Eightbus after the brief audio interruption. Your saved assignments are retained.

A confirmed link identifies the destination. Check the routing matrix and output levels before going live.
