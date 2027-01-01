# Changelog

All notable changes to VirtualDecks are documented in this file.

## [0.9.21] - 2027-01-01

Plan 15 – Cleanup and docs (`M33`).

### Added
- **Architecture documentation (`ARCHITECTURE.md`):**
  - Added concise overview of the signal path, threading model, cross-thread communication, engineering rules, and `~/.otodecks/` data layout.
- **Formatting configuration (`.clang-format`, `.editorconfig`):**
  - Added repo-wide C++17 formatting rules and editor defaults (4-space indentation, LF line endings, UTF-8).

### Changed
- **Unified version number (`CMakeLists.txt`):**
  - Bumped project version from `0.9.20` to `0.9.21`.
  - Replaced hardcoded version strings in `juce_add_gui_app` and `CPACK_PACKAGE_VERSION` with `${PROJECT_VERSION}`.
  - Renamed binary data target from `LoopStationBinaryData` to `VirtualDecksBinaryData`.
- **Documentation (`README.md`, `Build.md`, `.github/copilot-instructions.md`, `audit.md`):**
  - Rewrote `README.md` to reflect the real 0.9.21 feature set (16 active FX, Key Lock, `±6/±10/±16/±50%` tempo ranges, `Smooth`/`Linear`/`Cut` crossfader curves, real-time-safe audio thread, no xwax) and added sections for supported file formats, recommended audio setup, MIDI guide, and data storage/backup.
  - Updated `Build.md` to `0.9.21`, removed obsolete SDL2/xwax/WebKit/curl instructions, and documented `-DVD_BUILD_TESTS=ON` and offline `lib/` overrides.
  - Updated `.github/copilot-instructions.md` to match the current `src/core/`, `src/ui/`, `src/utilities/`, and `tests/` layout.
  - Added a status summary note at the top of `audit.md`.

### Removed
- **Dead files and unused build scripts:**
  - Deleted 14 unused subdirectory `CMakeLists.txt` files under `src/` (the root `CMakeLists.txt` globs all sources directly).
  - Deleted unused `src/ui/settings/BeatGridConfig.{h,cpp}`, `platforms/linux/JUCELoopStation.desktop`, `OtoDecks.jucer`, `lib/.DS_Store`, `.gitmodules`, `IMPLEMENTATION.md`, and root `launch.json`/`tasks.json`.
- **Dead code & noisy logging:**
  - Removed the unused `AudioCommand::Tag::BeatJump` enum entry and empty `applyCommand` branch (`src/core/effects/AudioCommandFifo.h`, `src/core/audio/DJAudioPlayer.cpp`).
  - Removed noisy `DBG()` calls from `DeckGUI::filesDropped()` and `MainComponent::resized()`.

### Pending
- Splitting `Library` from `PlaylistComponent` (Plan 15, step 1), decomposing `DeckGUI.cpp` into sub-panels (step 2), and running a bulk `clang-format` commit (step 7) are deferred until a JUCE build environment is available to verify compilation.

## [0.9.20] - 2027-01-01

Plan 14 – Effects (`H12`, `H13`, `H14`, `H15`, `H16`, `M8`, `M27`).

### Added
- **FX availability & ID-based addressing (`src/core/effects/FxProcessor.h`, `src/core/effects/FxChain.h`, `src/core/effects/AudioCommandFifo.h`, `src/core/audio/DJAudioPlayer.cpp`):**
  - Added `FxProcessor::isAvailable()` (`StubFx` returns `false`), hiding all 9 unimplemented effects (Sweep, Spiral, Trans, SlipLoop, Pitch, L.C.Echo, Helix, MobSaw, MobTri) while keeping their IDs valid for persisted settings.
  - Added `FxState` lifecycle (`Off`, `Starting`, `On`, `Tail`), `hasTail()`, `isTailSilent()`, `needsHistory()`, and `setSharedHistory()` on `FxProcessor`.
  - Added a single shared 8-second stereo history ring buffer in `FxChain` fed continuously even when effects are off.
  - Added `FxSelectAndEngage` and `FxReset` audio commands and ID-based `FxChain` APIs (`setActiveById`, `setActiveAndEngagedById`, `getActiveId`, `getProcessorById`, `requestResetById`). Unknown or unavailable IDs are ignored instead of clamping to the nearest position.
  - Added `FxParamFormat` (`Number`, `Percent`, `Milliseconds`, `Seconds`, `Beats`, `Hertz`), stable parameter `id` (`"beat_division"` vs `"time_seconds"`), and `formatValue()` helper in `src/core/effects/FxParameter.h`.
- **Plan 14 unit tests (`tests/EngineTests.cpp`):**
  - Added tests for stub hiding (16 active effects, 9 hidden), unknown/unavailable ID ignoring, `BeatFilterFx` ±2 % neutral zone, `ReleaseBackSpinFx` producing sound within the first 10 ms, and `EchoFxBase` additive level + audible tail after release.

### Changed
- **Click-free FX transitions, tails & buffer safety (`src/core/effects/FxChain.h`, `src/core/effects/FxProcessors.h`):**
  - Added 7 ms ramp-in/ramp-out for non-tail effects, 20 ms crossfade when switching Beat FX while engaged, and decay tails up to 10 s (or `< -60 dB`) for Echo, Delay, RecordEcho, and Reverb.
  - Removed whole-buffer `clear()` calls from audio callbacks and resets (`M8`); delay/flanger buffers track `validSamples` and UI resets post an audio-thread reset flag.
  - Made Echo/Delay/RecordEcho additive (keeps dry at full level instead of dropping 6 dB at wet = 0.5) and reduced Reverb wet gain to match dry level.
  - Reworked `BeatFilterFx` (`H13`) with ±2 % neutral bypass, logarithmic LP (20 kHz → 80 Hz) / HP (20 Hz → 8 kHz), pre-allocated `wetBuf`, and 15 ms smoothed cutoff frequency.
  - Reworked `ReleaseBackSpinFx` (`H14`) to read from the shared 8 s history buffer from the first sample, interpolate with `floor + 1`, use fixed per-sample deceleration, and start with a 10 ms forward-to-reverse transition.
  - Reworked `VinylBrakeFxBase` to read shared history, fade out as speed approaches zero, and spin up over ~150 ms on release.
- **FX UI, settings & parameter modal (`src/ui/decks/DeckGUI.{h,cpp}`, `src/core/effects/FxSettings.cpp`, `src/ui/settings/FxParameterModal.{h,cpp}`):**
  - Removed the empty 8th Pad FX tile; populated tiles and Beat FX selector only with available effects addressed by `FxId`.
  - Sent combined select+engage commands; right-clicking an effect tile opens its parameter modal by ID without changing the active effect.
  - Synced Beat FX controls to real defaults (wet `0.5`, Echo division `1/2`), hid the division box for effects without beat divisions, and fell back to `None` when a saved effect is unavailable.
  - Upgraded `FxParameterModal` (`M27`) with formatted values, double-click reset, inline editable value labels, index-based callbacks, and auto-save (removed the manual Save button).
