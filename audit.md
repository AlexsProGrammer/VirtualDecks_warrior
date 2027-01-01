# VirtualDecks audit

Version 0.9.6, commit `71f717d`, audited 1 January 2027.

> **Status update (0.9.21, 1 January 2027):** Plans 01–08 and 10–14 are implemented in code (runtime `ctest` and manual hardware/audio verification remain pending in a JUCE build environment). Plan 09 (Sync, quantize and loops: `H9`, `H21`, `H22`, `M6`) is partially started. Plan 15 (Cleanup and docs: `M33`) has completed dead-code removal, unified versioning, `README.md`, `Build.md`, `ARCHITECTURE.md`, `.github/copilot-instructions.md`, `.clang-format`, `.editorconfig`, and `changelog.md`; the `LibraryModel`/`PlaylistComponent` split, `DeckGUI` decomposition, and bulk formatting pass remain pending a JUCE build environment.

The base is solid: the structure is clear, the UI and audio threads are mostly kept apart, and loading, hashing and analysis run in the background. But several core functions do not do what the interface shows, and some can hurt you in the middle of a set.

| Severity | Count | Meaning |
|---|---|---|
| Critical | 7 | Data loss, a crash, dead audio, or a core feature that does not work |
| High | 42 | Wrong behaviour you will meet in normal use, or a serious risk |
| Medium | 33 | Limited impact, polish, maintenance |

**Fix these first:**

1. Loops do not loop (C1). The code was removed by accident in June 2026.
2. The `D` key deletes a whole library folder without asking (C2).
3. Loading a track sets the deck to full volume even when its fader is down (C3).
4. Changing the audio device silences the app until you restart it (C4).
5. Library and hot cues can be lost (C5, C6).

