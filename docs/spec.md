# eightbus: feature and parameter spec

`eightbus` is an original Linux mixing console built on PipeWire.

## 1. Inputs, buses and virtual devices

| Item | Value |
|---|---|
| Physical strips `in1`–`in5` | 5, mono or stereo |
| Virtual strips `v1`–`v3` | 3, 8 channels each |
| Hardware buses `A1`–`A5` | 5, up to 8 channels each |
| Virtual buses `B1`–`B3` | 3, 8 channels each |
| Virtual sinks (apps play to these) | `eightbus.sink.v1`–`v3`, 8 channels |
| Virtual sources (apps record from these) | `eightbus.source.b1`–`b3`, 8 channels |
| Channel order | FL FR FC LFE RL RR SL SR (D1) |
| Internal sample format | 32-bit float (D2) |
| Sample rate | the PipeWire graph rate, 48 kHz by default (D3) |

This gives 34 engine inputs (5×2 + 3×8) and 64 engine outputs (8×8).

## 2. Signal order

Why this order: see D4 in [decisions.md](decisions.md), which explains every entry marked D.

```
Physical strip
 device → mono → denoiser → gate → pitch → compressor → 6-band EQ → limiter → pan
        → (pre-fader send) → fader → mute/solo → (post-fader send) → 8 route gains → buses

Virtual strip
 sink   → mono → 3-band EQ → limiter → pan
        → (pre-fader send) → fader → mute/solo → (post-fader send) → 8 route gains → buses

Bus
 sum of routes + effect returns → downmix mode → 6-band EQ per channel → delay per channel
        → fader → mono → mute → limiter → meter → device or virtual source
```

## 3. Parameters

Names are the ones `eightbusctl` and the control protocol use. Why the defaults are neutral: D5.

### 3.1 Every strip

| Parameter | Range | Default |
|---|---|---|
| `gain` | -60 to +12 dB (-60 is silence, D6) | 0 |
| `mute`, `solo`, `mono` | on/off | off |
| `pan.x` | -1 to +1, left to right | 0 |
| `pan.y` | -1 to +1, rear to front (`v1`–`v3` only) | 0 |
| `limiter.ceiling` | -40 to +12 dBFS (+12 is off) | +12 |
| `route.<bus>.on` | on/off for each of 8 buses | off |
| `route.<bus>.gain` | -60 to +12 dB for each of 8 buses | 0 |
| `send.reverb`, `send.delay` | 0 to 10 (0 is off, D8) | 0 |
| `send.reverb.post`, `send.delay.post` | on/off | on |
| `label` | text, up to 32 characters | strip name |

Solo works "in place": while any strip is soloed, strips that are not soloed go silent on every bus (D9).

### 3.2 Physical strips

| Block | Parameter | Range |
|---|---|---|
| Denoiser | `denoise.amount` | 0 to 10 (0 is bypass, D43) |
| Gate | `gate.threshold` | -60 to -10 dB |
| | `gate.damping` | -60 to -10 dB |
| | `gate.sidechain` | 0 (off, the gate hears everything) or 100 to 4000 Hz band-pass, 1.5 octaves wide |
| | `gate.attack` / `hold` / `release` | 0–1000 / 0–5000 / 0–5000 ms |
| Compressor | `comp.in`, `comp.out` | -24 to +24 dB |
| | `comp.ratio` | 1 to 8 |
| | `comp.threshold` | -40 to -3 dB |
| | `comp.attack` / `release` | 0–200 / 0–5000 ms |
| | `comp.knee` | 0 to 1 |
| | `comp.makeup` | auto on/off |
| Pitch | `pitch.shift` | -12 to +12 semitones |
| | `pitch.formant` | -12 to +12 semitones, one control (D10) |
| | `pitch.mix` | 0 to 100 % (D10) |
| EQ, 6 cells | `eq.<n>.on`, `eq.<n>.type` | peak, low-pass, high-pass, low shelf, high shelf, band-pass, notch (D11) |
| | `eq.<n>.freq` | 20 Hz to 20 kHz |
| | `eq.<n>.gain` | -36 to +18 dB (D12) |
| | `eq.<n>.q` | 0.3 to 100 (D12) |

Gate, compressor, denoiser, pitch and EQ each have their own `on` switch. When a block is off, its output is bit-identical to its input.