- **Documentation (`README.md`):**
  - Updated active effect counts from 28 to 16 (6 Pad, 7 Beat, 3 Release).

## [0.9.19] - 2027-01-01

Plan 13 – Deck UI and tempo control (`H39`, `M22`, `M25`, `M26`).

### Added
- **Key lock processor (`src/core/audio/KeyLock.h`, `src/core/audio/DJAudioPlayer.{h,cpp}`):**
  - Added a real-time-safe, zero-allocation stereo Hann-windowed granular pitch shifter (`KeyLockProcessor`) to keep musical pitch unchanged when tempo is adjusted.
  - Smoothly crossfades on toggle (~10 ms), automatically bypasses while scratching or at 0 % tempo (`|ratio - 1.0| < 0.0005`), and exposes `getKeyLockLatencySeconds()`.
  - Added `ActionId::KeyLock` (`src/core/control/Actions.h`, `src/core/control/DeckState.h`, `src/core/control/DeckController.cpp`) and a `"KEY"` / `"KEY ON"` deck button.
- **Precise tempo slider & controls (`src/ui/decks/DeckGUI.{h,cpp}`):**
  - Converted the deck tempo slider to percent deviation with selectable ranges (`±6`, `±10`, `±16`, `±50 %`, default `±10 %`, persisted per deck).
  - Highlighted out-of-range sync tempos on the slider track and percent label in warning orange (`UI::accentWarning`) while showing the real 2-decimal percentage.
  - Added `0.01 %` Shift-drag fine mode, `0.05 %` mouse-wheel stepping, double-click reset to `0.00 %`, click-to-type target BPM prompt on `bpmValueLabel`, and momentary `±2 %` nudge buttons.
  - Added a persisted tempo fader direction setting (`down = faster`, DJ hardware convention, enabled by default) in `AppSettings` and `SettingsPanel`.
- **Large remaining/elapsed time readout (`src/core/data/Track.h`, `src/ui/decks/DeckGUI.{h,cpp}`):**
  - Added whole-number `formatTime(double seconds)` helper and fixed `track::getLengthString()` for durations >= 1 hour.
  - Added clickable large (`24 px`) and secondary (`12 px`) time labels swapping between remaining (tempo-adjusted) and elapsed time, persisted per deck.
  - Added near-end warnings: turns orange (`UI::accentWarning`) at `<= 30 s` remaining and blinks at `<= 10 s` remaining.
- **Plan 13 persistence & settings (`src/core/data/AppSettings.{h,cpp}`, `src/ui/settings/SettingsPanel.{h,cpp}`, `src/MainComponent.cpp`):**
  - Added persisted settings for per-deck tempo range, tempo fader direction, interface size (`80–150 %` via `juce::Desktop::setGlobalScaleFactor`), active deck sub-panel tab, and primary time display mode.
- **Plan 13 unit tests (`tests/EngineTests.cpp`):**
  - Added tests for `formatTime()` (0, 59, 60, 3599, 3600, 7325 s), `+3.27 %` tempo conversion round-trip, and `ActionId::KeyLock` toggle state.

### Changed
- **Typography, contrast & minimum control heights (`src/utilities/UIConstants.h`, `src/ui/settings/CustomLookAndFeel.cpp`):**
  - Centralised font sizes (`kFontSmall = 12`, `kFontNormal = 14`, `kFontTitle = 18`, `kFontNumber = 24`) and minimum heights (`kMinControlHeight = 28`, `kMinHotCueHeight = 36`, `kMinTransportHeight = 36`, `kMinListRowHeight = 24`).
  - Improved `UI::textSecondary` and `UI::textDisabled` contrast on dark surfaces to clear `4.5:1`.
  - Updated active `KEY` button to change text (`"KEY"` / `"KEY ON"`) as well as colour.
- **Persisted deck tab selection (`src/ui/decks/DeckGUI.cpp`):**
  - Remembered the selected sub-panel tab (`Effects`, `Beat jump`, or `Grid`) per deck across restarts.

## [0.9.18] - 2027-01-01

Plan 12 – Waveforms and loading speed (`H35`, `H36`, `H42`, `M24`).

### Added
- **Multi-resolution shared `WaveformData` (`src/core/analysis/WaveformBandAnalyzer.{h,cpp}`, `src/core/data/TrackDataCache.{h,cpp}`):**
  - Added 3-level mipmap waveform data (`150`, `40`, and `5` frames/s) computed once directly from the decoded in-memory `TrackBuffer` (falling back to streaming only for tracks over 20 minutes).
  - Upgraded `.bands` cache format to version 2 (`BND2`); old `BND1` files are ignored and replaced on next save.
  - Added progressive left-to-right fill callbacks while waveform analysis runs.
  - Added shared pure coordinate math helpers (`visibleWindowSeconds`, `timeToPixel`, `pixelToTime`, `dragDeltaSeconds`, `selectLevel`, `sampleRange`).
- **Real-time scratch velocity and pitch bend (`src/core/audio/TrackSource.h`, `src/core/audio/DJAudioPlayer.{h,cpp}`):**
  - Added forward/backward fractional-position scratching in `TrackSource` with smooth ~50 ms return to normal playback after release.
  - Added temporary pitch-bend delta support in `DJAudioPlayer` for outer-ring jog wheel nudging (±4%).
- **Shared phase meter and zoom controls (`src/MainComponent.{h,cpp}`):**
  - Added a 4-beat-per-deck `PhaseMeter` centred on the shared edge between the two stacked zoomed waveforms.
  - Added `-` / `+` zoom buttons sharing the zoom window across both decks.
- **Plan 12 unit tests (`tests/EngineTests.cpp`, `tests/CMakeLists.txt`):**
  - Added tests covering `timeToPixel` ↔ `pixelToTime` round-trips across zoom levels and tempos, track-length-independent beat spacing, drag delta symmetry, LOD selection, and `.bands` v2 save/load round-trip.

### Changed
- **Viewport-only zoomed waveform rendering (`src/ui/waveforms/ZoomedWaveform.{h,cpp}`):**
  - Removed the up-to-32,000 px full-track `stripCache` image; replaced with a viewport-sized scrolling cache using `moveImageSection` to shift existing columns and redraw only newly exposed edges.
  - Removed `juce::AudioThumbnail` and `juce::AudioThumbnailCache` across `WaveformDisplay`, `ZoomedWaveform`, `JogWheel`, `DeckGUI`, and `MainComponent`.
  - Replaced timer polling with `juce::VBlankAttachment` and inter-block position estimation for monitor-synced scrolling.
  - Switched zoomed displays to a fixed shared window in seconds (default `8.0 s`, range `1–32 s`), adjusted by mouse wheel or `-`/`+` buttons for both decks together, and tempo-corrected so beats at the same effective BPM align.
  - Drew minor beat ticks toward the shared centre edge with stronger bar lines; hid minor ticks when beat spacing falls below `4 px`.