Most of these are small changes. See [Smallest fixes](#smallest-fixes) and [Suggested order](#suggested-order).

## How this was checked

- I read almost all of the source, about 18,700 lines.
- Findings marked **[tested]** were also reproduced. I built a small test program outside the repo that runs your real `AudioEngine`, `DJAudioPlayer`, effects and `BpmDetector` code against current JUCE. The numbers quoted come from it.
- Everything else comes from reading the code. I did not start the full app, use a MIDI controller, or test on Windows, macOS or Android.
- No source file was changed.

---

## Critical

### C1. Loops do not loop **[tested]**
[DJAudioPlayer.cpp:59-120](src/core/audio/DJAudioPlayer.cpp#L59-L120)

Setting IN and OUT marks the loop as active in the UI, but nothing sends the playhead back. In the test, a loop from 1.0 s to 2.0 s was active, and five seconds later the track was at 7.0 s with the loop still shown as on.

Commit `4a1dcb5` ("fix volume sliders in settings freeze the ui") removed the check from the audio callback. IN, OUT, RELOOP, ×½, ×2, the waveform overlay and the MIDI LEDs are all affected.

**Fix:** put the check back. The old version only looked once per audio block, so loops ran up to one block too long and drifted. Better: split the block at the loop end, jump to loop-in, render the rest, and add a crossfade of a few milliseconds.

### C2. The `D` key deletes a library folder
[MainComponent.cpp:1122-1129](src/MainComponent.cpp#L1122-L1129), [Library.cpp:225-251](src/core/data/Library.cpp#L225-L251)

This is the only keyboard shortcut in the app. It was written for an old library view that is no longer shown. Because no track can be selected there any more, it always takes the "delete folder" path and removes the selected folder (the first one after launch) whenever more than one exists. There is no question, no message and no undo, and the loss is saved on exit.

JUCE reports this key differently per system. On Linux it needs a capital `D` (Shift or Caps Lock). On Windows a plain `d` is enough.

**Fix:** remove the handler. Bring deletion back as the Delete key inside the library sidebar, with a confirmation.

### C3. Loading a track sets the deck to full volume
[DeckGUI.cpp:1749](src/ui/decks/DeckGUI.cpp#L1749)

`finishLoadDeck()` calls `player->setGain(1.0, true)`, but the volume fader keeps its old position. If you pull the fader down, load the next track and press play, it plays at full level while the fader shows zero.

**Fix:** delete the line, or send the current fader value instead.

### C4. Changing the audio device silences the app **[tested]**
[AudioEngine.cpp:142-148](src/core/audio/AudioEngine.cpp#L142-L148)

`releaseResources()` removes both decks from the mixer. They are only added in the constructor, so they never come back. JUCE calls this function every time the device stops: a new output, a new buffer size or sample rate, or an unplugged USB interface. In the test the level went from 0.212 to 0.000 and the playhead froze while the deck still reported "playing".

Commands from the UI also stop being processed, and pressing stop then freezes the window for about one second (1036 ms measured).

**Fix:** remove the `removeAllInputs()` call.

### C5. The library file can be wiped
[Library.cpp:180-184](src/core/data/Library.cpp#L180-L184), [Library.cpp:1072-1087](src/core/data/Library.cpp#L1072-L1087), [Library.cpp:34-63](src/core/data/Library.cpp#L34-L63), [Main.cpp:22](src/Main.cpp#L22)

- On exit the file is deleted **before** the new one is written. A crash, a full disk or a power cut at that moment loses the library.
- The writer does not check whether writing worked before it replaces the old file.
- An unreadable or damaged file is treated as an empty library, which is then saved over the original on exit.
- Two copies of the app can run at once. The last one closed overwrites the other's changes.

**Fix:** drop the delete and create calls (the temporary-file method already replaces the file safely), check every write, keep a `.bak`, refuse to save after a failed load, and allow only one instance.

### C6. BPM analysis deletes saved hot cues, loops and grids
[BpmAnalysisManager.cpp:86-90](src/core/analysis/BpmAnalysisManager.cpp#L86-L90), [BpmAnalysisManager.cpp:122-126](src/core/analysis/BpmAnalysisManager.cpp#L122-L126), [Library.cpp:151-155](src/core/data/Library.cpp#L151-L155)

When analysis finishes, it writes a fresh, empty track record over the existing one. If you import a folder and set hot cues while analysis is still running, they are lost from disk unless you edit a cue again afterwards.

Tracks where no BPM is found are analysed again on every launch, so they lose their cues every time. These writes also bypass the single queue that the other track-data updates use.

**Fix:** load the existing record, change only the BPM fields, and go through the same queue. Remember failed analyses so they are not repeated.

### C7. MIDI settings can crash the app while a controller sends data
[MidiMapper.cpp:18-31](src/core/midi/MidiMapper.cpp#L18-L31), [MidiMapper.cpp:173-215](src/core/midi/MidiMapper.cpp#L173-L215)

The MIDI thread walks through the mapping list while the settings window can replace that same list. The learn callback has the same problem. Editing a mapping while you move a knob can therefore read freed memory, which means a random crash.

**Fix:** pass only the raw MIDI message to the UI thread and do the lookup there. Actions already run on that thread, so this costs nothing and removes the problem completely.

---

## High

### Audio and transport

**H1. A quick start and stop leaves the deck playing. [tested]** [DJAudioPlayer.cpp:359-376](src/core/audio/DJAudioPlayer.cpp#L359-L376)
Start goes through the command queue, stop does not. If both happen before the next audio block, stop runs first and the deck then starts. This affects short CUE taps in particular. Stop also waits on the UI thread, and it is called on every timer tick while you scrub ([DeckGUI.cpp:1541-1561](src/ui/decks/DeckGUI.cpp#L1541-L1561)). Fix: send both through the queue and fade out over a few milliseconds.

**H2. Holding CUE on a deck that is already in the headphones plays it to the audience. [tested]** [AudioEngine.cpp:165-182](src/core/audio/AudioEngine.cpp#L165-L182), [MainComponent.cpp:675-705](src/MainComponent.cpp#L675-L705)
Calling `setCueDeck()` twice for the same deck switches the headphone feed off and un-mutes the master, while the deck is still listed as cued. In the test the master went from silent to full level. When you release CUE, your headphone selection is also lost. The preview state is shared by both decks, so previewing both at once mixes them up.

**H3. The CUE button behaves differently with mouse and MIDI.** [DeckGUI.cpp:2763-2790](src/ui/decks/DeckGUI.cpp#L2763-L2790) vs [DeckGUI.cpp:2811-2848](src/ui/decks/DeckGUI.cpp#L2811-L2848)
The mouse version is a copy that misses the headphone routing, so a mouse preview plays on the master. Right-click triggers it too. Fix: call one shared function.

**H4. Headphone cue is not a real pre-listen.** [DJAudioPlayer.cpp:59-110](src/core/audio/DJAudioPlayer.cpp#L59-L110)
- The signal is taken after the fader and crossfader, so a deck with its fader down is also silent in the headphones.
- Switching it on mutes that deck for the audience.
- If the headphone device failed to open, the deck just goes silent, with no message. The `try/catch` at [MainComponent.cpp:113-147](src/MainComponent.cpp#L113-L147) never catches this, because JUCE returns an error text instead of throwing.

Fix: take the signal before the fader, do not mute the master, add a cue/master mix knob, and show device errors.

**H5. Headphones and master run on separate clocks.** [CueAudioCallback.cpp](src/utilities/CueAudioCallback.cpp), [DJAudioPlayer.cpp:140-188](src/core/audio/DJAudioPlayer.cpp#L140-L188)
Different sample rates are not converted, so the headphone pitch can be wrong. Even with equal rates two devices slowly drift, which adds delay (up to about 1.5 s) or dropouts. That makes beatmatching by ear unreliable. Fix: resample with drift correction, and recommend one four-channel interface as the preferred setup.

**H6. Files are read and decoded inside the audio callback.** [DJAudioPlayer.cpp:443](src/core/audio/DJAudioPlayer.cpp#L443)
There is no read-ahead buffer, so a slow disk, USB stick or network drive causes dropouts. Fix: pass a `TimeSliceThread` and about 32,768 samples of read-ahead, or decode the whole track into memory.

**H7. Crossfader centre is not handled.** [MainComponent.cpp:1085-1098](src/MainComponent.cpp#L1085-L1098)
The code covers values above and below zero, but not exactly zero. "Reset to centre" leaves the other deck as quiet as it was. Only a linear curve exists, although the README promises configurable ones.

**H8. Auto-advance can skip queued tracks.** [DeckGUI.cpp:1647-1654](src/ui/decks/DeckGUI.cpp#L1647-L1654)
The check runs every 33 ms and does not know that a load is already running, so a slow load takes several tracks out of the queue. Fix: skip the check while loading.

**H9. A saved loop moves the start position.** [DeckGUI.cpp:1808-1818](src/ui/decks/DeckGUI.cpp#L1808-L1818)
Restoring a loop jumps the playhead to loop-in and then loop-out, and leaves it there, unless "start at first hot cue" is on. Fix: set the loop points directly, without moving the playhead.

**H10. The play button loses track of the real state.** [DeckGUI.cpp:956-963](src/ui/decks/DeckGUI.cpp#L956-L963), [DeckGUI.cpp:2780-2783](src/ui/decks/DeckGUI.cpp#L2780-L2783)
- Play on an empty deck arms it, so the next track starts by itself as soon as it loads.
- CUE while playing stops the audio, but the button stays on "playing".
- At the end of a track you have to press play twice.

Fix: keep one real transport state and derive the button from it.

**H11. No headroom and no limiter.** [AudioEngine.cpp:124-140](src/core/audio/AudioEngine.cpp#L124-L140)
Two loud tracks with the crossfader centred add up to more than full scale and clip. EQ boosts reach +6 dB, and Reverb adds about 3 dB more (measured). Fix: add a master limiter and a clip light, plus a gain/trim knob per deck.

### Effects

**H12. Nine effects do nothing. [tested]** [FxFactory.cpp](src/core/effects/FxFactory.cpp)
Sweep, Spiral, Trans, SlipLoop, Pitch, L.C.Echo, Helix, MobSaw and MobTri let the audio through unchanged, but look like working effects. Of 25 selectable effects, 16 do something; the README says 28. Fix: hide or grey them out until they exist.

**H13. Beat FX "Filter" is not neutral at its centre, and allocates memory in the audio callback. [tested]** [FxProcessors.h:211-235](src/core/effects/FxProcessors.h#L211-L235)
At the default position it is an 8 kHz low-pass (−3 dB at 8 kHz, −11 dB at 12 kHz). Just above the centre it jumps to a high-pass. It also allocates memory once per audio block, which the README rules out. Fix: a neutral zone at the centre and a buffer created in advance.

**H14. BackSpin starts with silence. [tested]** [FxChain.h:53-67](src/core/effects/FxChain.h#L53-L67), [FxProcessors.h:556-650](src/core/effects/FxProcessors.h#L556-L650)
BackSpin needs recorded audio, but the chain only runs it while the button is held. The first 250 ms were silent in the test. Later uses can replay old audio. Fix: keep recording while the effect is idle.

**H15. The effects UI and the audio disagree.**
- Changing the Beat FX while it is ON turns the sound off, but the button and LED stay on ([FxChain.h:88-97](src/core/effects/FxChain.h#L88-L97), [DeckGUI.cpp:2510-2513](src/ui/decks/DeckGUI.cpp#L2510-L2513)).
- Right-clicking a tile opens the settings of the *previous* effect, because selection is delayed and the window opens at once ([DeckGUI.cpp:2488-2491](src/ui/decks/DeckGUI.cpp#L2488-L2491)).
- The empty eighth pad tile ("-") triggers R.Echo ([DeckGUI.cpp:2475-2486](src/ui/decks/DeckGUI.cpp#L2475-L2486)).
- The wet and division controls show other values than the effect uses, and division does nothing for effects without a time setting.

**H16. Effects switch hard. [partly tested]** [FxProcessors.h:44-107](src/core/effects/FxProcessors.h#L44-L107)
Echo and reverb tails are cut off when you let go, which is exactly the moment they are meant for. Switching can click. Echo and Delay also cut the track's own level by about 6 dB as soon as they start (measured). Fix: short ramps, keep the original signal at full level, and let tails ring out.

### Tempo, sync and quantize

**H17. The position of the first beat is never detected.** [BpmDetector.cpp](src/core/analysis/BpmDetector.cpp), [DeckGUI.cpp:1791-1797](src/ui/decks/DeckGUI.cpp#L1791-L1797)
The grid always starts at 0:00. Most tracks do not start exactly on a beat, so grid lines, quantize and sync phase are off until you shift them by hand in 10 ms steps. This is the main reason the tempo features cannot be trusted. Fix: detect the first beat, add "set beat 1 here", and let tap set the phase.

**H18. BPM values are not precise enough. [tested]** [BpmDetector.cpp](src/core/analysis/BpmDetector.cpp)
On clean synthetic beats the error was up to 0.7 BPM (127 → 127.7, 140 → 139.5), each time with full confidence. 174 BPM was read as 87. An error of 0.3 BPM already puts the grid about 0.3 beats off after one minute. Fix: refine the result over the whole track, and offer ×2 and ÷2 buttons.

**H19. Decks are not told when analysis finishes.** [Library.cpp:717](src/core/data/Library.cpp#L717), [BeatSyncManager.cpp](src/core/analysis/BeatSyncManager.cpp)
A track loaded before its analysis is done shows no BPM until you load it again. `onBpmUpdated()` exists but is never called. Files dropped straight onto a deck are never analysed, so sync, quantize and beat jump do not work for them.

**H20. Manual grid edits overwrite the detected BPM.** [DeckGUI.cpp:1290-1297](src/ui/decks/DeckGUI.cpp#L1290-L1297), [DeckGUI.cpp:323-334](src/ui/decks/DeckGUI.cpp#L323-L334), [DJAudioPlayer.cpp:777-780](src/core/audio/DJAudioPlayer.cpp#L777-L780)
RESET cannot restore the original. Just clicking into the BPM field and leaving it saves the rounded value as a manual one.

**H21. Sync does not stay in sync.** [BeatSyncManager.cpp](src/core/analysis/BeatSyncManager.cpp)
- Phase is aligned once and never corrected.
- A hot cue, beat jump or loop on a synced deck breaks the phase, but the UI still says SYNCED. So does removing the master.
- Phase alignment ignores half and double tempo.
- Without a master deck, SYNC just switches itself off, and the reason is only shown in the Sync tab.

Fix: pick the other playing deck as master automatically, and realign after every jump.

**H22. Quantize fires at the wrong moment.** [DeckGUI.cpp:922-955](src/ui/decks/DeckGUI.cpp#L922-L955), [DeckGUI.cpp:1636-1641](src/ui/decks/DeckGUI.cpp#L1636-L1641)
It uses a 33 ms UI timer and the position at the time it fires, so it can be up to 33 ms late. It is not recalculated after a seek or tempo change. Play from a stopped deck waits for a beat that never comes closer, while the same action over MIDI starts at once. Fix: schedule the action in the audio thread at an exact sample position.

**H23. A bad BPM tag can freeze the app.** [BpmDetector.cpp:294-313](src/core/analysis/BpmDetector.cpp#L294-L313), [ZoomedWaveform.cpp:95-122](src/ui/waveforms/ZoomedWaveform.cpp#L95-L122)
Any positive number in a file's BPM tag is accepted. A huge value makes the grid drawing loop run almost forever. One damaged or malicious file is enough, and the value is saved. Fix: accept only 20 to 400 BPM, for tags and for saved data, and limit the number of lines drawn.

### MIDI

**H24. The Type column in the mapping table is wrong.** [MidiMappingsPanel.cpp:504-518](src/ui/settings/MidiMappingsPanel.cpp#L504-L518)
Notes are shown as "CC", CC entries are blank, and choosing "CC" saves "Note". Fix: use the ids 1 and 2.

**H25. The jog wheel jumps through the track.** [MainComponent.cpp:834-840](src/MainComponent.cpp#L834-L840), [MainComponent.cpp:877-883](src/MainComponent.cpp#L877-L883)
Each step moves `(value − 64) × 0.1 %` of the track length. Encoders that send 1 and 127 jump about 6 % per tick, roughly 19 s in a five-minute track. The same turn also moves further in longer tracks. Fix: work in seconds, and offer the common encoder modes plus nudge and scratch.

**H26. MIDI bypasses the on-screen controls.** [MainComponent.cpp:826-876](src/MainComponent.cpp#L826-L876), [MainComponent.cpp:914-919](src/MainComponent.cpp#L914-L919)
- Tempo changes the player directly. The slider does not move and sync stays "on".
- The MIDI range is 0.5 to 1.5, the slider's 0.5 to 2.0, and the README says 0.8 to 1.2.
- EQ over MIDI ignores the chain lock that links both decks.

Fix: send mouse, MIDI and keyboard through one shared action layer.

**H27. Values jump when you touch a knob.** [MainComponent.cpp:813-833](src/MainComponent.cpp#L813-L833)
There is no soft takeover. The bundled Arduino script shares two knobs between five modes, so every mode change causes a jump in volume, filter or EQ. Fix: ignore a knob until it passes the current value. The default mappings should also match the script.

**H28. Pads overwrite hot cues.** [MainComponent.cpp:741-812](src/MainComponent.cpp#L741-L812)
The default pads use "Set", so every press replaces the saved cue. Fix: one action that sets an empty pad and jumps on a filled one, plus Shift to clear.

**H29. A missing controller is forgotten.** [MainComponent.cpp:166-172](src/MainComponent.cpp#L166-L172)
If it is not plugged in at launch, the saved choice is erased. Nothing reconnects after a cable problem. Fix: keep the choice and reconnect when the device returns.

**H30. Hold-CUE can get stuck on controllers that use CC buttons.** [MidiMapper.cpp:207-214](src/core/midi/MidiMapper.cpp#L207-L214)
The release message (value 0) is dropped for button actions, so the preview never ends. Fix: treat 0 as a release for hold actions.

**H31. Learn mode also performs the action.** [MidiMapper.cpp:173-215](src/core/midi/MidiMapper.cpp#L173-L215)
Mapping a button during a set can start a deck. Messages that are still waiting can also replace the one you meant. Fix: pause actions while learning and accept only the first message.

### Keyboard

**H32. There are no usable shortcuts.** [MainComponent.cpp:1122-1129](src/MainComponent.cpp#L1122-L1129)
Apart from `D` (C2) nothing is mapped, and the handler reports every other key as handled. Play, CUE, hot cues and browsing all need the mouse, which can only do one thing at a time. See [Keyboard shortcuts](#keyboard-shortcuts).

### UI and everyday use

**H33. The library covers the other deck.** [MainComponent.cpp:66-85](src/MainComponent.cpp#L66-L85)
Choosing a track for deck 1 hides the live controls of deck 2, just when you need them. Opening a panel within 240 ms of closing it makes it disappear again ([MainComponent.cpp:652-655](src/MainComponent.cpp#L652-L655)); the library has the same problem. Fix: a library area below the decks, or a narrower panel that leaves the mixer and both transports visible.

**H34. One wrong click can stop the music.**
- Loading onto a playing deck replaces the track without asking.
- A single click in the queue loads the entry, and the entry stays in the queue.
- A click on the overview waveform of a playing deck jumps there.
- Closing the window while a deck plays quits at once.
- The "x" that deletes a hot cue is only 14 × 14 px and sits on the cue button. Cues, folders and tracks are removed without a question or undo.

Fix: a "lock playing deck" option (on by default), double-click to load, undo for deletions, and a question before quitting while playing.

**H35. The zoomed waveforms cannot be used to beatmatch.** [ZoomedWaveform.cpp](src/ui/waveforms/ZoomedWaveform.cpp)
The visible window is 1/40 of the track length at normal speed, so each deck has its own time scale and beats never line up visually. Fix: the same fixed time window on both decks (for example 8 s, adjustable), corrected for tempo, with a shared centre line.

**H36. Jog and waveform dragging feel random.** [ZoomedWaveform.cpp:290-301](src/ui/waveforms/ZoomedWaveform.cpp#L290-L301), [JogWheel.cpp:132-147](src/ui/waveforms/JogWheel.cpp#L132-L147)
Every mouse event moves 0.1 s, no matter how far you drag. There is no scratching and no way to gently push or slow the tempo. Fix: move by real distance, and add pitch bend buttons.

**H37. The CUE point cannot be moved.** [DeckGUI.cpp:2766-2790](src/ui/decks/DeckGUI.cpp#L2766-L2790)
It is set by the first press and stays until you load another track. Fix: when the deck is paused away from the cue point, CUE should set a new one there, as on CDJs.

**H38. The library can load the wrong track and is hard to search.** [DeckLibrarySidebar.cpp](src/ui/decks/DeckLibrarySidebar.cpp)
- After arrow keys or a search, the highlighted row and the track that Load uses can differ.
- Column headers can be clicked but do not sort.
- There is no artist column. Search covers only titles in the current folder.
- Import shows no progress and ignores subfolders. Files that were moved or deleted are not marked.

**H39. Tempo control is too coarse, and key lock is missing.** [DeckGUI.cpp:110](src/ui/decks/DeckGUI.cpp#L110)
The slider covers 50 to 200 %, so one pixel is a large step. The README calls it pitch-preserving, but the tempo change also shifts the pitch. Fix: ranges of ±6, ±10, ±16 and ±50 %, Shift for fine steps, double-click to reset, and key lock (for example with Rubber Band or SoundTouch).

### Security, build and stability

**H40. Dependencies are not pinned.** [CMakeLists.txt:34-80](CMakeLists.txt#L34-L80)
JUCE, TagLib and xwax are downloaded from the newest `master` at build time. Any upstream change, including a compromised one, goes straight into your app, and builds cannot be repeated. It already matters today: MP3 works only because current JUCE enables it by default, while older versions left it off. Fix: pin release tags or commits, and set `JUCE_USE_MP3AUDIOFORMAT=1` yourself. xwax is downloaded but not used by any source file, so remove it.

**H41. Quitting during background work can crash.** [Library.cpp:127](src/core/data/Library.cpp#L127), [Library.cpp:666](src/core/data/Library.cpp#L666), [WaveformBandAnalyzer.cpp](src/core/analysis/WaveformBandAnalyzer.cpp)
Detached threads and delayed callbacks keep a plain pointer to objects that may be gone by then. Band analysis also uses a format manager owned by the main window, from static threads. Fix: use owned thread pools that are stopped on exit, and `SafePointer` or `WeakReference` in callbacks.

### Efficiency

**H42. Loading a track does the same work several times.** [DeckGUI.cpp:1743-1779](src/ui/decks/DeckGUI.cpp#L1743-L1779), [WaveformDisplay.cpp](src/ui/waveforms/WaveformDisplay.cpp)
One load builds three thumbnails (overview, zoom and jog wheel), analyses the frequency bands, and may run BPM analysis as well. Each of these decodes the file separately. The waveform image, up to 32,000 px wide, is rebuilt on the UI thread every time the thumbnail grows, so the window stutters while the other deck plays. Fix: decode once, share one thumbnail, save the result, and draw only the visible part.

---

## Medium

### Audio and effects
- **M1.** Filter and EQ settings are not recalculated after a sample-rate change **[tested]**: going from 44.1 to 96 kHz made a 2 kHz tone 13 dB louder until the knob was moved. [DJAudioPlayer.cpp:271-299](src/core/audio/DJAudioPlayer.cpp#L271-L299)
- **M2.** EQ knobs cannot isolate bands **[tested]**: a full low cut also takes 9 dB off at 1 kHz, and a full mid cut takes 13 dB off at 10 kHz. Use crossover filters for clean kills. [DJAudioPlayer.cpp:291-299](src/core/audio/DJAudioPlayer.cpp#L291-L299)
- **M3.** Knob movements and the cue mute have no smoothing, so fast changes can crackle or click.
- **M4.** When the command queue is full, the *newest* command is dropped, not the oldest as the comment says. A lost stop or volume command is not reported. [AudioCommandFifo.h](src/core/effects/AudioCommandFifo.h)
- **M5.** A failed older load can mark a newer one as failed. The text "Load failed" is set, but its label is hidden at that moment. [AudioEngine.cpp:233-243](src/core/audio/AudioEngine.cpp#L233-L243), [DeckGUI.cpp:1859-1863](src/ui/decks/DeckGUI.cpp#L1859-L1863)
- **M6.** Loop changes are saved before the audio thread applies them, so the old state can be stored. [DeckGUI.cpp:1237-1246](src/ui/decks/DeckGUI.cpp#L1237-L1246)
- **M7.** The headphone buffer is reset from the UI thread while the audio threads use it. [DJAudioPlayer.cpp:140-151](src/core/audio/DJAudioPlayer.cpp#L140-L151)
- **M8.** Starting an echo clears about 1.5 MB in the audio callback, and resetting effect settings clears it from the UI thread at the same time.

### Data and robustness
- **M9.** Hot cues set before the saved ones have loaded overwrite them. [DeckGUI.cpp:1786-1828](src/ui/decks/DeckGUI.cpp#L1786-L1828)
- **M10.** Track-data jobs still waiting at exit are dropped, so your last cue change can be lost.
- **M11.** `AppSettings` reads and rewrites the whole file for every single value. Save once, slightly delayed. [AppSettings.cpp](src/core/data/AppSettings.cpp)
- **M12.** Audio device choices are saved only when you close settings with the X. Volume is saved only after a mouse drag, not after the scroll wheel. [SettingsPanel.cpp:80-133](src/ui/settings/SettingsPanel.cpp#L80-L133)
- **M13.** Changing a file's tags changes its hash, which separates it from its cues and grid.
- **M14.** Importing into a folder uses its position in the list. If folders change during the import, tracks land in the wrong one. [Library.cpp](src/core/data/Library.cpp)
- **M15.** The same file can be added several times.
- **M16.** Several `DeckGUI` members are never initialised (`prevPlayerPos`, `draggedIndex`, `flash`, `counter`, `volRMS`). [DeckGUI.h](src/ui/decks/DeckGUI.h)
- **M17.** File paths with umlauts or other special characters probably break tag reading on Windows. [BpmDetector.cpp:296](src/core/analysis/BpmDetector.cpp#L296)

### MIDI
- **M18.** The actions `Deck1_CueMon` and `Deck2_CueMon` were renamed without a conversion, so old mappings silently became "None". [MidiMappings.cpp](src/core/data/MidiMappings.cpp)
- **M19.** Values read from a mapping file are not range-checked. [MidiMappings.cpp:243](src/core/data/MidiMappings.cpp#L243)
- **M20.** Level meters are sent every 33 ms even when nothing changed, LEDs are not refreshed after a mapping edit, and hot cue jumps give no LED feedback.
- **M21.** MIDI devices are searched twice a second on the UI thread, which also clears status messages. [MidiMappingsPanel.cpp](src/ui/settings/MidiMappingsPanel.cpp)

### UI
- **M22.** No remaining time and no end-of-track warning. Tracks of one hour or longer show a wrong length. [Track.h](src/core/data/Track.h)
- **M23.** Dragging from the library to the queue does nothing: the function that looks up the dragged track (`resolveDragSource`) is never set. [DeckQueue.cpp:150-152](src/ui/decks/DeckQueue.cpp#L150-L152)
- **M24.** The overview waveform can stay uncoloured after band analysis, because its image is not marked for redrawing. [WaveformDisplay.h](src/ui/waveforms/WaveformDisplay.h)
- **M25.** Text is often 8 to 11 px and rows are 16 px high. Hard to read in a dark booth and hard to hit on a touchscreen.
- **M26.** Nine tabs show icons only (names appear on hover), and FX, hot cues and loops cannot be seen together. Add short labels, and let hot cues stay visible.
- **M27.** Effect settings cannot be typed or reset one by one, and values have two decimals regardless of unit. [FxParameterModal.cpp:69-101](src/ui/settings/FxParameterModal.cpp#L69-L101)

### Security and privacy
- **M28.** The app asks for the microphone but never records. Remove the CMake flag and the request. [CMakeLists.txt:91-92](CMakeLists.txt#L91-L92), [MainComponent.cpp:47-57](src/MainComponent.cpp#L47-L57)
- **M29.** The Android manifest asks for internet, video, images, Bluetooth and Wi-Fi multicast. A player needs audio files only. [AndroidManifest.xml:8-21](platforms/android/AndroidManifest.xml#L8-L21)
- **M30.** The track hash stored in the library file is used directly in a file name. A manipulated library could read or write outside the data folder. Accept only hex characters. [TrackDataCache.cpp:158-166](src/core/data/TrackDataCache.cpp#L158-L166)
- **M31.** No licence file was found. JUCE (AGPL or commercial) and a static TagLib (LGPL/MPL) both set conditions if you publish the app.

### Code base
- **M32.** No automated tests or CI. C1 is a typical case: one small test would have caught it.
- **M33.** Dead and duplicated code: the old library view (the cause of C2), a second outdated build file ([src/CMakeLists.txt](src/CMakeLists.txt)), the unused `BeatGridConfig`, a `DeckGUI.cpp` of about 3,000 lines with repeated tab code, and a 200-line MIDI switch with one case per deck. The README and Build.md are out of date in several places (effect count, pitch, crossfader curves, tempo range, version number).

---

## How well the features work together

Most problems between features have one of two causes: mouse, MIDI and keyboard use separate code paths, or the UI and the audio engine each keep their own copy of the state.

| Combination | Today | Should be |
|---|---|---|
| Loop + playback | Shown as active, does nothing (C1) | Exact loop |
| Loop + loading | Playhead lands at the loop end (H9) | Loop restored, playhead at start or first cue |
| Loop + sync | Halved or doubled by time, no realignment (H21) | Loops in whole beats, phase kept |
| Loop + quantize | IN and OUT up to 33 ms late (H22) | Exactly on the beat |
| Hot cue or beat jump + sync | Phase lost, still says SYNCED (H21) | Jump in beats, realign |
| Hot cue + BPM analysis | Saved cues can be erased (C6) | Independent of each other |
| Play + quantize | Mouse waits, MIDI starts at once (H22) | Same for both |
| Tempo + sync | Slider ends sync, MIDI does not (H26) | One rule for both |
| Analysis + loaded deck | Deck never gets the BPM (H19) | Live update, sync becomes available |
| FX + BPM | Tempo reaches the effects, but the division shown can be wrong (H15) | UI shows what the effect uses |
| FX change + FX on | Sound off, button on (H15) | New effect takes over |
| Load + volume fader | Jumps to full level (C3) | Fader always decides |
| CUE preview + headphones | Can go to the audience (H2, H3) | Always headphones only |
| Queue + auto-advance | Can skip tracks (H8) | One track at a time |
| EQ chain + MIDI | Link ignored (H26) | Both decks follow |
| Audio device + everything | Silence until restart (C4) | Playback continues |

**The one structural change that pays off most:** a single action layer, such as `perform(deck, action, value)`, used by mouse, MIDI and keyboard. Together with one transport state per deck it addresses H3, H10, H22, H26 and H32, and makes shortcuts almost free.

---

## Keyboard shortcuts

A proposed layout: left hand for deck 1, right hand for deck 2. It avoids Y and Z, which swap places between German and English keyboards. Make it editable, like the MIDI mappings.

| Action | Deck 1 | Deck 2 |
|---|---|---|
| Play / pause | `A` | `J` |
| CUE (hold to preview) | `S` | `K` |
| Sync | `D` | `L` |
| Headphones | `F` | `H` |
| Hot cues 1–6 (set if empty, otherwise jump) | `F1`–`F6` | `F7`–`F12` |
| Clear hot cue | `Shift` + F-key | `Shift` + F-key |
| Loop in / out / reloop / ×½ / ×2 | `1` `2` `3` `4` `5` | `6` `7` `8` `9` `0` |
| Beat jump back / forward | `Q` / `W` | `U` / `I` |
| Nudge slower / faster (while held) | `E` / `R` | `O` / `P` |
| Load selected track | `Ctrl`+`1` | `Ctrl`+`2` |

| Global action | Key |
|---|---|
| Open or close library | `Space` |
| Browse tracks | `↑` `↓` |
| Search | `Ctrl`+`F` |
| Crossfader left / right | `←` `→` |
| Remove selected track (asks first) | `Delete` |
| Close panel | `Esc` |
| Settings | `Ctrl`+`,` |
| Show all shortcuts | `Ctrl`+`/` |

Things to get right:
- Ignore shortcuts while typing in a text field.
- Ignore key repeat for play, sync and hot cues.
- React to key release for CUE and nudge, and end them if the window loses focus.
- Show the key in each button's tooltip.

## MIDI: missing actions

Present today: play, CUE, headphones, hot cue set and jump, volume, filter, EQ, tempo, jog, loop in/out/reloop, sync, master, Beat FX on and wet, crossfader.

Worth adding, most useful first:

1. Hot cue set-or-jump, and clear
2. Browse up/down and load to deck
3. Beat jump and nudge
4. Loop ½, ×2, clear, and auto-loop of 1, 2, 4 or 8 beats
5. Pad FX, Release FX, and Beat FX selection and division
6. Quantize on/off
7. Master and headphone volume, cue/master mix
8. A Shift layer, so one button can have two functions

---

## What is already good

- Most UI actions reach the audio thread through a lock-free queue.
- Effects are created before playback starts. In the tests, only Beat Filter allocated memory while running.
- Loading, hashing, BPM and band analysis do not block the UI, and a late load result cannot replace a newer one.
- Cues and grids are stored by file content, so they survive moving or renaming a file.
- MIDI has learn mode, import/export and LED output. Note-off handling is careful and well commented.
- The colours and shared UI constants give the app a consistent look.

## Smallest fixes

These take only a few lines each:

| Finding | Change |
|---|---|
| C1 | Put the removed loop check back as a first step (`git show 4a1dcb5`), then make it exact |
| C2 | Remove the `D` branch and return `false` |
| C3 | Delete line 1749 in `DeckGUI.cpp` |
| C4 | Delete `mixerSource.removeAllInputs()` |
| C5 | Delete `file.deleteFile()` and `file.create()` in the destructor; return `false` from `moreThanOneInstanceAllowed()` |
| H2 | Return early from `setCueDeck()` if the deck has not changed |
| H7 | Handle 0 by setting both decks to 1 |
| H8 | Skip auto-advance while a load is running |
| H23 | Reject BPM values outside 20 to 400 |
| H24 | Use ids 1 and 2 instead of 0 and 1 |
| H40 | Replace `origin/master` with fixed versions |

## Suggested order

1. **Make it safe to use:** C1 to C7, plus the small fixes above.
2. **Make live use reliable:** H1 to H4, H6, H10, H11, H34. Add tests for loops, device change, cue routing and saving.
3. **Build the shared action layer:** then keyboard shortcuts (H32) and the MIDI fixes (H25 to H31) on top of it.
4. **Make tempo trustworthy:** H17 to H22. Detecting the first beat comes first, because sync and quantize depend on it.
5. **Improve daily use:** library (H33, H38), waveforms (H35, H36, H42), CUE point (H37), tempo range and key lock (H39).
6. **Finish the effects:** hide the nine empty ones now, then fix H13 to H16.
7. **Clean up:** H5, H41 and the medium findings.
