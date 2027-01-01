<div align="center">

<img src="assets/logo.png" width="120" alt="VirtualDecks Logo" />

# VirtualDecks

**Cross-platform dual-deck DJ application built with C++17 and the JUCE framework.**

<p align="center">
  <img src="https://img.shields.io/badge/version-0.9.21-blue?style=flat-square" alt="Version" />
  <img src="https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=c%2B%2B&logoColor=white" alt="C++17" />
  <img src="https://img.shields.io/static/v1?style=flat-square&message=JUCE&color=222222&logo=JUCE&logoColor=8DC63F&label=" alt="JUCE" />
  <img src="https://img.shields.io/badge/build-CMake%203.25%2B-064F8C?style=flat-square&logo=cmake&logoColor=white" alt="CMake" />
  <img src="https://img.shields.io/badge/platform-Linux%20%7C%20Windows%20%7C%20macOS-informational?style=flat-square" alt="Platforms" />
  <img src="https://img.shields.io/github/license/dubstep-warrior/DJDecks?style=flat-square&color=5D6D7E" alt="License" />
</p>

</div>


<center>
  <img src="./VirtualDecks.png" alt="App Screenshot">
</center>


---

## Table of Contents

- [Overview](#overview)
- [Features](#features)
  - [Audio Engine](#audio-engine)
  - [MIDI Control](#midi-control)
  - [Effects (FX Chain)](#effects-fx-chain)
  - [BPM Detection & Beat Grid](#bpm-detection--beat-grid)
  - [Beat Sync](#beat-sync)
  - [Looping](#looping)
  - [Beat Jump](#beat-jump)
  - [Quantization](#quantization)
  - [Hot Cues](#hot-cues)
  - [Waveform Visualization](#waveform-visualization)
  - [Track Library](#track-library)
  - [Deck Queue](#deck-queue)
- [Supported File Formats](#supported-file-formats)
- [Recommended Audio Setup](#recommended-audio-setup)
- [Data Storage & Backup](#data-storage--backup)
- [Architecture](#architecture)
- [Project Structure](#project-structure)
- [Building](#building)
- [Keyboard Shortcuts](#keyboard-shortcuts)
- [Acknowledgments](#acknowledgments)

---

## Overview

VirtualDecks is a desktop DJ application providing two independent playback decks for live mixing. Built entirely in C++17 using the JUCE audio framework and CMake, it targets Linux, Windows, and macOS as a single native binary.

It combines an in-memory real-time playback engine, sample-accurate loops, headphone pre-listening, a shared action layer for mouse/keyboard/MIDI control, a 16-effect FX engine with smooth tails, automatic BPM and beat-grid analysis, and a persistent track library with safe loading guards.

---

## Features

### Audio Engine

Each deck runs an independent `DJAudioPlayer` with the following signal chain:

```
TrackBuffer (in-memory decoded audio)
  → TrackSource (resampling, sample-accurate loops, scratching)
  → KeyLockProcessor (optional pitch-preserving tempo shift)
  → 3-band EQ (Low / Mid / High)
  → Filter (HP / LP sweep)
  → FxChain (Pad → Beat → Release, shared 8 s history ring buffer)
  → Volume & Crossfade gain → Master output / Headphone cue tap
```

- **In-memory playback** – tracks are decoded off the UI and audio threads into `TrackBuffer` for dropout-free playback, instant seeks, and exact loops
- **Real-time safe audio thread** – no heap allocations, locks, file I/O, or logging in `getNextAudioBlock`
- **Lock-free UI→audio command FIFO** – 256-slot single-producer/single-consumer ring buffer (`AudioCommandFifo`) bridges UI events to the audio thread
- **3-band EQ + HP/LP filter** – smoothed per-band gain and logarithmic filter sweep
- **Tempo & key lock** – selectable tempo ranges (`±6%`, `±10%`, `±16%`, `±50%`; underlying playback speed `0.5–2.0×`), `0.01%` Shift-drag fine mode, `±2%` momentary nudge, optional pitch-preserving **Key Lock** (`KEY` / `KEY ON`), and configurable fader direction
- **Headphone cue routing** – taps a deck's output into a ring buffer for independent pre-listening without muting the deck on the master mix
- **Crossfader** – selectable `Smooth`, `Linear`, and `Cut` curves
- **RMS metering** – per-deck level feeds the UI volume meter

### MIDI Control

Hardware controllers can be mapped under **Settings → MIDI** (saved to `~/.otodecks/MidiMappings.xml`). Both MIDI input and LED/feedback output are supported, routed through the same shared action layer (`ActionDispatcher` / `DeckController`) as mouse and keyboard controls.

1. Open **Settings → MIDI** and select your MIDI input (and optional output) device.
2. Click a control row to enter learn mode, then press the button or move the knob/fader on your controller.
3. Mappings are persisted automatically to `~/.otodecks/MidiMappings.xml`.
4. To reset or transfer mappings, back up or edit that XML file while VirtualDecks is closed.

### Effects (FX Chain)

Each deck carries a **3-slot ordered effects engine** (`FxChain`): Pad → Beat → Release. All **16 active effect processors** are pre-allocated before audio starts; 9 unimplemented stub IDs are hidden from the UI while remaining valid for saved settings.

| Category | Effects |
|---|---|
| **Pad FX** (6) | Roll, Flanger, VinylBrake, Echo, Reverb, RecordEcho |
| **Beat FX** (7) | Delay, Echo, Reverb, Filter, Flanger, Phaser, Roll |
| **Release FX** (3) | VinylBrake, RecordEcho, BackSpin |

- **Pad FX** – momentary (hold to engage, release to disengage)
- **Beat FX** – latched (click to toggle on/off) with 20 ms crossfade when switching engaged effects
- **Release FX** – momentary, reading from the shared 8-second history ring buffer
- **Clean transitions & tails** – 7 ms ramp-in/ramp-out for non-tail effects; Echo, Delay, RecordEcho, and Reverb decay naturally after release
- **BPM sync** – time-based effects track live effective BPM
- **Per-effect parameter modal** – right-click any effect tile to adjust formatted parameters, double-click to reset, and auto-save changes

### BPM Detection & Beat Grid

Automatic BPM analysis runs three complementary algorithms across multiple segments of each track and reaches a consensus:

1. **Bass-energy onset + IOI histogram** – kick-drum focused (60–200 Hz bandpass)
2. **Autocorrelation of onset envelope** – rhythmic patterns across the track
3. **Differential rectified energy autocorrelation** – full-band transient detection

Results are cached by file-content hash (`TrackDataCache`) in `~/.otodecks/trackdata/` so analysis only runs once per unique file. Beat grids (`{bpm, gridOffsetSecs, isManualBpm, isManualOffset}`) can be adjusted via the **Beat Grid tab** (BPM editor, nudge, tap tempo, and reset).

### Beat Sync

`BeatSyncManager` provides master/slave synchronization between Deck 1 and Deck 2:

- **Phase alignment** – aligns slave playhead to the master's beat phase when sync engages
- **½× / 1× / 2× multiplier** – supports half-time and double-time mixing
- **Continuous tracking** – follows master tempo changes in real time
- **Snap granularity** – 4 beats (1 bar), 2 beats, or 1 beat
- **Status readout** – `SYNCED`, `NO BPM`, `OUT OF RANGE`, or empty

### Looping

| Control | Action |
|---|---|
| **IN** | Set loop-in point at current playhead |
| **OUT** | Set loop-out point at current playhead |
| **RELOOP** | Toggle the active loop on/off |
| **×½** | Halve loop length |
| **×2** | Double loop length |
| **CLR** | Clear all loop points |

Loops execute sample-accurately inside `TrackSource` and render as an overlay on both waveform displays.

### Beat Jump

Instant beat-accurate jumps of **±1, ±4, ±8, ±16 beats** based on the active beat grid.

### Quantization

Quantized performance actions wait for the next matching beat boundary (highlighted in orange) before firing:

- Play / Stop
- Loop In / Loop Out / Halve / Double
- Beat Jump
- Hot Cue Jump / Set

### Hot Cues

Up to **6 colour-coded hot cues** per deck:

- **Left-click** an empty cue to set it, or a set cue to jump to it
- **Right-click** for Set, Clear, or Go To
- Deletions support Undo (`Ctrl+Z` / toast bar)
- Cue markers render with unified numbered colours across overview and zoomed waveforms

### Waveform Visualization

| View | Description |
|---|---|
| **Overview Waveform** (`WaveformDisplay`) | Full-track view with played-region shading, cursor timestamp tooltip, cue/loop/grid overlays, and safe click handling while playing |
| **Zoomed Waveform** (`ZoomedWaveform`) | VBlank-synced scrolling viewport (`1–32 s`, default `8 s`, shared across both decks) with beat ticks, bar lines, and a central 4-beat `PhaseMeter` |
| **Jog Wheel** (`JogWheel`) | Spinning disc (`1.8 s`/rotation) with inner-disc **scratch** mode and outer-ring **pitch bend** (`±4%`) |

**3-band RGB waveform colouring** – `WaveformBandAnalyzer` computes a 3-level mipmap (`150`, `40`, `5` frames/s) directly from the decoded `TrackBuffer` (red = bass, green = mids, blue = highs). Band data is cached as `BND2` files in `~/.otodecks/trackdata/`.

### Track Library

- **Folder management** – create, rename, remove (with confirmation), and recursive folder import with progress bar and Cancel
- **Rich metadata** – TagLib reads title, artist, album, genre, and key with sortable persisted columns
- **Search & filters** – multi-word AND search (`This folder` / `Everywhere`) and `±6% BPM` tempo filter (including half/double)
- **Session markers** – loaded now (`●`), played this session (`✓`), cached cues (`◆`), and missing-file detection with `Locate…`
- **Undo & safe loading** – `UndoManager` for track removals and hot cues (`Ctrl+Z`), duplicate skipping by hash inside the same folder, and **"Lock playing deck"** confirmation when loading onto a playing deck

### Deck Queue

Each deck has an independent upcoming track queue (`DeckQueue`):

- **Left-click** a row to load that track
- **Right-click** to remove, move up/down, or clear
- Accepts drag-and-drop from `DeckLibrarySidebar`

---

## Supported File Formats

VirtualDecks uses JUCE's built-in audio format readers (`registerBasicFormats()` with `JUCE_USE_MP3AUDIOFORMAT=1`):

- **WAV** (`.wav`)
- **AIFF** (`.aiff`, `.aif`)
- **FLAC** (`.flac`)
- **Ogg Vorbis** (`.ogg`)
- **MP3** (`.mp3`)

---

## Recommended Audio Setup

- **Sample rate:** `44100 Hz` or `48000 Hz`
- **Buffer size:** `256` or `512` samples for low-latency cueing and scratching (use `512–1024` on older hardware if you hear crackles)
- **Linux headphone cueing:** Install `pipewire-jack` (or JACK2) so VirtualDecks can enumerate individual output sinks (e.g. Speakers + Headphones) alongside ALSA.
- **Unplugging/reconnecting:** Audio device changes are handled safely without silencing the decks, but always test your interface before a set.

---

## Data Storage & Backup

All user data is stored under `~/.otodecks/` (Windows: `%USERPROFILE%\.otodecks\`):

| File / Directory | Contents |
|---|---|
| `Resource.xml` | Track library folders and track metadata |
| `AppSettings.xml` | Audio device state, tempo ranges, UI scale, crossfader curve, and preferences |
| `KeyMappings.xml` | Custom keyboard shortcuts |
| `MidiMappings.xml` | Custom MIDI controller mappings |
| `FxSettings.xml` | Saved FX selections and parameter values |
| `trackdata/` | Per-track BPM, beat grid, hot cues, loops (`.json`), and waveform mipmaps (`.bands`) |

**How to back up:** Close VirtualDecks and copy the entire `~/.otodecks/` folder to a safe location. Writes use atomic temporary files with `.bak` backups (`SafeFileWriter`).

---

## Architecture

See [ARCHITECTURE.md](ARCHITECTURE.md) for the complete signal path, threading model, lock-free rules, and directory overview.

---

## Project Structure

```text
.
├── CMakeLists.txt              - root build config (uses ${PROJECT_VERSION}, FetchContent)
├── ARCHITECTURE.md             - signal path, threads, and real-time rules
├── Build.md                    - cross-platform build and packaging guide
├── changelog.md                - release history
├── assets/                     - SVG icons and PNG logo (bundled via VirtualDecksBinaryData)
├── tests/                      - automated engine, control, and data tests (VD_BUILD_TESTS)
└── src/
    ├── Main.cpp                - application entry point and single-instance lock
    ├── MainComponent.{h,cpp}   - root UI, audio device managers, mixer, PhaseMeter
    ├── core/
    │   ├── analysis/           - BPM detection, BeatGrid, BeatSyncManager, WaveformBandAnalyzer
    │   ├── audio/              - AudioEngine, DJAudioPlayer, TrackBuffer, TrackSource, KeyLock
    │   ├── control/            - Actions, ActionDispatcher, DeckController, DeckState, KeyboardController
    │   ├── data/               - Library, Track, TrackDataCache, AppSettings, MidiMappings, SafeFileWriter
    │   ├── effects/            - FxChain, FxFactory, FxIds, FxProcessors, FxSettings, AudioCommandFifo
    │   └── midi/               - MidiMapper
    ├── ui/
    │   ├── decks/              - DeckGUI, DeckLibrarySidebar, DeckQueue
    │   ├── library/            - PlaylistComponent (legacy view; refactor pending)
    │   ├── settings/           - SettingsPanel, FxParameterModal, Keyboard/MidiMappingsPanel, CustomLookAndFeel
    │   └── waveforms/          - WaveformDisplay, ZoomedWaveform, JogWheel
    └── utilities/              - CueAudioCallback, IconTabButton, UIConstants
```

---

## Building

See [Build.md](Build.md) for full Windows, Linux, and packaging instructions.

**Quick start (Linux):**

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DVD_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

---

## Keyboard Shortcuts

Every shortcut can be customized under **Settings → Keyboard** (saved to `~/.otodecks/KeyMappings.xml`). Press `Ctrl+/` (`Cmd+/` on macOS) in the app to open the live shortcut overview.

| Action | Deck 1 | Deck 2 |
|---|---|---|
| Play / pause | `A` | `J` |
| CUE (hold to preview) | `S` | `K` |
| Sync | `D` | `L` |
| Headphones | `F` | `H` |
| Hot cues 1–6 (set if empty, otherwise jump) | `F1`–`F6` | `F7`–`F12` |
| Clear hot cue | `Shift` + F-key | `Shift` + F-key |
| Loop in / out / reloop / ×½ / ×2 | `1` `2` `3` `4` `5` | `6` `7` `8` `9` `0` |
| Beat jump back / forward (4 beats) | `Q` / `W` | `U` / `I` |
| Nudge slower / faster (while held) | `E` / `R` | `O` / `P` |
| Load selected track | `Ctrl`+`1` | `Ctrl`+`2` |

| Global action | Key |
|---|---|
| Open or close library | `Space` |
| Browse tracks | `↑` `↓` |
| Search | `Ctrl`+`F` |
| Crossfader left / right | `←` `→` |
| Remove selected track (asks first) | `Delete` |
| Undo | `Ctrl`+`Z` |
| Close panel or dialog | `Esc` |
| Settings | `Ctrl`+`,` |
| Show all shortcuts | `Ctrl`+`/` |

`Ctrl` means `Cmd` on macOS.

---

## Acknowledgments

- [JUCE Framework](https://juce.com) – audio engine, UI toolkit, and build infrastructure
- [TagLib](https://taglib.org) – audio metadata reading
- [dubstep-warrior/DJDecks](https://github.com/dubstep-warrior/djdecks) – original project