- **Direct waveform and jog wheel interaction (`src/ui/waveforms/ZoomedWaveform.{h,cpp}`, `src/ui/waveforms/JogWheel.{h,cpp}`, `src/ui/decks/DeckGUI.cpp`):**
  - Handled mouse events directly via callbacks instead of polling in `DeckGUI::timerCallback()` so short clicks are not lost.
  - Kept the dragged point under the cursor on the zoomed waveform (`deltaSecs = -dx / width * visibleSeconds`).
  - Updated `JogWheel` to `1.8 s` per full rotation with wrapped angle deltas, inner-disc **scratch** mode, and outer-ring **bend** mode (±4%).
- **Overview waveform polish (`src/ui/waveforms/WaveformDisplay.{h,cpp}`):**
  - Set `waveformCacheDirty = true` on new waveform data (`M24`) and called `repaint()` in `mouseExit()` to clear stale hover lines.
  - Shaded the already-played portion, displayed a timestamp tooltip at the mouse cursor, and used unified numbered cue colours across overview and zoomed displays.

## [0.9.17] - 2027-01-01

Plan 11 – Library and safe loading (`H33`, `H34`, `H38`, `M15`, `M23`).

### Added
- **Safe loading and quit guards (`src/Main.cpp`, `src/ui/decks/DeckGUI.{h,cpp}`, `src/ui/waveforms/WaveformDisplay.{h,cpp}`, `src/ui/settings/SettingsPanel.{h,cpp}`, `src/core/data/AppSettings.{h,cpp}`):**
  - Added "Lock playing deck" setting (enabled by default): loading onto a playing deck via sidebar, drag-and-drop, queue, MIDI, or keyboard prompts `"Deck N is playing. Load anyway?"`.
  - Added "Single click on overview waveform jumps while playing" setting (disabled by default): plain clicks are ignored while playing; dragging or `Ctrl`/`Cmd`+click jumps.
  - Added quit confirmation in `systemRequestedQuit()` when a deck is currently playing.
- **Undo manager and toast bar (`src/core/data/Library.{h,cpp}`, `src/ui/decks/DeckGUI.{h,cpp}`, `src/MainComponent.{h,cpp}`):**
  - Added `juce::UndoManager` support for library track removals and hot cue deletions with an 8-second `"… – Undo"` toast bar and `Ctrl`+`Z`.
  - Added confirmation dialog when removing non-empty library folders naming the folder and track count.
- **Tag metadata, session markers, tempo filter, and import progress (`src/core/data/Track.h`, `src/core/data/Library.{h,cpp}`, `src/ui/decks/DeckLibrarySidebar.{h,cpp}`):**
  - Added `artist`, `album`, `genre`, and `key` tag reading via TagLib during import and background backfill for existing tracks, with sortable persisted columns.
  - Added multi-word AND search across title, artist, album, genre, key, and folder with `"This folder / Everywhere"` scope and `"±6% BPM"` tempo match filter (including half/double).
  - Added visual markers for loaded-now (`●`), played-this-session (`✓`), and cached cues (`◆`).
  - Added sidebar import progress strip with Cancel button, subfolder import prompt (one folder vs keep structure), hash-based duplicate skipping inside the same folder (`M15`), and import summary dialog.
  - Added background file-existence check displaying missing files in grey with `"Locate…"` relocation.
- **Plan 11 unit test (`tests/EngineTests.cpp`):**
  - Added test covering multi-word search, sorting, identity-based selection preservation, and `±6%` tempo matching across 5,000 tracks.

### Changed
- **Queue and drag-and-drop (`src/ui/decks/DeckQueue.{h,cpp}`, `src/MainComponent.{h,cpp}`, `src/ui/decks/DeckLibrarySidebar.{h,cpp}`):**
  - Moved `juce::DragAndDropContainer` to `MainComponent` and wired `resolveDragSource` using track identity so library drags reach `DeckQueue` (`M23`).
  - Updated `DeckQueue` so single-click selects, double-click/`Enter`/"Load now" load and remove, rows use 24 px height / 13 px font, drag-and-drop reorders entries, context menu references stable entry IDs, and queues persist with a restore prompt on startup.
- **Library sidebar positioning & disappearing-panel fix (`src/MainComponent.{h,cpp}`, `src/ui/decks/DeckLibrarySidebar.{h,cpp}`):**
  - Opened the library sidebar over the deck being loaded (Deck 1 left, Deck 2 right) with width `(window width - 200) / 2` below the zoomed waveforms, keeping the mixer and opposite deck visible.
  - Added a mini transport strip (Play, CUE, Time) at the top of the sidebar for the covered deck.
  - Swapped the free strip and accent stripe to the matching edge.
  - Added explicit `sidebarOpen[2]` and `settingsOpen` flags checked before delayed `setVisible(false)` so rapid open/close never hides a reopened panel.
  - Added `Esc` to close, `Enter` to load, and `Ctrl`+`Enter` to queue.
- **Selection stability (`src/ui/decks/DeckLibrarySidebar.{h,cpp}`):**
  - Removed `selectedTrackRow`, always reading `trackList.getSelectedRow()` and restoring selection by track identity after search, sort, or library updates.
  - Updated context menu actions to store track identity rather than row index.
- **Hot cue deletion (`src/ui/decks/DeckGUI.cpp`):**
  - Removed the 14×14 `"x"` click area on hot cue buttons; hot cues are deleted via `Shift`+click or right-click menu.

## [0.9.16] - 2027-01-01

Plan 10 – Data and stability (`H41`, `M9`, `M10`, `M11`, `M12`, `M13`, `M14`, `M16`, `M17`, `M30`).

### Added
- **Atomic file writer (`src/core/data/SafeFileWriter.{h,cpp}`):**
  - Added `SafeFileWriter::writeFileSafely()` writing to a sibling temporary file, verifying open/write/flush/size/replace steps, keeping a single `.bak` backup of the previous non-empty file, and notifying the UI once on failure (e.g. disk full).
  - Switched `Library`, `TrackDataCache` (JSON + `.bands`), `AppSettings`, `MidiMappings`, and `KeyboardController` persistence to use `SafeFileWriter`.
- **Central background pool owner (`src/core/data/BackgroundJobs.{h,cpp}`):**
  - Replaced function-local static `ThreadPool`s (`trackDataPool`, `fileHashPool`, `bandAnalyzerPool`) with members of `BackgroundJobs` for explicit shutdown ordering: fast cancellation (1 s) for analysis/hashing and draining (5 s) for pending track-data writes (`M10`).
