# VirtualDecks - Project Instructions

> These instructions define the project context, architecture, and rules for AI assistants working on this codebase. Always read the relevant source files before editing.

---

## Project Overview

**VirtualDecks** is a cross-platform desktop DJ application built with **C++17**, **JUCE**, and **CMake 3.25+**.

- **Build system**: Root `CMakeLists.txt` (CMake 3.25+, `FetchContent` for dependencies, optional offline overrides in `lib/JUCE` and `lib/taglib`)
- **C++ standard**: C++17 (`CMAKE_CXX_STANDARD 17`)
- **Dependencies**: JUCE (audio/UI), TagLib (audio metadata). *Note: xwax is not used.*
- **Binary assets**: SVG icons and PNG logo bundled via `juce_add_binary_data(VirtualDecksBinaryData ...)` → `BinaryData::` namespace
- **Tests**: Enabled with `-DVD_BUILD_TESTS=ON` (CTest target under `tests/`)
- **Version**: Defined once in `CMakeLists.txt` via `project(juceDjApp VERSION ...)` and reused via `${PROJECT_VERSION}`

---

## Source Architecture

All application source code lives in `src/`. See `ARCHITECTURE.md` for the full signal path and threading rules.

| Area | Directory | Key Files |
|---|---|---|
| Entry & root UI | `src/` | `Main.cpp`, `MainComponent.{h,cpp}` |
| Audio engine | `src/core/audio/` | `AudioEngine.{h,cpp}`, `DJAudioPlayer.{h,cpp}`, `TrackBuffer.h`, `TrackSource.h`, `KeyLock.h` |
| Shared control layer | `src/core/control/` | `Actions.h`, `ActionDispatcher.{h,cpp}`, `DeckController.{h,cpp}`, `DeckState.h`, `KeyboardController.{h,cpp}` |
| Effects engine | `src/core/effects/` | `FxChain.h`, `FxFactory.{h,cpp}`, `FxIds.h`, `FxParameter.h`, `FxProcessor.h`, `FxProcessors.h`, `FxSettings.{h,cpp}`, `AudioCommandFifo.h` |
| Analysis | `src/core/analysis/` | `BeatGrid.h`, `BeatMath.h`, `BeatSyncManager.{h,cpp}`, `BpmAnalysisManager.{h,cpp}`, `BpmDetector.{h,cpp}`, `WaveformBandAnalyzer.{h,cpp}` |
| Persistence & jobs | `src/core/data/` | `Library.{h,cpp}`, `Track.h`, `TrackDataCache.{h,cpp}`, `AppSettings.{h,cpp}`, `MidiMappings.{h,cpp}`, `BackgroundJobs.{h,cpp}`, `FileHasher.{h,cpp}`, `SafeFileWriter.{h,cpp}` |
| MIDI | `src/core/midi/` | `MidiMapper.{h,cpp}` |
| Deck UI | `src/ui/decks/` | `DeckGUI.{h,cpp}`, `DeckLibrarySidebar.{h,cpp}`, `DeckQueue.{h,cpp}` |
| Waveforms | `src/ui/waveforms/` | `WaveformDisplay.{h,cpp}`, `ZoomedWaveform.{h,cpp}`, `JogWheel.{h,cpp}` |
| Settings & modals | `src/ui/settings/` | `SettingsPanel.{h,cpp}`, `FxParameterModal.{h,cpp}`, `KeyboardMappingsPanel.{h,cpp}`, `MidiMappingsPanel.{h,cpp}`, `CustomLookAndFeel.{h,cpp}` |
| Legacy library view | `src/ui/library/` | `PlaylistComponent.{h,cpp}` |
| Utilities | `src/utilities/` | `CueAudioCallback.{h,cpp}`, `IconTabButton.h`, `UIConstants.h` |

---

## Build & Test Commands

```bash
# Configure with tests enabled
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DVD_BUILD_TESTS=ON

# Build
cmake --build build

# Run tests
ctest --test-dir build --output-on-failure
```

The root `CMakeLists.txt` collects sources via `file(GLOB_RECURSE SourceFiles ...)`. Do not add per-subdirectory `CMakeLists.txt` files under `src/`.

---

## Rules for AI Assistants

1. **Read the relevant source files first.**
2. **Nothing slow on the audio thread:** no memory allocation, mutex locks, file I/O, or `DBG` inside `getNextAudioBlock`.
3. **Never block the UI thread** with disk I/O, decoding, hashing, or waiting on threads.
4. **Use the shared action layer** (`ActionDispatcher` / `DeckController`) for mouse, keyboard, and MIDI behavior.
5. **Keep `~/.otodecks/` backwards compatible:** provide defaults for newly added XML/JSON attributes and write through `SafeFileWriter`.
6. **Add/update tests in `tests/`** when changing engine, control, analysis, or persistence logic.
7. **Follow repo formatting** (`.clang-format` and `.editorconfig`) and keep changes focused.
