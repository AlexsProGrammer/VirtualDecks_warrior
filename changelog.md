# Changelog

All notable changes to VirtualDecks are documented in this file.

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