- **Audio-only track hashing (`src/core/data/FileHasher.{h,cpp}`):**
  - Hashed only the audio payload (`a2-<hex>`), skipping leading ID3v2 tags, trailing ID3v1/APEv2 tags, FLAC metadata blocks, and non-`mdat` MP4 atoms so editing tags keeps cues and beat grids attached (`M13`).
  - Added `FileHasher::computeLegacyHash()` and `TrackDataCache::migrateFromLegacyHash()` to migrate old cache files off-thread on import.
- **Plan 10 unit tests (`tests/EngineTests.cpp`, `tests/CMakeLists.txt`):**
  - Added tests for hash validation (`M30`), atomic Unicode writes with `.bak` backup (`SafeFileWriter`), and tag-independent audio hashing (`M13`).

### Changed
- **Clean exit and async lifetime safety (`H41`):**
  - Replaced both `juce::Thread::launch` calls in `Library` with `shouldExit()`-aware jobs on `Library::hashPool`.
  - Replaced raw `this` / `ownerPtr` / `mgr` captures in `callAsync` across `Library`, `BpmAnalysisManager`, `DeckGUI`, `MidiMappingsPanel`, and `MainComponent` with `WeakReference` or `Component::SafePointer`.
  - Gave `WaveformBandAnalyzer` a job-local `AudioFormatManager` and cooperative `shouldExit()` checks between read blocks.
  - Enforced shutdown order in `MainComponent::~MainComponent()`: stop keyboard/MIDI → stop audio → cancel analysis & import → flush settings, library, and track-data saves.
- **Track data validation and safe cue merging (`M9`, `M10`, `M30`):**
  - Added `TrackDataCache::isValidHash()` accepting `1–16` hex characters (with optional `a2-` prefix) and enforced it in `getCacheFile()` and `getBandsFile()`.
  - Validated loaded JSON values for finiteness, `[0, 1]` cue/loop/hue ranges, `loopOut > loopIn`, and added `"formatVersion": 1` to saved JSON.
  - Added `trackDataLoaded` and early-edit merge flags on `DeckGUI` so hot cues or loops changed before initial cache load completes merge cleanly instead of overwriting stored cues.
- **In-memory debounced settings (`M11`, `M12`):**
  - Cached `AppSettings.xml` in memory inside `SettingsStore`, writing safely 500 ms after the last change and immediately on exit via `AppSettings::flushPendingSave()`.
  - Added `juce::ChangeListener` in `SettingsPanel` to persist master/headphone audio devices whenever they change, not only when the panel closes.
  - Saved master, headphone, and cue/master mix gains on every `onValueChange` so scroll-wheel adjustments are persisted.
- **Permanent library folder IDs (`M14`):**
  - Added persistent UUID `folderIds` parallel to `trackFolders` in `Library` XML. Imports resolve by ID (recreating the folder if deleted mid-import) and deduplicate newly imported folder names (`"House"`, `"House (2)"`).

### Fixed
- **Initialised uninitialised `DeckGUI` members (`M16`):** Initialised `prevPlayerPos = -1.0`, `draggedIndex = -1`, `flash = false`, `counter = 0`, and `volRMS = -100.0f` in `DeckGUI.h`.
- **Windows Unicode paths in TagLib (`M17`):** Passed `filePath.toWideCharPointer()` to `TagLib::FileRef` under `#if JUCE_WINDOWS` in `BpmDetector::readBpmFromMetadata()`.

## [0.9.15] - 2027-01-01

Plan 09 – Sync, quantize and loops (`H9`, `H21`, `H22`, `M6`).

### Added
- **Shared `BeatMath` helper & immutable beat-grid snapshot (`src/core/analysis/BeatMath.h`, `src/core/audio/DJAudioPlayer.{h,cpp}`):**
  - Added allocation-free, header-only `BeatMath` utilities for seconds-to-beat, beat-to-seconds, next/nearest boundary, bar position, signed phase error, and the simplified 7-item quantize division table.
  - Published tempo and first-beat offset together as an immutable `BeatGridSnapshot` ring via an atomic pointer so the audio thread never reads a half-updated grid.
- **Per-type sample-exact quantized actions (`src/core/audio/TrackSource.h`, `src/core/effects/AudioCommandFifo.h`):**
  - Added `ScheduleAction` and `CancelPendingAction` commands with four independent pending slots (`Jump`, `LoopIn`, `LoopOut`, `BeatJump`) so a loop-out never cancels a waiting hot cue.
  - Evaluated scheduled targets per sample inside `TrackSource::getNextAudioBlock`, recalculating targets automatically when a new grid snapshot arrives or a jump occurs.
- **Atomic `SetLoop` and beat-based loop operations (`src/core/audio/TrackSource.h`, `src/core/audio/DJAudioPlayer.{h,cpp}`, `src/core/control/DeckController.{h,cpp}`):**
  - Added `SetLoop(inSecs, outSecs, active)` and `MoveLoopBeats(deltaBeats)` commands.
  - Clamped beat-based `halveLoop()` and `doubleLoop()` to `[1/32, 64]` beats when a valid grid exists.
  - Jumping outside an active loop now ends it; jumping inside keeps it active.
- **Plan 09 unit tests (`tests/EngineTests.cpp`, `tests/CMakeLists.txt`):**
  - Added `BeatSyncManager.cpp` (with `VD_HEADLESS_TESTS=1`) to `vd_tests`.
  - Added tests for `BeatMath` edge cases, sample-exact quantized jumps across block sizes (64–512), `SetLoop` inactive restore without playhead movement, loop exit on outside jump, 120/128 BPM and half/double sync alignment, and master handoff.

### Changed
- **Quantize rules and UI list (H22):**
  - Reduced `quantizeComboBox` from 11 items to 7 beat-named entries: `Off`, `1 Bar`, `1/2 Bar`, `1 Beat`, `1/2 Beat`, `1/4 Beat`, `1/8 Beat`.
  - Updated `DeckController` to keep Play/Pause and Loop ×½/×2 immediate, schedule Jump/BeatJump at the next boundary, and snap Set Hot Cue / Loop In / Loop Out to the nearest boundary (jumping back by overshoot when Loop Out is pressed slightly late).
