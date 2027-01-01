# VirtualDecks Architecture

This document summarizes the signal path, threading model, and core engineering rules of VirtualDecks.

## High-Level Structure

```text
VirtualDecksApplication  (src/Main.cpp — single-instance lock, quit guard)
└── MainWindow           (juce::DocumentWindow)
    └── MainComponent    (src/MainComponent.{h,cpp})
         ├── AudioEngine (src/core/audio/)
         │    ├── DJAudioPlayer × 2   (per-deck playback, EQ, FX, metering)
         │    └── Headphone cue tap   (lock-free ring buffer → CueAudioCallback)
         ├── ActionDispatcher / DeckController × 2 (src/core/control/)
         │    ├── Mouse / UI panels   (DeckGUI × 2)
         │    ├── KeyboardController  (~/.otodecks/KeyMappings.xml)
         │    └── MidiMapper          (~/.otodecks/MidiMappings.xml)
         ├── BeatSyncManager          (src/core/analysis/)
         ├── Library                  (src/core/data/ — ~/.otodecks/Resource.xml)
         └── UI                       (src/ui/)
              ├── ZoomedWaveform × 2 + PhaseMeter (VBlank-synced)
              ├── DeckGUI × 2 (WaveformDisplay, JogWheel, DeckQueue, DeckLibrarySidebar)
              └── SettingsPanel / FxParameterModal / Mapping panels
```

## Audio Signal Path (Per Deck)

Each deck runs an independent `DJAudioPlayer` driven by `AudioEngine`:

```text
TrackBuffer (decoded stereo float PCM in memory)
  → TrackSource (resampling, sample-accurate looping, scratch velocity)
  → KeyLockProcessor (optional pitch-preserving granular shift)
  → 3-band EQ (Low / Mid / High, smoothed gains)
  → HP / LP Sweep Filter
  → FxChain (Pad → Beat → Release, shared 8 s history ring buffer)
  → Player gain × Crossfader gain
       ├── Master output (mixed with the other deck)
       └── Headphone cue ring buffer (when cue enabled; never mutes master)
```

Crossfader gains use `AudioEngine::computeCrossfaderGains()` with selectable `Smooth`, `Linear`, or `Cut` curves.

## Threading Model

| Thread | Responsibility |
|---|---|
| **Audio thread** (`getNextAudioBlock`) | Drains `AudioCommandFifo`, runs `TrackSource`, `KeyLockProcessor`, EQ, filter, `FxChain`, metering, and headphone cue ring-buffer writes. |
| **UI / Message thread** | Renders components, handles mouse/keyboard/MIDI dispatch through `ActionDispatcher` → `DeckController`, updates waveforms via `VBlankAttachment`, and displays dialogs/toasts. |
| **Background worker pool** (`BackgroundJobs`) | Decodes audio files into `TrackBuffer`, computes file hashes (`FileHasher`), extracts tags via TagLib, runs BPM analysis (`BpmAnalysisManager`), builds 3-level waveform mipmaps (`WaveformBandAnalyzer`), and flushes track data caches. |

### Cross-Thread Communication

- **UI → Audio:** `AudioCommandFifo<256>` (single-producer, single-consumer lock-free ring buffer of trivially-copyable `AudioCommand` structs) and relaxed/release-acquire atomics.
- **Audio → UI:** Atomics for playhead position, RMS level, playback state, and pending quantized slots.
- **Workers → UI:** `juce::MessageManager::callAsync` with `SafePointer` or weak checks.

## Engineering Rules

1. **Nothing slow on the audio thread:** no heap allocation, mutex locks, file I/O, or logging (`DBG`) inside `getNextAudioBlock`.
2. **Never block the UI thread** with disk I/O, decoding, hashing, or waits on worker threads.
3. **One control path:** mouse, keyboard, and MIDI trigger actions through `ActionDispatcher` / `DeckController` (`src/core/control/`).
4. **Safe persistence:** all files in `~/.otodecks/` are written via `SafeFileWriter` (temp file → atomic replace + `.bak`) and must remain readable when older attributes are missing.
5. **Pre-allocated FX:** all 16 active FX processors are allocated before audio starts. Unimplemented stub IDs return `isAvailable() == false` so they stay hidden while keeping saved XML valid.
6. **Tests first for engine bugs:** automated tests live in `tests/` and build with `-DVD_BUILD_TESTS=ON`.

## Data Directory (`~/.otodecks/`)

- `Resource.xml` — library folders and tracks
- `AppSettings.xml` — audio devices, tempo ranges, UI scale, crossfader curve, preferences
- `KeyMappings.xml` — keyboard shortcut overrides
- `MidiMappings.xml` — MIDI controller mappings
- `FxSettings.xml` — saved FX selections and parameters
- `trackdata/<hash>.json` and `.bands` (`BND2`) — cached BPM, beat grid, hot cues, loops, and waveform mipmaps