### 3.3 Virtual strips

| Parameter | Range |
|---|---|
| `eq3.low`, `eq3.mid`, `eq3.high` | -12 to +12 dB |
| Band shapes | low shelf 200 Hz, peak 1 kHz (Q 0.7), high shelf 5 kHz (D13) |
| `app.<id>.volume` | 0 to 100 % |
| `app.<id>.mute` | on/off |

Every app can be sent to a virtual strip or back to the default output, for as long as it runs or whenever it starts (D32).

### 3.4 Buses

| Parameter | Range |
|---|---|
| `gain` | -60 to +12 dB |
| `mute`, `mono` | on/off |
| `mode` | `auto` (default) folds the channels that the device lacks into those it has (D66). `downmix-a` and `downmix-b` always fold to front left and right (D14). `direct` never folds, so a stereo device plays front left and right only |
| `limiter.on`, `limiter.ceiling` | on/off, -20 to 0 dBFS; on by default at 0 for A buses (D12) |
| `eq.<ch>.<n>.*` | as strip EQ: 8 channels × 6 cells |
| `trim.<ch>` | -24 to +24 dB |
| `delay.<ch>` | 0 to 500 ms |
| `return.reverb`, `return.delay` | 0 to 10 (D8) |

### 3.5 Reverb and delay

| Parameter | Range |
|---|---|
| `reverb.predelay` | 0 to 1000 ms |
| `reverb.decay` | 0.2 to 10 s, the time to fall by 60 dB (D15) |
| `reverb.damping` | 1 to 20 kHz: sound above it dies sooner, 20 kHz is off (D15) |
| `delay.time.left`, `delay.time.right` | 1 to 2000 ms (D15) |
| `delay.feedback` | 0 to 95 % (D15) |
| `delay.lowpass`, `delay.highpass` | 20 Hz to 20 kHz, off at 20 kHz and 20 Hz (D15) |

Both effects are stereo. A virtual strip is folded down first, like `downmix-a`, and a return feeds front left and right of its bus (D47).

### 3.6 Extras

| Feature | Behavior |
|---|---|
| Recorder | WAV, 1–8 channels, 16-bit, 24-bit or 32-bit float, from any bus (D50) |
| Player | WAV into a chosen virtual strip, once or repeating (D16) |
| VBAN in / out | 8 streams each way, 1–8 channels, 16- or 24-bit PCM, UDP port 6980 by default |
| VBAN packets | 28-byte header, at most 256 samples and 1436 data bytes |
| MIDI-learn | gain, mute and solo of any strip, gain and mute of any bus (D56) |
| Global hotkeys | mute, solo, route and scene actions (D58, D17) |
| Scenes | mixer and effect settings; device choices are not stored (D60) |

| Parameter | Range | Default |
|---|---|---|
| `recorder.bus` | any bus | A1 |
| `recorder.channels` | 1 (left and right together) to 8 | 2 |
| `recorder.format` | `16-bit`, `24-bit`, `float` | `24-bit` |
| `player.strip` | `v1`–`v3` | `v1` |
| `player.loop` | on/off | off |
| `net.port` | 1024 to 65535, the UDP port to listen on | 6980 |
| `net.in.<n>.on`, `.strip` | on/off, any strip | off, `v1` |
| `net.in.<n>.name`, `.from` | stream name, and an IPv4 address or empty for anyone | `Stream<n>`, empty |
| `net.out.<n>.on`, `.bus` | on/off, any bus | off, A1 |
| `net.out.<n>.name`, `.to`, `.port` | stream name, IPv4 address, UDP port | `Stream<n>`, empty, 6980 |
| `net.out.<n>.channels`, `.format` | 1 to 8, `16-bit` or `24-bit` | 2, `16-bit` |
| `midi.<strip or bus value>` | `cc <channel> <number>`, `note <channel> <number>`, `bend <channel>` or empty | empty |
| `hotkey.<switch>`, `hotkey.scene.<name>` | on/off: whether the desktop offers a key for it | off |

Only VBAN's PCM audio is supported, not its compressed formats.

### 3.7 Meters

Per-channel sample peak, taken before and after the fader on strips and after the limiter on buses. Sent to clients 30 times a second, falling at 20 dB per second in the UI (D18).