- **Phase-locked `BeatSyncManager` and status feedback (H21):**
  - Switched sync polling from 50 ms to 10 ms (`tickSync()`), correcting errors ≤30 ms with a gentle ±0.5% PLL tempo bend and flagging/jumping on drift >30 ms.
  - Unified sync tempo limits to `[0.5, 2.0]`, respected half/double multipliers (`0.5`, `1.0`, `2.0`) in `phaseAlignSlave` and phase error calculation, added `tempoOnly` mode, per-deck latency compensation, and target-phase offset shifting when nudging a synced deck.
  - Added automatic master selection (picks the other playing deck, otherwise becomes master) and automatic master handoff when the master stops or is replaced.
  - Displayed live sync status directly on the `SYNC` button (`SYNC`, `MASTER`, `SYNCED`, `DRIFT`, `TEMPO`, `NO BPM`, `RANGE`).
- **Safe loop restore and debounced saving (H9, M6):**
  - Restored saved loops via a single `player->setLoop(inSecs, outSecs, false)` command so restored loops always start inactive and never move the playhead.
  - Debounced loop/cue cache saves by 200 ms on `DeckGUI` to batch rapid changes after engine confirmation.

## [0.9.14] - 2027-01-01

Plan 08 – BPM and beat grid (`H17`, `H18`, `H19`, `H20`).

### Added
- **Single-pass spectral-flux BPM & first-beat detector (`src/core/analysis/BpmDetector.{h,cpp}`):**
  - Streams audio to mono downsampled to ~11 kHz and computes full-band + bass-weighted (40–220 Hz) log-magnitude spectral flux at ~5.8 ms hop (64 samples).
  - Coarse tempo search via autocorrelation with a gentle 90–180 BPM prior, rejecting silence, noise, and short clips (< 4 s) as no BPM.
  - Fine two-stage tempo refinement over the full track down to 0.01 BPM using phase-folded onset alignment, integer snapping within 0.03 BPM, half/same/double comparison storing `altBpm`, and calibrated confidence.
  - Bass-weighted first-beat offset detection in 1 ms steps with attack walk-back (up to 18 ms) and bar downbeat estimation marked `downbeatUncertain` when low-confidence.
  - Added `BpmDetector::analyzeSamples()` overload for direct mono-buffer analysis and unit testing.
- **Grid section list (`src/core/analysis/BeatGrid.h`):** Added `BeatGridSection` and `BeatGrid::sections` (single constant-tempo entry) plus `downbeatUncertain` flag to prepare for multi-section tempo tracks.
- **Grid editing controls (`src/ui/decks/DeckGUI.{h,cpp}`):** Added `"B1"` ("Beat 1 here"), `"×2"`, and `"÷2"` buttons; changed nudge buttons `<`/`>` to 1 ms steps (10 ms with Shift); updated Tap Tempo to use the median interval and align grid offset to the playhead.
- **Plan 08 tests & eval script:** Added synthetic BPM/offset accuracy (70–180 BPM including 127.35 and 174), silence/noise/short-track rejection, and `detected`/`manual` separation/reset tests to `tests/EngineTests.cpp` (with `BpmDetector.cpp` and `TrackDataCache.cpp` added to `tests/CMakeLists.txt`). Added `scripts/eval_bpm.py` for checking cached results against a local CSV of known BPMs.

### Changed
- **Separated detected and manual grid data (H20):**
  - Added `DetectedGridData` (`bpm`, `offsetSecs`, `altBpm`, `confidence`, `version`, `downbeatUncertain`) and optional `ManualGridData` (`hasBpm`, `bpm`, `hasOffset`, `offsetSecs`) to `TrackData`, with `resolveEffectiveBeatGrid()` and automatic migration from legacy `isManualBpm`/`isManualOffset` flags.
  - Bumped `TrackData::kAnalysisVersion` to `2` so old tracks re-analyse in the background without wiping manual overrides.
  - `DJAudioPlayer::setBeatGrid()` no longer overwrites `detectedBpm`; added `setDetectedGrid()` and getters for detected offset, alternative BPM, confidence, and downbeat uncertainty.
  - `DeckGUI`'s BPM field now displays two decimals, saves only when text was actually edited, and `RESET` deletes manual overrides to restore detected values.
- **Analysis propagation & priority (H19):**
  - `BpmAnalysisManager` now passes the full `BpmResult` to listeners, runs loaded deck tracks on a separate high-priority pool ahead of library imports, notifies even when BPM is `0.0` (so `"analysing…"` clears), and preserves manual overrides on write.
  - Wired `Library::onBpmAnalysisComplete` to both decks (calling `beatSyncManager.onBpmUpdated(deckIndex)` on match) and `DeckGUI::onRequestBpmAnalysis` to `Library::analyzeTrackFile()` so drag-and-drop files are analysed and cached by hash.
  - Updated `DeckGUI` and `PlaylistComponent` to show `"analysing…"` while analysis is in flight, `"---"` when completed with no BPM, and two decimal places when detected.

## [0.9.13] - 2027-01-01

Plan 07 – MIDI (`H25`, `H27`, `H28`, `H29`, `H30`, `H31`, `M18`, `M19`, `M20`, `M21`).

### Added
- **MIDI mapping format v2 (`src/core/data/MidiMappings.{h,cpp}`, `src/core/midi/MidiMapper.h`):**
  - Added `version="2"` to `MidiMappings.xml` with optional per-mapping attributes (`mode`, `encoder`, `invert`, `sensitivity`, `ticksPerTurn`, `pickup`, `shift`).
  - Automatic backup of older v1 files to `MidiMappings.v1.xml` before the first save in v2 format.
  - Preserved unknown action names in `entry.unknownAction` instead of overwriting them with `"None"`.
  - Consolidated the two long name lists into a single `kTargetTable` powering `actionToString`, `stringToAction`, `getDisplayName`, `getAllInputChoices`, and `getAllOutputChoices`.
- **Jog wheel encoder support (H25):** Added `MidiMapper::decodeEncoderDelta()` supporting Two's complement, Offset 64, and Sign bit encoders. Jog wheel operates in seconds (`1.8 s` per turn, adjustable `ticksPerTurn` and `sensitivity`), bends tempo briefly while playing, seeks while stopped (4x faster with Shift), and coalesces ticks between UI updates.
- **Soft takeover & Arduino preset (H27):** Added per-mapping soft takeover (`pickup = true` by default) with `notifyExternalControlValue()`, `resetAllPickup()`, and `PickupStatus` callback. Added `MidiMappings::getArduinoPresetMappings()` and an `"Arduino"` button in `MidiMappingsPanel` matching `Arduino_DJ_Script/sketch_dj_midi.ino` (notes 60–63, CC 10–14 and 20–24).
- **Unified Hot Cue pads (H28):** Added `Deck1_HotCue_1..6` and `Deck2_HotCue_1..6` (empty sets, filled jumps, Shift+pad clears) as the new default, keeping legacy `HotCueSet` / `HotCueJump` actions intact. Added a one-time prompt in `MidiMappingsPanel` to convert legacy `HotCueSet` mappings.
- **New MIDI actions:** Added mappings for Browse Up/Down, Load Selected (Deck 1/2), Beat Jump ±4, Nudge ±, Loop ×½ / ×2 / Clear, Auto Loop (1/2/4/8 beats), Pad FX, Release FX, Beat FX Select/Division, Quantize toggle, Master Volume, Headphone Volume, Headphone Mix, and Shift layer.
- **Plan 07 unit tests:** Added tests in `tests/EngineTests.cpp` for encoder decoding (`H25`), soft takeover (`H27`), CC hold threshold (`H30`), learn mode guards and CC hysteresis (`H31`), and v2 migration/validation/unknown-action preservation (`M18`/`M19`). Added `MidiMapper.cpp` and `MidiMappings.cpp` to `tests/CMakeLists.txt`.

