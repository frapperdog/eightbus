# Decisions

Why the mixer behaves the way it does.

| # | Decision | Why |
|---|---|---|
| D1 | Channel order FL FR FC LFE RL RR SL SR. | Common PC 7.1 order. Links are made by channel name, not by position. |
| D2 | 32-bit float throughout. | It is PipeWire's own DSP port format, so there is no conversion at our ports. |
| D3 | Follow the PipeWire graph rate and never force it. | Forcing a rate would affect every other audio app. |
| D4 | Signal order as drawn in the spec. The denoiser precedes the gate so the gate sees a cleaner signal. | A strip's limiter comes before its fader, so the fader keeps its full range. A bus limiter comes last, so nothing gets past it. |
| D5 | All defaults are neutral: gains at 0 dB, processors off, nothing routed. | Unrouted by default means no surprise audio on first start. |
| D6 | -60 dB is treated as full silence. | A fader at the bottom should be silent. |
| D7 | Pan uses ±1 with a balance law on every strip: the centre changes nothing, and moving away from a side turns that side down. | Easy to script. Switching a strip to mono should not change its level. |
| D8 | Sends and returns 0–10 map to off, then -40 to 0 dB linearly from just above 0 to 10. | A simple scale, with the useful range spread evenly in dB. |
| D9 | Solo in place, on all buses including B1–B3. Soloing a strip also changes what a call or stream hears. | In-place solo is the simplest to predict. |
| D10 | One formant control and a 0–100 % mix. | One control is enough to keep a shifted voice natural. |
| D11 | Seven EQ shapes: peak, low-pass, high-pass, low shelf, high shelf, band-pass and notch. | They cover the usual corrections. |
| D12 | EQ gain -36 to +18 dB; bus limiter -20 to 0 dB. EQ Q starts at 0.3. | Deep cuts are useful and large boosts rarely are. A bus limiter above 0 dB would let the output clip. Q below 1 is needed for gentle curves. |
| D13 | 3-band EQ at 200 Hz, 1 kHz and 5 kHz. | The usual bass, middle and treble regions. |
| D14 | `downmix-a`: center and surrounds at -3 dB, LFE dropped. `downmix-b`: center at 0 dB, surrounds at -6 dB, LFE dropped, which favors speech. | One suits music, the other speech. |
| D15 | A feedback-delay-network reverb and a stereo delay of our own design. | Both are light enough to run all the time. |
| D16 | The player feeds a virtual strip. | It then gets routing and processing for free. |
| D17 | Hotkeys use the desktop's GlobalShortcuts portal. Where the desktop lacks it, bind `eightbusctl` commands in the window manager. | Wayland does not let apps grab keys globally, and portal support varies by desktop. |
| D18 | Sample-peak meters, 30 updates a second, 20 dB per second fall. | Fast enough to look live, slow enough to read. |
| D20 | The daemon uses Qt 6 Core (no GUI) for JSON, the socket and settings. | Avoids another JSON library. Qt never runs on the audio thread. |
| D21 | Virtual devices survive a daemon crash and are re-adopted on restart. A normal stop removes them. | If they vanished in a crash, the session manager could move app audio to your speakers. |
| D22 | The engine always runs, so bound hardware does not go to sleep. | Meters and routing must work without a wake-up gap. The cost is some idle power on laptops. |
| D23 | No automatic delay compensation between strips. | Delaying everything to match one strip's denoiser would add latency to all apps. The added latency is reported per strip instead. |
| D24 | The clock follows PipeWire's own choice of device, not always A1. | See "Clocks" in [architecture.md](architecture.md). Forcing A1 needs a WirePlumber rule in your config, so it would be opt-in and only with your approval. |
| D25 | Physical strips cannot bind to our own virtual devices. | Prevents accidental feedback loops. |
| D26 | The desktop volume slider of a virtual sink does not change what the mixer receives. | PipeWire's default for the ports we read. The strip fader is the one control, so levels have a single source. Can be switched if you want volume keys to work on these sinks. |
| D27 | A one-channel microphone feeds both sides of its strip. A one-channel output gets left plus right. | Otherwise a mono microphone would be heard on the left only. |
| D28 | Changes are saved within 500 ms, so a crash can lose the last half second of changes. | Avoids writing to disk on every fader step. |
| D29 | Meters show the peak per channel, 30 times a second, falling 20 dB per second. | See D18. |
| D30 | The window has a start and stop button for the mixer. Closing the window never stops it. | Without it, starting the mixer by hand would need a terminal. Starting at login is D41. |
| D31 | App volume uses the same scale as desktop sliders (cube root), 0 to 100 %. | 50 % then means the same here and in the desktop's own mixer. |
| D32 | Apps are moved from the window, by the daemon. This replaces an earlier decision to leave it to the desktop's sound settings. | It takes fewer steps, and only the daemon can put apps back while no window is open. |
| D33 | Limiters have no look-ahead. They act within the same sample. | The A buses have a limiter by default, so look-ahead would delay everything. The cost is a little more distortion when a limiter works hard. It releases over 100 ms. |
| D34 | The gate closes 3 dB below the level at which it opens. Attack and release are the full travel time between open and closed, in even dB steps. | Stops it from chattering around the threshold. |
| D35 | Compressor softness of 100 % is a 20 dB wide knee. Automatic make-up returns half of what a full-scale signal loses. | A wide knee sounds gentle, and full make-up would make most signals too loud. |
| D36 | Gate, compressor and strip limiter treat all channels of a strip as one, and a bus limiter all channels of its bus. | Otherwise the stereo picture would shift whenever one side is louder. |
| D37 | EQ bands start on but flat, at 80, 250, 800, 2500, 6000 and 12000 Hz, with the EQ itself off. | Switching the EQ on is enough to begin, and changes nothing until a band is moved. |
| D38 | Mono averages each left and right pair. Center and LFE stay as they are. | Averaging cannot clip. |
| D39 | A changed bus delay fades over 20 ms from the old to the new time. | Sliding would bend the pitch, and jumping would click. |
| D40 | In the window, a bus EQ is edited for all channels together unless one is picked. | Most people want the same EQ on both ears. |
| D41 | The mixer is a systemd user service, switched on for every user by the package. Login screens and other system users are excluded. | The virtual devices should always be there. A user service starts at login, as PipeWire itself does. `systemctl --user mask` opts out. |
| D42 | Upgrading does not restart a running mixer. | A restart would interrupt sound in the middle of a call. |
| D43 | Each step of `denoise.amount` takes up to 4 dB more off the noise. Step 10 keeps none of the original. | Even steps in dB sound even. |
| D44 | Noise removal delays its strip by 30 ms at 48 kHz: 10 ms to collect a frame and 20 ms inside RNNoise 0.2. | The measured figure. Older RNNoise versions differ, so 0.2 is required. |
| D45 | Pitch works on pieces of the voice two pitch periods long (the PSOLA method), and delays its strip by 21.5 ms. It follows voices from 70 to 800 Hz. | It keeps formants natural and has less delay than a spectral method of similar quality. It suits one voice, not music. Sounds without a pitch, such as "s", keep theirs. |
| D46 | Mute, and another strip's solo, also silence a send taken before the fader. | A muted microphone must never be heard. |
| D47 | Virtual strips are folded to stereo for the effects, and returns feed front left and right. | The effects are stereo. |
| D48 | Reverb loudness for steady sound does not depend on its length. | Moving the length slider then changes the length only. |
| D49 | In the window, the bus return levels are with the effects, not with each bus. | An effect needs both a send and a return. Seeing all returns at once makes a missing one easy to spot. |
| D50 | A recording never overwrites a file. Without a name it goes to `Eightbus` in the music folder, named after the time and the bus. The file is brought up to date once a second. | A crash then loses about a second, not the recording. |
| D51 | Files above 4 GiB become RF64, the standard 64-bit form of WAV. | A plain WAV cannot be longer. Eight 24-bit channels reach that in an hour. |
| D52 | Recording and sending with one channel averages front left and right. | One side alone would lose half of a stereo mix. |
| D53 | Received network sound starts once enough is stored to cover the longest pause between packets, one buffer and 10 ms. It is then read up to 0.2 % faster or slower, so that 10 ms are left at the worst moment. | Two computers never run at exactly the same speed, so without this sound would break up every few minutes. A sender with a large audio buffer sends in bursts, and a fixed store was too small for that in our tests. |
| D54 | The network port is open only while a stream to receive is switched on. A stream must match by name, and by address if one is given. | VBAN has no passwords or encryption, so anyone on the network could otherwise send sound in. |
| D55 | Addresses are typed as numbers (IPv4). Only 16 and 24-bit PCM streams are accepted. | Keeps the network thread free of name lookups, which can hang. These are the common sample types. |
| D56 | A MIDI knob or fader follows the on-screen fader's scale. A button switches on each push. A control moves one thing at a time, and learning it again moves it over. | Buses have no solo, so there is nothing to learn for it. |
| D57 | The mixer listens to MIDI controllers only while something is learned or being learned, and then to all of them. | Leaves controllers alone until they are wanted, and needs no device choice. |
| D58 | You pick which actions get a global hotkey, and the desktop asks for the keys. | Offering all 88 switches would fill the desktop's settings. The portal does not let programs choose keys by themselves. |
| D59 | At login the mixer waits for the desktop's shortcut service and never starts it. | Started too early, that service can come up without knowing the desktop, which affects other programs too. |
| D60 | A scene leaves out devices, strip names and everything in section 3.6 of the spec. Whatever it does not mention returns to its default. | Loading a scene should give the same mix every time, on whatever is plugged in. |
| D61 | An app is remembered as a whole, not each of its streams. A single stream can be moved, but only for as long as it plays. | Streams have no lasting identity: a browser tab has a new title with every page. |
| D62 | A move that is not remembered lasts until the app is closed, also when it pauses or starts another song. | Many players open a new stream for every song. Falling back to the default output each time would look broken. |
| D63 | An app shows the icon of its menu entry. When the computer has none for it, a plain outline is shown. | A made-up icon could be taken for another app. |
| D64 | The virtual strips have three different default colours. | An app's colour then tells where it plays. Colours chosen by the user stay. |
| D65 | The buffer size is saved apart from the mix, and a scene does not change it. | It depends on the computer, not on the mix. |
| D66 | By default a bus folds the channels that its device lacks into those it has, at -3 dB. LFE is dropped. Side and rear pairs stand in for each other before the front does. Without a device, and on B buses, nothing is folded. | Otherwise most speech in games and films, which is in the center, is never heard on stereo speakers. The levels are those of `downmix-a`. |