### Fixed
- **Legacy CueMon migration (M18):** Translated `Deck1_CueMon` and `Deck2_CueMon` to `Deck1_HeadphoneCue` and `Deck2_HeadphoneCue` on load.
- **Mapping validation (M19):** Validated channel (`0–16` input, `1–16` output), type (`0`/`1`), and note/CC number (`0–127`), skipping invalid rows and reporting the skipped count in `MidiMappingsPanel`.
- **MIDI connection & auto-reconnect (H29, M21):** Removed all places that erased the saved MIDI device ID when missing. Added device name persistence in `AppSettings` and replaced 2 Hz polling with `juce::MidiDeviceListConnection` to auto-reconnect by ID then name, show `"Connected"` / `"Waiting for <name>"` / `"None"`, and release all held actions (CUE, Shift, etc.) on disconnect.
- **CC hold threshold & learn mode (H30, H31):** Treated CC `0–63` as release and `64–127` as press for hold actions; allowed learning CC buttons; blocked actions while learning; ignored note-off; required ≥3 steps of movement for knob CCs; displayed what was learned (e.g. `"CC 21, ch 1"`) and warned if already mapped.
- **LED feedback (M20):** Capped VU meter updates at 20 Hz on change only; added feedback for unified `HotCue` and `HotCueJump` targets; added ~2 Hz blinking states for pending quantize actions and end-of-track near (≤30 s remaining); switched all LEDs off on exit.

## [0.9.12] - 2027-01-01

Plan 06 – Keyboard shortcuts (`H32`).

### Added
- **`KeyboardController` (`src/core/control/KeyboardController.{h,cpp}`):** Non-GUI keyboard shortcut controller mapping the full dual-deck layout (avoiding Y/Z for German/English keyboards) into Plan 05 `Action`s and global UI shortcuts, with a `KeyboardListenerAdapter` for JUCE.
  - Upper/lowercase normalization so Linux and Windows match identically while tracking Shift separately.
  - Key-repeat suppression for press/hold actions (while allowing repeats for crossfader and browsing).
  - Held-action tracking (`CUE`, `Nudge`) with release via `keyStateChanged` and automatic release on focus loss (`focusLost` + OS foreground check).
  - Text-field guard (ignores keys when a `TextEditor` is focused except `Esc` and `Ctrl`/`Cmd` combinations) and modal-dialog guard (pauses deck shortcuts while dialogs are open).
  - Conflict detection, swapping, and sparse XML override persistence to `~/.otodecks/KeyMappings.xml` (only changes from defaults are stored).
- **`Nudge` action handling in `DeckController`:** Added momentary ±4% speed bend for `ActionId::Nudge`, restoring `tempoRatio` on release.
- **Keyboard settings tab & overview (`src/ui/settings/KeyboardMappingsPanel.{h,cpp}`):** Added a "Keyboard" tab next to "MIDI" in `SettingsPanel` with click-to-rebind capture, conflict swap prompt, per-row and full reset, and a note about F10/F11/F12 desktop reservations. Added a `Ctrl+/` (`Cmd+/`) shortcuts overview dialog.
- **Dynamic tooltips & README table:** Updated tooltips in `MainComponent` and `DeckGUI` to display current bindings (refreshed automatically when bindings change) and added the full shortcut table to `README.md`.
- **Keyboard navigation helpers in `DeckLibrarySidebar`:** Added `moveSelection()`, `focusSearch()`, `getSelectedTrack()`, `loadSelectedTrack()`, and `removeSelectedTrackWithConfirm()`.
- **Plan 06 unit tests:** Added tests in `tests/EngineTests.cpp` for key-to-action mapping, upper/lower case normalization, text-field and dialog guards, focus-loss release, key-repeat suppression, conflict detection/swap, and sparse XML override persistence.

### Changed
- **Single keyboard listener on `MainComponent`:** Removed `library.addKeyListener(this)` and the old `MainComponent::keyPressed` stub; registered `KeyboardListenerAdapter` once on `MainComponent`.
- **Control focus handling:** Set `setWantsKeyboardFocus(false)` on mixer controls and all `DeckGUI` buttons/sliders so `Space` and arrow keys do not trigger the last-clicked control.

## [0.9.11] - 2027-01-01

Plan 05 – Shared action layer (`H10`, `H26`).

### Added
- **Shared action definitions (`src/core/control/Actions.h`):** Added `ActionId`, `ActionType`, `Action`, the metadata table `kActionTable` (name, type, value range, default), and shared range conversion helpers for tempo (`0.8`–`1.2`), EQ (`0.0`–`2.0`), trim (`−12` to `+12 dB`), filter (`−20000` to `+20000`), and crossfader (`−1.0` to `+1.0`).
- **Unified deck state (`src/core/control/DeckState.h`):** Added `TransportState` (`Empty`, `Loading`, `Stopped`, `Playing`, `Previewing`, `Ended`), value-based `CuePoint`, and `DeckState` snapshot derived directly from the engine.
- **Non-UI `DeckController` (`src/core/control/DeckController.{h,cpp}`):** Centralized transport rules (empty play is a no-op, play during loading queues start, CUE while playing stops at cue, end-of-track auto-advances if queued or stops), movable cue point, value-based `std::array<CuePoint, 6>` hot cues, loops, beat jump, tempo (breaks sync on manual change), EQ, filter, trim, quantize, and FX control state.
- **Shared `ActionDispatcher` (`src/core/control/ActionDispatcher.{h,cpp}`):** Routes deck and mixer actions from mouse, MIDI, and keyboard through one path, owns cross-deck delta-based EQ link mirroring (inverse direction across decks), and replaces the MIDI switch with the table-driven `ActionDispatcher::midiTargetToAction()`.
- **Plan 05 unit tests:** Added tests in `tests/EngineTests.cpp` covering the transport state table (`H10`), identical state for MIDI vs mouse actions (`H26`), and inverse EQ link mirroring across decks (`H26`). Added `DeckController.cpp` and `ActionDispatcher.cpp` to `tests/CMakeLists.txt`.

### Changed
- **Value-based waveform cue points:** Updated `WaveformDisplay` and `ZoomedWaveform` to store `std::vector<Control::CuePoint>` by value instead of raw pointers into `DeckGUI::cueTargets`.
- **Single source of truth in `DeckGUI`:** Removed `modeIsPlaying` and the `cueTargets` map from `DeckGUI`. Transport buttons, hot cues, beat jumps, loops, speed slider, EQ knobs, and `handleTransportCuePress()`/`Release()` now dispatch through `ActionDispatcher`/`DeckController`, and external updates (MIDI, EQ link, tempo) update sliders with `dontSendNotification`.
- **Table-driven MIDI routing in `MainComponent`:** Replaced the per-deck `switch` in `MainComponent::onMidiAction()` with `ActionDispatcher::midiTargetToAction()` + `actionDispatcher.perform()`, moved EQ link state out of `MainComponent` into `ActionDispatcher`, and routed `MainComponent::sliderValueChanged()` through `actionDispatcher`.

## [0.9.10] - 2027-01-01

Plan 04 – Headphone cue (`H2`, `H3`, `H4`, `H5`, `H37`, `M7`).

### Added
- **Independent per-deck cue routing (H2):** Replaced single `cueDeckIndex` / `cuePreviewActive` / `cuePreviewSavedDeckIndex` with independent atomic `headphoneOn[2]` and `previewing[2]` flags in `AudioEngine`. A deck is routed to headphones whenever either is true; the headphone button no longer mutes the master, while holding CUE preview optionally mutes the deck on the master via a 5 ms ramp (configurable in Settings → General, default on).
- **Cue/master mix and main-window headphone controls (H4):** Added `cueMixSlider` (`MIX`) and `hpVolSlider` (`HP`) to the mixer column in `MainComponent`, persisted in `AppSettings`, blending pre-fader cue audio with the master output.
- **Single-interface outputs 3/4 mode (H5):** Added `useOutputs34ForHeadphones` option in `SettingsPanel` and `AppSettings` so 4+ output audio interfaces can write master to outputs 1/2 and headphones to outputs 3/4 in the same callback with a shared clock.
- **Movable, saved transport cue point (H37):** Saved `cuePointRelative` in `TrackDataCache` (defaulting to `-1.0` for older cache files), snapped newly set cue points to the nearest beat when quantize is enabled, kept playback running when pressing Play while CUE is held, and rendered a dedicated amber cue marker with a top flag on `WaveformDisplay` and `ZoomedWaveform`.
- **Headphone device status & test tone (H4):** Added a `"no headphone device"` state on the deck headphone buttons (clicking opens audio settings), a warning banner in `SettingsPanel` when master and headphones share the same outputs, and a `"Test headphones"` toggle wired to `CueAudioCallback`'s 1 kHz test tone.
- **Plan 04 engine tests:** Replaced the old H2 master-mute test in `tests/EngineTests.cpp` with tests verifying pre-fader cue with fader at zero, CUE preview with the headphone button already on, simultaneous dual-deck previews released in any order, and cue/master mix blending.

### Changed
- **Single CUE button code path (H3):** `DeckGUI::CuePointGuard::mouseDown` now delegates left clicks directly to `handleTransportCuePress()`, removing duplicated logic and keeping `modeIsPlaying` / `playButton` in sync when CUE stops playback.
- **Single headphone mix queue with resampling & drift correction (H5, M7):** Replaced per-deck cue ring buffers in `DJAudioPlayer` with a single stereo `headphoneMix` FIFO in `AudioEngine`. Rewrote `CueAudioCallback` to start playback once ~20 ms are buffered, perform linear sample-rate conversion with ±0.5% proportional drift correction, reset the queue safely via an atomic flag on the reading thread, and skip ahead to 20 ms with a 2 ms fade if latency exceeds 100 ms.
- **Audio device init error handling (H4):** Replaced the dead `try/catch` around `cueDeviceManager.initialise()` in `MainComponent` with checks on the returned error string.

## [0.9.9] - 2027-01-01

Plan 03 – Audio engine and transport (`H1`, `H6`, `H11`, `M1`, `M2`, `M3`, `M4`, `M5`).

### Added
- **In-memory playback (H6):** Added `src/core/audio/TrackBuffer.h` for immutable decoded tracks (`std::shared_ptr<const TrackBuffer>`) with a 20-minute cap and streaming fallback for longer files. `AudioEngine::LoadJob` decodes in chunks with cancellation checks and reports progress via `AudioEngine::getLoadProgress()`.
- **Custom lock-free transport (H1):** Added `src/core/audio/TrackSource.h` replacing `AudioTransportSource` for in-memory playback. Features sample-exact positioning and looping before the resampler, 4 ms start/stop/jump crossfades, 3 ms loop-tail crossfade against pre-loop audio, lock-free buffer handoff with UI-thread retirement, and published atomics for UI getters.
- **Trim, limiter, and crossfader curves (H11):**
  - Added per-deck trim gain (−12 to +12 dB) saved in `TrackDataCache` (`trimDb`, defaulting to `0.0` for older cache files).
  - Added a master `juce::dsp::Limiter` after master volume with a −0.3 dBFS ceiling and safety clamp, plus latched per-deck clip and master limiting indicators.
  - Added `AudioEngine::CrossfaderCurve` (`Smooth` constant-power, `Linear`, `Cut`) persisted via `AppSettings`.
- **Engine tests:** Added Plan 03 unit tests in `tests/EngineTests.cpp` covering non-blocking `stop()`, start/stop ordering, sample-exact looping over 1,000 passes, Linkwitz-Riley EQ flatness and full kill, sample-rate-consistent filtering, and master limiter ceiling enforcement.

### Changed
- **Signal path order:** Reordered `DJAudioPlayer` processing to `TrackSource -> resampling -> trim -> Linkwitz-Riley EQ -> HP/LP filter -> FxChain -> [cue tap] -> fader × crossfader -> [cue mute ramp] -> output`, so FX tails fade under the fader and the headphone tap sits pre-fader.
- **Non-blocking `Stop` command (H1):** Added `AudioCommand::Tag::Stop` and removed `DJAudioPlayer::renderWithLoop`. `stop()` now queues on the FIFO and returns immediately even when no audio device is running.
- **Safe command queue (M4):** Moved continuous controls (fader, crossfader, trim, speed, EQ, filter) to atomics with latest-value-wins semantics. `postCommand()` now logs dropped commands on overflow, and `AudioCommandFifo.h` documents that the newly pushed command is dropped when full.
- **Control smoothing (M3):** Added `juce::SmoothedValue` ramps (~20 ms) for fader, crossfader, trim, master volume, EQ, and filter (with 32-sample sub-block updates), plus a 5 ms ramp on cue mute.
- **4th-order Linkwitz-Riley EQ (M2):** Replaced shelf/peak IIR filters with Linkwitz-Riley crossovers at 250 Hz and 2.5 kHz with an all-pass aligned low band. Updated EQ knob range to `0.0`–`2.0` (`0.0` = full kill, `1.0` = 0 dB, `2.0` = +6 dB) in `DeckGUI` and `MainComponent`.
- **Sample-rate tracking (M1):** Added an allocation-free RBJ biquad HP/LP filter and stored EQ/filter targets as atomics so `prepareToPlay()` recalculates all coefficients cleanly for any sample rate.
- **Load status & progress (M5):** Added generation checking to `AudioEngine::completeLoadFailed()`, a 5-second `"Could not load: <file name>"` overlay via `DeckGUI::deckLoadFailed()`, and percentage progress updates during loading.

## [0.9.8] - 2027-01-01

Plan 02 – Build, dependencies and tests (`H40`, `M28`, `M29`, `M31`, `M32`).

### Changed
- **Pinned dependencies (H40):**
  - Pinned JUCE to commit `ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a` (`9.0.7`) and TagLib to commit `016379cdfc04346686d0d97293ce4b08308233c8` (`v2.3.2`).
  - Removed `FIND_PACKAGE_ARGS` so system-installed packages cannot silently override pinned versions.
  - Kept local `lib/JUCE` and `lib/taglib` overrides for offline builds with status messages when used.
  - Removed unused `xwax` dependency and SDL include checks.
  - Explicitly set `JUCE_USE_MP3AUDIOFORMAT=1`, `JUCE_WEB_BROWSER=0`, and `JUCE_USE_CURL=0` on `juceDjApp`, and removed GTK3, WebKit2, and libcurl detection blocks from `CMakeLists.txt`.
  - Removed unused TagLib includes from `src/core/audio/DJAudioPlayer.cpp`.
- **Android permissions (M29):** Removed unnecessary permissions (`RECORD_AUDIO`, `MODIFY_AUDIO_SETTINGS`, `BLUETOOTH`, `BLUETOOTH_CONNECT`, `POST_NOTIFICATIONS`, `WRITE_EXTERNAL_STORAGE`, `READ_MEDIA_VIDEO`, `READ_MEDIA_IMAGES`, `CHANGE_WIFI_MULTICAST_STATE`, `INTERNET`) from `platforms/android/AndroidManifest.xml`, keeping only `READ_MEDIA_AUDIO` and `READ_EXTERNAL_STORAGE` (maxSdkVersion 32).
- **Microphone permission removed (M28):** Removed `MICROPHONE_PERMISSION_ENABLED` and `MICROPHONE_PERMISSION_TEXT` from `CMakeLists.txt` and `src/CMakeLists.txt`, and called `initAudio()` directly in `MainComponent`.

### Added
- **Automated engine tests (M32):** Added `VD_BUILD_TESTS` CMake option and `tests/` (`CMakeLists.txt`, `main.cpp`, `TestHelpers.h`, `EngineTests.cpp`) covering loops (`C1`), device restart (`C4`), and headphone cue leak (`H2`).
- **CI workflow:** Added `.github/workflows/ci.yml` for cross-platform build/test (Linux, Windows, macOS) with FetchContent caching, plus Linux ASan and TSan test jobs.
- **Third-party licensing notes (M31):** Added `THIRD-PARTY.md` documenting JUCE and TagLib licences and the open project `LICENSE` decision.

## [0.9.7] - 2027-01-01

Plan 01 – Critical hotfixes (`C1`–`C7`, `H7`, `H8`, `H23`, `H24`, and `H2` early fix).

### Fixed
- **Loops (C1):** Split audio blocks at loop-out inside `DJAudioPlayer::renderWithLoop` so loops wrap mid-block and work reliably again.
- **Dangerous `D` key (C2):** Removed the global `D` key handler that silently deleted library tracks/folders and removed unused `Library::deleteItem()`. `MainComponent::keyPressed` now returns `false` so child components receive key events.
- **Full-volume jump on load (C3):** Removed `player->setGain(1.0, true)` from `DeckGUI::finishLoadDeck()` so loading a track preserves the channel fader position.
- **Silence after audio device change (C4):** Stopped removing mixer inputs in `AudioEngine::releaseResources()` so players stay registered across device/buffer changes.
- **Headphone cue leak (H2, partial):** Added an early return in `AudioEngine::setCueDeck` when re-selecting the already-cued deck.
- **Library data safety (C5):**
  - Removed `file.deleteFile()` / `file.create()` from `Library::~Library()`.
  - Updated `Library::persistTreeToDisk` to return `bool`, verify stream open/flush/status, write a `.bak` backup of the previous non-empty `Resource.xml`, and atomically overwrite via `juce::TemporaryFile`.
  - Validated loaded library XML (`isValid()` and type `"main"`), falling back to `.bak` or preserving damaged files as `Resource.damaged-<date>.xml` with a user warning.
  - Enforced single application instance in `OtoDecksApplication::moreThanOneInstanceAllowed()` and brought the existing window to front on relaunch.
- **Hot cues wiped by BPM analysis (C6):** Added `analysisVersion` (`kAnalysisVersion = 1`) to `TrackData` and persisted it in JSON. Updated `BpmAnalysisManager::AnalysisJob` to merge analysis results via `TrackDataCache::updateAsync` (preserving hot cues, loops, and manual BPM overrides) and skip tracks already analysed with the current version even when BPM is `0`.
- **MIDI thread safety (C7):** Dispatched incoming MIDI messages to the UI thread in `MidiMapper::handleIncomingMidiMessage` using `juce::WeakReference<MidiMapper> weakSelf`, moved processing to `MidiMapper::handleMessageOnUiThread`, called `learnCallback` directly on the UI thread, and removed the redundant `callAsync` in `MainComponent::onMidiAction`.
- **Crossfader centre (H7):** Always recalculate both deck crossfader gains in `MainComponent::sliderValueChanged`, including at `0.0`.
- **Skipped queue entries (H8):** Prevented auto-advance from popping the next queue track while `player->getLoadingState() == DJAudioPlayer::LoadingState::Loading`.
- **Bad BPM values (H23):** Added `isPlausibleBpm(double)` (`20.0`–`400.0`, finite) in `BeatGrid.h` and applied it in `BpmDetector::readBpmFromMetadata`, `TrackDataCache::load`, `Library` XML loading, `DJAudioPlayer::setBeatGrid`, and `ZoomedWaveform::paint` (also skipping grids with more than 500 lines).
- **MIDI mappings Type column (H24):** Fixed `TypeComboBox` item IDs in `MidiMappingsPanel` to `1` ("Note") and `2` ("CC") to match the rest of the code.

## [0.9.6]

- Previous baseline release before Plan 01 hotfixes.
