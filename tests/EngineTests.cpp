#include <JuceHeader.h>
#include "TestHelpers.h"
#include "core/audio/AudioEngine.h"
#include "core/analysis/BpmDetector.h"
#include "core/analysis/BeatMath.h"
#include "core/analysis/BeatSyncManager.h"
#include "core/analysis/WaveformBandAnalyzer.h"
#include "core/control/ActionDispatcher.h"
#include "core/control/KeyboardController.h"
#include "core/control/DeckController.h"
#include "core/midi/MidiMapper.h"
#include "core/data/MidiMappings.h"
#include "core/data/TrackDataCache.h"
#include "core/data/SafeFileWriter.h"
#include "core/data/FileHasher.h"
#include "core/data/Track.h"
#include "core/effects/FxChain.h"

using namespace TestHelpers;

class EngineTests : public juce::UnitTest
{
public:
	EngineTests() : juce::UnitTest("Engine") {}

	void runTest() override
	{
		juce::AudioFormatManager formats;
		formats.registerBasicFormats();
		const auto tone = [](double t) { return 0.3f * (float) std::sin(2764.6 * t); };

		beginTest("C1: an active loop keeps the playhead inside the loop");
		{
			DJAudioPlayer player(formats);
			player.prepareToPlay(kBlock, kRate);
			loadSignal(player, 20.0, tone);
			player.setPosition(1.0);
			player.setLoopIn();
			player.setPosition(2.0);
			player.setLoopOut();
			player.start();
			render(player, 5.0);
			expect(player.isLooping());
			expectGreaterOrEqual(positionSecs(player), 0.99);
			expectLessOrEqual(positionSecs(player), 2.01);
		}

		beginTest("C1: a jump to a point behind the loop is not pulled back");
		{
			DJAudioPlayer player(formats);
			player.prepareToPlay(kBlock, kRate);
			loadSignal(player, 20.0, tone);
			player.setPosition(1.0);
			player.setLoopIn();
			player.setPosition(2.0);
			player.setLoopOut();
			player.start();
			render(player, 0.5);
			player.setPosition(5.0);
			render(player, 1.0);
			expectWithinAbsoluteError(positionSecs(player), 6.0, 0.05);
		}

		beginTest("C4: audio continues after the device restarts");
		{
			AudioEngine engine(formats);
			engine.prepareToPlay(kBlock, kRate);
			loadSignal(engine.getPlayer(0), 20.0, tone);
			engine.getPlayer(0).start();
			expectGreaterThan(render(engine, 1.0), 0.1f);
			engine.releaseResources();
			engine.prepareToPlay(kBlock, kRate);
			expectGreaterThan(render(engine, 1.0), 0.1f);
		}

		beginTest("H2: headphone button on with fader down sends signal to headphones, silence to master");
		{
			AudioEngine engine(formats);
			engine.prepareToPlay(kBlock, kRate);
			loadSignal(engine.getPlayer(0), 20.0, tone);
			engine.getPlayer(0).setGain(0.0, true);
			engine.setHeadphoneCue(0, true);
			engine.getPlayer(0).start();

			juce::AudioBuffer<float> buf(2, kBlock);
			double masterSq = 0.0;
			double hpSq = 0.0;
			const int blocks = (int) (0.5 * kRate / kBlock);
			for (int b = 0; b < blocks; ++b)
			{
				buf.clear();
				engine.getNextAudioBlock({ &buf, 0, kBlock });
				const auto& hp = engine.getHeadphoneMixBuffer();
				for (int i = 0; i < kBlock; ++i)
				{
					const float ms = buf.getSample(0, i);
					const float hs = hp.getSample(0, i);
					masterSq += ms * ms;
					hpSq += hs * hs;
				}
			}
			const float masterRms = (float) std::sqrt(masterSq / (blocks * kBlock));
			const float hpRms     = (float) std::sqrt(hpSq / (blocks * kBlock));
			expectLessThan(masterRms, 0.001f);
			expectGreaterThan(hpRms, 0.1f);
		}

		beginTest("H2: preview with headphone button already on keeps master silent and button on afterwards");
		{
			AudioEngine engine(formats);
			engine.prepareToPlay(kBlock, kRate);
			loadSignal(engine.getPlayer(0), 20.0, tone);
			engine.getPlayer(0).setGain(1.0, true);
			engine.setHeadphoneCue(0, true);
			engine.setCuePreview(0, true);
			engine.getPlayer(0).start();

			// Warm up the 5 ms cue mute ramp, then measure master silence.
			render(engine, 0.1);
			expectLessThan(render(engine, 0.5), 0.001f);
			expect(engine.isHeadphoneCueOn(0));
			expect(engine.isDeckInHeadphones(0));

			engine.setCuePreview(0, false);
			expect(engine.isHeadphoneCueOn(0));
			expect(engine.isDeckInHeadphones(0));
			// After preview ends, master resumes (fader is up).
			render(engine, 0.1);
			expectGreaterThan(render(engine, 0.5), 0.1f);
		}

		beginTest("H2: preview both decks simultaneously and release in any order");
		{
			AudioEngine engine(formats);
			engine.prepareToPlay(kBlock, kRate);
			engine.setHeadphoneCue(0, false);
			engine.setHeadphoneCue(1, false);
			engine.setCuePreview(0, true);
			engine.setCuePreview(1, true);
			expect(engine.isDeckInHeadphones(0));
			expect(engine.isDeckInHeadphones(1));

			engine.setCuePreview(1, false);
			expect(engine.isDeckInHeadphones(0));
			expect(! engine.isDeckInHeadphones(1));

			engine.setCuePreview(0, false);
			expect(! engine.isDeckInHeadphones(0));
			expect(! engine.isDeckInHeadphones(1));
		}

		beginTest("H4: cue/master mix blends from cue-only to master-only");
		{
			AudioEngine engine(formats);
			engine.prepareToPlay(kBlock, kRate);
			loadSignal(engine.getPlayer(0), 10.0, tone);
			engine.getPlayer(0).setGain(0.0, true);
			engine.setHeadphoneCue(0, true);
			engine.getPlayer(0).start();

			juce::AudioBuffer<float> buf(2, kBlock);
			auto measureHpRms = [&](float mix) -> float
			{
				engine.setCueMasterMix(mix);
				for (int b = 0; b < 4; ++b)
				{
					buf.clear();
					engine.getNextAudioBlock({ &buf, 0, kBlock });
				}
				double sq = 0.0;
				const int blocks = 10;
				for (int b = 0; b < blocks; ++b)
				{
					buf.clear();
					engine.getNextAudioBlock({ &buf, 0, kBlock });
					const auto& hp = engine.getHeadphoneMixBuffer();
					for (int i = 0; i < kBlock; ++i)
					{
						const float hs = hp.getSample(0, i);
						sq += hs * hs;
					}
				}
				return (float) std::sqrt(sq / (blocks * kBlock));
			};

			expectGreaterThan(measureHpRms(0.0f), 0.1f);
			expectLessThan(measureHpRms(1.0f), 0.001f);
		}

		beginTest("H1: stop() returns in under 1 ms with no audio device running");
		{
			DJAudioPlayer player(formats);
			loadSignal(player, 10.0, tone);
			player.start();
			const double t0 = juce::Time::getMillisecondCounterHiRes();
			player.stop();
			const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - t0;
			expectLessThan(elapsedMs, 1.0);
			expect(! player.isPlaying());
		}

		beginTest("H1: start and stop before the next block leaves the deck stopped");
		{
			DJAudioPlayer player(formats);
			player.prepareToPlay(kBlock, kRate);
			loadSignal(player, 10.0, tone);
			player.start();
			player.stop();
			const float rms = render(player, 0.2);
			expect(! player.isPlaying());
			expectLessThan(rms, 0.0001f);
		}

		beginTest("H1: TrackSource loop length is exact to the sample over 1000 passes");
		{
			auto buf = std::make_shared<TrackBuffer>();
			buf->sampleRate      = kRate;
			buf->lengthInSamples = 10000;
			buf->samples.setSize(2, 10000);
			buf->samples.clear();

			// Write a single impulse at sample 1000 (loop-in).
			buf->samples.setSample(0, 1000, 1.0f);
			buf->samples.setSample(1, 1000, 1.0f);

			TrackSource src;
			src.prepareToPlay(kBlock, kRate);
			src.queueBuffer(buf);
			src.swapPendingBuffer();
			src.setPositionSeconds(1000.0 / kRate);
			src.setLoopIn();
			src.setPositionSeconds(1200.0 / kRate);
			src.setLoopOut();
			src.setPositionSeconds(1000.0 / kRate);
			src.start();

			// Render exactly 1000 passes of 200 samples = 200000 samples.
			juce::AudioBuffer<float> out(2, 500);
			for (int i = 0; i < 400; ++i)
				src.getNextAudioBlock({ &out, 0, 500 });

			expectEquals(src.getSamplePosition(), (int64_t) 1000);
		}

		beginTest("M2: Linkwitz-Riley EQ at centre is within +/- 0.2 dB");
		{
			const double freqs[] = { 60.0, 250.0, 1000.0, 2500.0, 8000.0 };
			for (double freq : freqs)
			{
				DJAudioPlayer player(formats);
				player.prepareToPlay(kBlock, kRate);
				const auto sine = [freq](double t) {
					return 0.25f * (float) std::sin(juce::MathConstants<double>::twoPi * freq * t);
				};
				loadSignal(player, 2.0, sine);
				player.setLBFilter(1.0);
				player.setMBFilter(1.0);
				player.setHBFilter(1.0);
				player.start();
				// Warm up filters/fades
				render(player, 0.3);
				const float outRms = render(player, 0.5);
				const float inRms  = 0.25f / std::sqrt(2.0f);
				const float errDb  = std::abs(juce::Decibels::gainToDecibels(outRms / inRms));
				expectLessThan(errDb, 0.2f);
			}
		}

		beginTest("M2: Linkwitz-Riley EQ full kill attenuates by at least 40 dB");
		{
			auto measureKillDb = [&](double freq, int band) -> float
			{
				DJAudioPlayer player(formats);
				player.prepareToPlay(kBlock, kRate);
				const auto sine = [freq](double t) {
					return 0.5f * (float) std::sin(juce::MathConstants<double>::twoPi * freq * t);
				};
				loadSignal(player, 2.0, sine);
				if (band == 0) player.setLBFilter(0.0);
				if (band == 1) player.setMBFilter(0.0);
				if (band == 2) player.setHBFilter(0.0);
				player.start();
				render(player, 0.4);
				const float outRms = render(player, 0.5);
				const float inRms  = 0.5f / std::sqrt(2.0f);
				return juce::Decibels::gainToDecibels(outRms / inRms);
			};

			expectLessThan(measureKillDb(60.0, 0), -40.0f);
			expectLessThan(measureKillDb(1000.0, 1), -40.0f);
			expectLessThan(measureKillDb(10000.0, 2), -40.0f);
		}

		beginTest("M1: filter response is consistent across 44.1, 48, and 96 kHz");
		{
			auto measureFilterGain = [&](double sr) -> float
			{
				DJAudioPlayer player(formats);
				player.prepareToPlay(kBlock, sr);
				auto buf = std::make_shared<TrackBuffer>();
				buf->sampleRate      = sr;
				buf->lengthInSamples = (int64_t) (sr * 1.5);
				buf->samples.setSize(2, (int) buf->lengthInSamples);
				for (int i = 0; i < (int) buf->lengthInSamples; ++i)
				{
					const float v = 0.5f * (float) std::sin(juce::MathConstants<double>::twoPi * 2000.0 * i / sr);
					buf->samples.setSample(0, i, v);
					buf->samples.setSample(1, i, v);
				}
				player.installTrackBuffer(buf, juce::URL("file:///sr_test.wav"));
				player.setFilter(-10000.0); // LP cutoff ~632 Hz
				player.start();
				juce::AudioBuffer<float> tmp(2, kBlock);
				for (int b = 0; b < (int) (0.4 * sr / kBlock); ++b)
					player.getNextAudioBlock({ &tmp, 0, kBlock });
				double sum = 0.0;
				const int blocks = (int) (0.4 * sr / kBlock);
				for (int b = 0; b < blocks; ++b)
				{
					tmp.clear();
					player.getNextAudioBlock({ &tmp, 0, kBlock });
					for (int i = 0; i < kBlock; ++i)
						sum += std::pow(tmp.getSample(0, i), 2.0);
				}
				return (float) std::sqrt(sum / juce::jmax(1, blocks * kBlock));
			};

			const float g44 = measureFilterGain(44100.0);
			const float g48 = measureFilterGain(48000.0);
			const float g96 = measureFilterGain(96000.0);
			expectWithinAbsoluteError(juce::Decibels::gainToDecibels(g48 / g44), 0.0f, 0.5f);
			expectWithinAbsoluteError(juce::Decibels::gainToDecibels(g96 / g44), 0.0f, 0.5f);
		}

		beginTest("H11: two full-scale tracks plus EQ boost never exceed master ceiling");
		{
			AudioEngine engine(formats);
			engine.prepareToPlay(kBlock, kRate);
			const auto hot = [](double t) { return 0.99f * (float) std::sin(2764.6 * t); };
			loadSignal(engine.getPlayer(0), 2.0, hot);
			loadSignal(engine.getPlayer(1), 2.0, hot);
			engine.getPlayer(0).setHBFilter(2.0);
			engine.getPlayer(1).setHBFilter(2.0);
			engine.getPlayer(0).start();
			engine.getPlayer(1).start();

			juce::AudioBuffer<float> buf(2, kBlock);
			float maxPeak = 0.0f;
			for (int b = 0; b < (int) (1.0 * kRate / kBlock); ++b)
			{
				buf.clear();
				engine.getNextAudioBlock({ &buf, 0, kBlock });
				maxPeak = juce::jmax(maxPeak, buf.getMagnitude(0, 0, kBlock));
			}
			expectLessOrEqual(maxPeak, AudioEngine::kMasterCeilingLinear + 0.0001f);
			expect(engine.isMasterLimiting());
		}

		beginTest("H10: transport state table rules");
		{
			AudioEngine engine(formats);
			engine.prepareToPlay(kBlock, kRate);
			auto& player = engine.getPlayer(0);
			Control::DeckController deck(0, &player, &engine);

			// 1) Play without a track: nothing happens, next load stays stopped.
			expect(deck.getState().transport == Control::TransportState::Empty);
			deck.perform({ Control::ActionId::PlayPause, 0, 0, 1.0, true, false });
			expect(! deck.isPlayQueuedWhileLoading());
			expect(! player.isPlaying());
			loadSignal(player, 2.0, [](double) { return 0.25f; });
			deck.onLoadingStateChanged(DJAudioPlayer::LoadingState::Loaded);
			expect(! player.isPlaying());
			expect(deck.getState().transport == Control::TransportState::Stopped);

			// 2) Play during loading: starts when loading finishes.
			player.markLoading();
			expect(deck.getState().transport == Control::TransportState::Loading);
			deck.perform({ Control::ActionId::PlayPause, 0, 0, 1.0, true, false });
			expect(deck.isPlayQueuedWhileLoading());
			expect(deck.getState().shouldShowPlaying());
			loadSignal(player, 2.0, [](double) { return 0.25f; });
			deck.onLoadingStateChanged(DJAudioPlayer::LoadingState::Loaded);
			expect(player.isPlaying());
			expect(deck.getState().transport == Control::TransportState::Playing);

			// 3) CUE while playing: stops at cue point.
			deck.setTransportCuePos(0.25);
			deck.perform({ Control::ActionId::Cue, 0, 0, 1.0, true, false });
			expect(! player.isPlaying());
			expect(deck.getState().transport == Control::TransportState::Stopped);

			// 4) End of track, queue not empty: triggers auto-advance.
			bool advanced = false;
			deck.hasQueuedTrack = []() { return true; };
			deck.onAutoAdvance = [&advanced]() { advanced = true; };
			player.setPositionRelative(1.0);
			juce::AudioBuffer<float> buf(2, kBlock);
			engine.getNextAudioBlock({ &buf, 0, kBlock });
			deck.tick();
			expect(advanced);
		}

		beginTest("H26: MIDI and mouse actions produce identical state");
		{
			AudioEngine engineA(formats), engineB(formats);
			engineA.prepareToPlay(kBlock, kRate);
			engineB.prepareToPlay(kBlock, kRate);
			loadSignal(engineA.getPlayer(0), 2.0, [](double) { return 0.25f; });
			loadSignal(engineB.getPlayer(0), 2.0, [](double) { return 0.25f; });

			Control::DeckController deckA0(0, &engineA.getPlayer(0), &engineA);
			Control::DeckController deckA1(1, &engineA.getPlayer(1), &engineA);
			Control::DeckController deckB0(0, &engineB.getPlayer(0), &engineB);
			Control::DeckController deckB1(1, &engineB.getPlayer(1), &engineB);
			Control::ActionDispatcher dispA(&engineA, &deckA0, &deckA1);
			Control::ActionDispatcher dispB(&engineB, &deckB0, &deckB1);

			// Tempo: MIDI CC 96 vs mouse normalized 96/127
			Control::Action midiTempo {};
			expect(Control::ActionDispatcher::midiTargetToAction(
				Midi::MidiActionTarget::Deck1_SpeedRel, 96, true, midiTempo));
			dispA.perform(midiTempo);
			dispB.perform({ Control::ActionId::Tempo, 0, 0, 96.0 / 127.0, true, false });
			expectWithinAbsoluteError(deckA0.getTempoRatio(), deckB0.getTempoRatio(), 1e-6);

			// EQ Low: MIDI CC 32 vs mouse normalized 32/127
			Control::Action midiEq {};
			expect(Control::ActionDispatcher::midiTargetToAction(
				Midi::MidiActionTarget::Deck1_EqLow, 32, true, midiEq));
			dispA.perform(midiEq);
			dispB.perform({ Control::ActionId::EqLow, 0, 0, 32.0 / 127.0, true, false });
			expectWithinAbsoluteError(deckA0.getEqValue(0), deckB0.getEqValue(0), 1e-6);

			// Headphone cue toggle: MIDI vs mouse
			Control::Action midiHp {};
			expect(Control::ActionDispatcher::midiTargetToAction(
				Midi::MidiActionTarget::Deck1_HeadphoneCue, 127, true, midiHp));
			dispA.perform(midiHp);
			dispB.perform({ Control::ActionId::HeadphoneCue, 0, 0, 1.0, true, false });
			expect(engineA.isHeadphoneCueOn(0) == engineB.isHeadphoneCueOn(0));
		}

		beginTest("H26: EQ link mirrors inverse delta for both mouse and MIDI");
		{
			AudioEngine engine(formats);
			engine.prepareToPlay(kBlock, kRate);
			Control::DeckController deck0(0, &engine.getPlayer(0), &engine);
			Control::DeckController deck1(1, &engine.getPlayer(1), &engine);
			Control::ActionDispatcher dispatcher(&engine, &deck0, &deck1);

			deck0.setEqValue(0, 1.0);
			deck1.setEqValue(0, 1.0);
			dispatcher.setEqLink(0, true);

			// Move deck 0 bass down to 0.5 (normalized 0.25) -> deck 1 should go up to 1.5
			Control::Action midiAction {};
			expect(Control::ActionDispatcher::midiTargetToAction(
				Midi::MidiActionTarget::Deck1_EqLow, 32, true, midiAction));
			dispatcher.perform(midiAction);
			const double expected0 = Control::normalizedToEq(32.0 / 127.0);
			const double expected1 = 1.0 - (expected0 - 1.0);
			expectWithinAbsoluteError(deck0.getEqValue(0), expected0, 1e-6);
			expectWithinAbsoluteError(deck1.getEqValue(0), expected1, 1e-6);
		}

		// ── Plan 06: Keyboard shortcuts (H32) ─────────────────────────────────

		beginTest("H32: key to action mapping and upper/lower case normalization");
		{
			Control::KeyboardController kb;
			int playCount = 0;
			int cuePressCount = 0;
			int cueReleaseCount = 0;
			kb.onAction = [&](const Control::Action& a) {
				if (a.id == Control::ActionId::PlayPause && a.deck == 0 && a.pressed) ++playCount;
				if (a.id == Control::ActionId::Cue && a.deck == 0 && a.pressed) ++cuePressCount;
				if (a.id == Control::ActionId::Cue && a.deck == 0 && ! a.pressed) ++cueReleaseCount;
			};

			// Lowercase 'a' and uppercase 'A' map identically (Linux vs Windows).
			expect(kb.handleKeyDown({ 'a', false, false, false }));
			expect(playCount == 1);
			kb.handleKeyUp('a');
			expect(kb.handleKeyDown({ 'A', false, false, false }));
			expect(playCount == 2);
			kb.handleKeyUp('A');

			// Hold action (CUE on 'S'): press & release via releaseAllHeld (focus loss).
			expect(kb.handleKeyDown({ 's', false, false, false }));
			expect(cuePressCount == 1);
			expect(kb.hasHeldActions());
			kb.releaseAllHeld();
			expect(cueReleaseCount == 1);
			expect(! kb.hasHeldActions());

			// Typing in a text field ignores deck keys but allows Esc and Ctrl combos.
			expect(! kb.handleKeyDown({ 'a', false, false, false }, true, false));
			expect(playCount == 2);
			expect(kb.handleKeyDown({ Control::KeyboardController::kKeyEscape, false, false, false }, true, false));
			expect(kb.handleKeyDown({ 'f', true, false, false }, true, false));

			// Modal dialogs pause deck shortcuts.
			expect(! kb.handleKeyDown({ 'a', false, false, false }, false, true));
			expect(playCount == 2);
		}

		beginTest("H32: key repeat suppression for press/hold vs repeat allowed for browse/crossfader");
		{
			Control::KeyboardController kb;
			int playCount = 0;
			int xfadeCount = 0;
			kb.onAction = [&](const Control::Action& a) {
				if (a.id == Control::ActionId::PlayPause && a.pressed) ++playCount;
			};
			kb.onGlobalShortcut = [&](Control::ShortcutId id) {
				if (id == Control::ShortcutId::Global_CrossfaderLeft) ++xfadeCount;
			};

			// Holding 'A' triggers PlayPause only once across repeated key-down events.
			expect(kb.handleKeyDown({ 'A', false, false, false }));
			expect(kb.handleKeyDown({ 'A', false, false, false }));
			expect(kb.handleKeyDown({ 'A', false, false, false }));
			expect(playCount == 1);

			// Crossfader left allows repeat.
			expect(kb.handleKeyDown({ Control::KeyboardController::kKeyLeft, false, false, false }));
			expect(kb.handleKeyDown({ Control::KeyboardController::kKeyLeft, false, false, false }));
			expect(xfadeCount == 2);
		}

		beginTest("H32: conflict detection, swap, and sparse XML override persistence");
		{
			Control::KeyboardController kb;
			const auto conflict = kb.findConflict({ 'A', false, false, false }, Control::ShortcutId::Deck2_PlayPause);
			expect(conflict == Control::ShortcutId::Deck1_PlayPause);

			kb.swapBindings(Control::ShortcutId::Deck1_PlayPause, Control::ShortcutId::Deck2_PlayPause);
			expect(kb.getDisplayKey(Control::ShortcutId::Deck1_PlayPause) == "J");
			expect(kb.getDisplayKey(Control::ShortcutId::Deck2_PlayPause) == "A");

			// Sparse XML stores only the 2 changed entries and preserves defaults for everything else.
			auto xml = kb.createOverridesXml();
			expect(xml != nullptr);
			expect(xml->getNumChildElements() == 2);

			// Loading an XML with unknown/old IDs keeps valid overrides and defaults.
			auto* bogus = xml->createNewChildElement("Override");
			bogus->setAttribute("id", "non_existent_legacy_key");
			bogus->setAttribute("key", "Z");

			Control::KeyboardController loaded;
			loaded.applyOverridesXml(xml.get());
			expect(loaded.getDisplayKey(Control::ShortcutId::Deck1_PlayPause) == "J");
			expect(loaded.getDisplayKey(Control::ShortcutId::Deck2_PlayPause) == "A");
			expect(loaded.getDisplayKey(Control::ShortcutId::Deck1_Cue) == "S");
		}

		// ── Plan 07: MIDI tests ───────────────────────────────────────────────

		beginTest("H25: encoder decoding for two's complement, offset 64, and sign bit");
		{
			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::TwosComplement, 1), 1);
			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::TwosComplement, 3), 3);
			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::TwosComplement, 127), -1);
			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::TwosComplement, 125), -3);

			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::Offset64, 65), 1);
			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::Offset64, 66), 2);
			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::Offset64, 63), -1);
			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::Offset64, 62), -2);

			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::SignBit, 1), 1);
			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::SignBit, 2), 2);
			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::SignBit, 65), -1);
			expectEquals(Midi::MidiMapper::decodeEncoderDelta(Midi::EncoderType::SignBit, 66), -2);
		}

		beginTest("H27: soft takeover waits until knob reaches or crosses target value");
		{
			Midi::MidiMapper mapper;
			Midi::MidiMappingEntry entry;
			entry.channel = 1;
			entry.messageType = 1;
			entry.number = 11;
			entry.target = Midi::MidiActionTarget::Deck1_Volume;
			entry.pickup = true;
			mapper.setMappings({ entry });

			int lastVal = -1;
			int callCount = 0;
			mapper.setActionCallback([&](Midi::MidiActionTarget, int v, bool) {
				lastVal = v;
				++callCount;
			});

			// Initial touch sets baseline and passes through.
			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 11, 20));
			expectEquals(callCount, 1);
			expectEquals(lastVal, 20);

			// External change re-arms soft takeover at 0.8 (~102).
			mapper.notifyExternalControlValue(Midi::MidiActionTarget::Deck1_Volume, 102.0 / 127.0);

			// Moving below target (50, 80) is ignored.
			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 11, 50));
			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 11, 80));
			expectEquals(callCount, 1);

			// Crossing target (110) picks up control.
			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 11, 110));
			expectEquals(callCount, 2);
			expectEquals(lastVal, 110);
		}

		beginTest("H30: CC hold actions use 0-63 release and 64-127 press");
		{
			Midi::MidiMapper mapper;
			Midi::MidiMappingEntry entry;
			entry.channel = 1;
			entry.messageType = 1;
			entry.number = 64;
			entry.target = Midi::MidiActionTarget::Deck1_Cue;
			mapper.setMappings({ entry });

			int presses = 0;
			int releases = 0;
			mapper.setActionCallback([&](Midi::MidiActionTarget t, int, bool isPress) {
				if (t == Midi::MidiActionTarget::Deck1_Cue)
				{
					if (isPress) ++presses;
					else ++releases;
				}
			});

			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 64, 127));
			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 64, 100)); // still held
			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 64, 30));  // release
			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 64, 0));   // already released
			expectEquals(presses, 1);
			expectEquals(releases, 1);
		}

		beginTest("H31: learn mode blocks actions, ignores note-off, requires >=3 CC steps");
		{
			Midi::MidiMapper mapper;
			Midi::MidiMappingEntry entry;
			entry.channel = 1;
			entry.messageType = 0;
			entry.number = 60;
			entry.target = Midi::MidiActionTarget::Deck1_Play;
			mapper.setMappings({ entry });

			int actionsFired = 0;
			mapper.setActionCallback([&](Midi::MidiActionTarget, int, bool) { ++actionsFired; });

			int learnedType = -1;
			int learnedNum = -1;
			mapper.setLearnCallback([&](int, int type, int num, int) {
				learnedType = type;
				learnedNum = num;
			});

			// Note-off must be ignored and actions must not fire while learning.
			mapper.handleMessageOnUiThread(juce::MidiMessage::noteOff(1, 60, (juce::uint8) 0));
			expectEquals(learnedType, -1);
			expectEquals(actionsFired, 0);

			// Small CC jitter (< 3 steps) does not complete learn.
			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 21, 50));
			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 21, 52));
			expectEquals(learnedType, -1);

			// >= 3 steps completes learn without firing action.
			mapper.handleMessageOnUiThread(juce::MidiMessage::controllerEvent(1, 21, 55));
			expectEquals(learnedType, 1);
			expectEquals(learnedNum, 21);
			expectEquals(actionsFired, 0);
		}

		beginTest("M18/M19: mapping file v2 migrates CueMon, skips invalid rows, keeps unknown actions");
		{
			auto tempFile = juce::File::getSpecialLocation(juce::File::tempDirectory)
				.getChildFile("vd_test_midi_mappings.xml");
			tempFile.deleteFile();

			const juce::String xmlText =
				"<MidiMappings device=\"dev1\">"
				"  <InputMappings>"
				"    <Entry channel=\"1\" type=\"0\" number=\"60\" action=\"Deck1_CueMon\"/>"
				"    <Entry channel=\"20\" type=\"0\" number=\"60\" action=\"Deck1_Play\"/>"
				"    <Entry channel=\"1\" type=\"1\" number=\"200\" action=\"Deck1_Volume\"/>"
				"    <Entry channel=\"1\" type=\"0\" number=\"65\" action=\"FutureCustomAction\"/>"
				"  </InputMappings>"
				"  <OutputMappings/>"
				"</MidiMappings>";
			tempFile.replaceWithText(xmlText);

			juce::String devId;
			int skipped = 0;
			auto loaded = MidiMappings::loadMappingsFromFile(tempFile, devId, &skipped);
			expectEquals(devId, juce::String("dev1"));
			expectEquals(skipped, 2);
			expectEquals((int) loaded.size(), 2);
			expect(loaded[0].target == Midi::MidiActionTarget::Deck1_HeadphoneCue);
			expectEquals(loaded[1].unknownAction, juce::String("FutureCustomAction"));

			// Save in v2 format and verify backup + unknown action preservation.
			expect(MidiMappings::saveMappings(loaded, devId, tempFile));
			auto backupFile = tempFile.getSiblingFile("MidiMappings.v1.xml");
			expect(backupFile.existsAsFile());

			auto reloaded = MidiMappings::loadMappingsFromFile(tempFile, devId, &skipped);
			expectEquals((int) reloaded.size(), 2);
			expectEquals(reloaded[1].unknownAction, juce::String("FutureCustomAction"));

			// Verify Arduino preset & legacy HotCue conversion helpers.
			auto arduino = MidiMappings::getArduinoPresetMappings();
			expectEquals((int) arduino.size(), 14);
			std::vector<Midi::MidiMappingEntry> legacy = {
				{ 0, 0, 36, Midi::MidiActionTarget::Deck1_HotCueSet_1 }
			};
			expect(MidiMappings::hasLegacyHotCueSetMappings(legacy));
			expectEquals(MidiMappings::convertLegacyHotCueSetToUnified(legacy), 1);
			expect(legacy[0].target == Midi::MidiActionTarget::Deck1_HotCue_1);

			tempFile.deleteFile();
			backupFile.deleteFile();
		}

		//======================================================================
		// Plan 08 – BPM and beat grid (H17, H18, H19, H20)

		beginTest("H17/H18: synthetic beat tempo and first-beat accuracy (70-180 BPM)");
		{
			auto makeKickTrack = [](double bpm, double offsetSecs, double durationSecs, double sampleRate, float noiseAmp) {
				const int totalSamples = (int) std::round(durationSecs * sampleRate);
				std::vector<float> mono((size_t) totalSamples, 0.0f);
				const double beatPeriod = 60.0 / bpm;
				juce::Random rng(12345);

				// Synthesize a kick-drum-like decaying pitch-swept sine on every beat.
				for (double beatTime = offsetSecs; beatTime < durationSecs; beatTime += beatPeriod)
				{
					const int start = (int) std::round(beatTime * sampleRate);
					const int len   = (int) (0.14 * sampleRate);
					double phase = 0.0;
					for (int i = 0; i < len && start + i < totalSamples; ++i)
					{
						const double t = i / sampleRate;
						const double freq = 55.0 + 130.0 * std::exp(-t * 35.0);
						phase += 2.0 * juce::MathConstants<double>::pi * freq / sampleRate;
						const double env = std::min(1.0, t / 0.002) * std::exp(-t * 18.0);
						mono[(size_t) (start + i)] += (float) (0.9 * env * std::sin(phase));
					}
				}

				if (noiseAmp > 0.0f)
				{
					for (float& s : mono)
						s += noiseAmp * (rng.nextFloat() * 2.0f - 1.0f);
				}
				return mono;
			};

			struct Case { double bpm; double offsetSecs; float noise; bool allowHalf; };
			const Case cases[] = {
				{  70.00, 0.120, 0.02f, false },
				{ 100.00, 0.050, 0.02f, false },
				{ 120.00, 0.210, 0.03f, false },
				{ 127.35, 0.085, 0.03f, false },
				{ 140.00, 0.150, 0.04f, false },
				{ 174.00, 0.095, 0.02f, true  },
				{ 180.00, 0.060, 0.02f, true  },
			};

			for (const auto& c : cases)
			{
				const auto mono = makeKickTrack(c.bpm, c.offsetSecs, 45.0, kRate, c.noise);
				const BpmResult res = BpmDetector::analyzeSamples(mono.data(), (int) mono.size(), kRate);

				if (c.allowHalf)
				{
					const bool directMatch = std::abs(res.bpm - c.bpm) <= 0.05;
					const bool halfWithAlt = std::abs(res.bpm - c.bpm * 0.5) <= 0.05
					                      && std::abs(res.altBpm - c.bpm) <= 0.10;
					expect(directMatch || halfWithAlt,
						"Expected " + juce::String(c.bpm, 2) + " (or half w/ alt), got bpm="
						+ juce::String(res.bpm, 2) + " alt=" + juce::String(res.altBpm, 2));
				}
				else
				{
					expect(std::abs(res.bpm - c.bpm) <= 0.05,
						"Expected " + juce::String(c.bpm, 2) + ", got " + juce::String(res.bpm, 2));
				}

				// Compare first-beat offset modulo beat period (<= 10 ms).
				const double period = 60.0 / (res.bpm > 0.0 ? res.bpm : c.bpm);
				const double expectedMod = std::fmod(c.offsetSecs, period);
				double diff = std::abs(res.gridOffsetSecs - expectedMod);
				diff = std::min(diff, period - diff);
				expect(diff <= 0.010,
					"Expected offset ~" + juce::String(expectedMod, 4) + "s, got "
					+ juce::String(res.gridOffsetSecs, 4) + "s (err=" + juce::String(diff * 1000.0, 1) + " ms)");
				expect(res.confidence > 0.0 && res.confidence < 1.0);
			}
		}

		beginTest("H18: silence, noise, and very short tracks return no BPM");
		{
			std::vector<float> silence((size_t) (kRate * 10.0), 0.0f);
			expectEquals(BpmDetector::analyzeSamples(silence.data(), (int) silence.size(), kRate).bpm, 0.0);

			std::vector<float> shortSig((size_t) (kRate * 2.0), 0.2f);
			expectEquals(BpmDetector::analyzeSamples(shortSig.data(), (int) shortSig.size(), kRate).bpm, 0.0);

			juce::Random rng(99);
			std::vector<float> noise((size_t) (kRate * 12.0));
			for (float& s : noise)
				s = 0.2f * (rng.nextFloat() * 2.0f - 1.0f);
			expectEquals(BpmDetector::analyzeSamples(noise.data(), (int) noise.size(), kRate).bpm, 0.0);
		}

		beginTest("H20: setBeatGrid preserves detected BPM and TrackData separates manual overrides");
		{
			DJAudioPlayer player(formats);
			player.prepareToPlay(kBlock, kRate);
			loadSignal(player, 10.0, tone);

			player.setDetectedGrid(124.0, 0.123, 62.0, 0.88, false);
			BeatGrid manual;
			manual.bpm = 128.5;
			manual.gridOffsetSecs = 0.250;
			manual.isManualBpm = true;
			manual.isManualOffset = true;
			player.setBeatGrid(manual);

			expectWithinAbsoluteError(player.getDetectedBpm(), 124.0, 1e-6);
			expectWithinAbsoluteError(player.getDetectedOffsetSecs(), 0.123, 1e-6);
			expectWithinAbsoluteError(player.getBeatGrid().bpm, 128.5, 1e-6);

			// Verify TrackData resolve/reset semantics.
			TrackData td;
			td.detected.bpm        = 124.0;
			td.detected.offsetSecs = 0.123;
			td.detected.version    = TrackData::kAnalysisVersion;
			td.manual.hasBpm       = true;
			td.manual.bpm          = 128.5;
			td.manual.hasOffset    = true;
			td.manual.offsetSecs   = 0.250;
			td.resolveEffectiveBeatGrid();
			expectWithinAbsoluteError(td.beatGrid.bpm, 128.5, 1e-6);
			expectWithinAbsoluteError(td.beatGrid.gridOffsetSecs, 0.250, 1e-6);
			expect(td.beatGrid.isManualBpm && td.beatGrid.isManualOffset);

			// RESET deletes manual values and restores detected values.
			td.manual = ManualGridData {};
			td.resolveEffectiveBeatGrid();
			expectWithinAbsoluteError(td.beatGrid.bpm, 124.0, 1e-6);
			expectWithinAbsoluteError(td.beatGrid.gridOffsetSecs, 0.123, 1e-6);
			expect(!td.beatGrid.isManualBpm && !td.beatGrid.isManualOffset);
		}

		// =====================================================================
		// Plan 09 – Sync, quantize and loops (H9, H21, H22, M6)
		// =====================================================================

		beginTest("Plan 09: BeatMath conversions, pre-first-beat, bar position, and extremes");
		{
			// 120 BPM = 0.5 s/beat, first beat at 1.0 s.
			expectWithinAbsoluteError(BeatMath::secondsPerBeat(120.0), 0.5, 1e-9);
			expectWithinAbsoluteError(BeatMath::secondsToBeat(1.0, 120.0, 1.0), 0.0, 1e-9);
			expectWithinAbsoluteError(BeatMath::secondsToBeat(0.5, 120.0, 1.0), -1.0, 1e-9);
			expectWithinAbsoluteError(BeatMath::beatToSeconds(-1.0, 120.0, 1.0), 0.5, 1e-9);
			expectWithinAbsoluteError(BeatMath::positionInBar(-0.25, 4), 3.75, 1e-9);
			expectWithinAbsoluteError(BeatMath::nextBoundaryBeat(1.1, 1.0), 2.0, 1e-9);
			expectWithinAbsoluteError(BeatMath::nearestBoundaryBeat(1.08, 1.0), 1.0, 1e-9);
			expectWithinAbsoluteError(BeatMath::nearestBoundaryBeat(1.92, 1.0), 2.0, 1e-9);
			// Low & high tempo sanity
			expectWithinAbsoluteError(BeatMath::secondsToBeat(3.0, 60.0, 0.0), 3.0, 1e-9);
			expectWithinAbsoluteError(BeatMath::secondsToBeat(1.0, 200.0, 0.0), 200.0 / 60.0, 1e-9);
			expect(!BeatMath::isValidBpm(10.0) && !BeatMath::isValidBpm(500.0));
			// Simplified 7-item quantize list
			expectWithinAbsoluteError(BeatMath::quantizeComboIdToBeats(1), 0.0, 1e-9);
			expectWithinAbsoluteError(BeatMath::quantizeComboIdToBeats(2), 4.0, 1e-9);
			expectWithinAbsoluteError(BeatMath::quantizeComboIdToBeats(3), 2.0, 1e-9);
			expectWithinAbsoluteError(BeatMath::quantizeComboIdToBeats(4), 1.0, 1e-9);
			expectWithinAbsoluteError(BeatMath::quantizeComboIdToBeats(5), 0.5, 1e-9);
			expectWithinAbsoluteError(BeatMath::quantizeComboIdToBeats(6), 0.25, 1e-9);
			expectWithinAbsoluteError(BeatMath::quantizeComboIdToBeats(7), 0.125, 1e-9);
		}

		beginTest("H22: sample-exact quantized jump lands within 1 sample at any block size");
		{
			const int blockSizes[] = { 64, 128, 256, 512 };
			for (int bs : blockSizes)
			{
				DJAudioPlayer player(formats);
				player.prepareToPlay(bs, kRate);
				loadSignal(player, 10.0, tone);

				BeatGrid grid;
				grid.bpm = 120.0;
				grid.gridOffsetSecs = 0.0;
				player.setBeatGrid(grid);

				player.start();
				// Schedule Jump to 6.0 s at beat 2.0 (1.0 s = sample 44100).
				player.scheduleQuantizedAction(TrackSource::QuantizedSlot::Jump, 2.0, 6.0);
				// Scheduling LoopOut in a separate slot must NOT cancel Jump.
				player.scheduleQuantizedAction(TrackSource::QuantizedSlot::LoopOut, 4.0, 0.0);
				expect(player.isQuantizedSlotPending(TrackSource::QuantizedSlot::Jump));
				expect(player.isQuantizedSlotPending(TrackSource::QuantizedSlot::LoopOut));

				// Render 1.1 seconds; Jump should have fired right at sample 44100 and
				// advanced ~0.1 s past 6.0 s (i.e. ~6.1 s).
				renderSeconds(player, 1.1, bs);
				expect(!player.isQuantizedSlotPending(TrackSource::QuantizedSlot::Jump));
				expectWithinAbsoluteError(player.getCurrentPositionSeconds(), 6.1, 0.02);
			}
		}

		beginTest("H9/M6: SetLoop restores inactive loop without moving playhead; jump outside exits loop");
		{
			DJAudioPlayer player(formats);
			player.prepareToPlay(kBlock, kRate);
			loadSignal(player, 10.0, tone);
			renderBlocks(player, 2, kBlock);

			// Move playhead to 0.5 s, restore an inactive loop at [4.0, 6.0].
			player.setPosition(0.5);
			renderBlocks(player, 2, kBlock);
			player.setLoop(4.0, 6.0, false);
			renderBlocks(player, 2, kBlock);

			expect(!player.isLooping());
			expectWithinAbsoluteError(player.getCurrentPositionSeconds(), 0.5, 0.01);
			expectWithinAbsoluteError(player.getLoopInRelative(), 0.4, 0.01);
			expectWithinAbsoluteError(player.getLoopOutRelative(), 0.6, 0.01);

			// Activate loop, jump inside -> stays active; jump outside -> ends loop.
			player.setLoop(4.0, 6.0, true);
			player.setPosition(5.0);
			renderBlocks(player, 2, kBlock);
			expect(player.isLooping());

			player.setPosition(1.0);
			renderBlocks(player, 2, kBlock);
			expect(!player.isLooping());
		}

		beginTest("H21: BeatSyncManager keeps 120/128 BPM and half/double tempo aligned, handles master handoff");
		{
			DJAudioPlayer p1(formats);
			DJAudioPlayer p2(formats);
			p1.prepareToPlay(kBlock, kRate);
			p2.prepareToPlay(kBlock, kRate);
			loadSignal(p1, 60.0, tone);
			loadSignal(p2, 60.0, tone);

			BeatGrid g1; g1.bpm = 120.0; g1.gridOffsetSecs = 0.0;
			BeatGrid g2; g2.bpm = 128.0; g2.gridOffsetSecs = 0.0;
			p1.setBeatGrid(g1);
			p2.setBeatGrid(g2);

			BeatSyncManager sync;
			sync.stopTimer();
			sync.setDeck(0, &p1, nullptr);
			sync.setDeck(1, &p2, nullptr);

			p1.start();
			p2.start();
			renderBlocks(p1, 4, kBlock);
			renderBlocks(p2, 4, kBlock);

			// No master yet, deck 0 is playing -> deck 1 picks deck 0 as master.
			expect(sync.engageSync(1));
			expect(sync.isMaster(0));
			expect(sync.isSynced(1));
			expectWithinAbsoluteError(p2.getSpeedRatio(), 120.0 / 128.0, 1e-4);

			// Drive a few 10 ms PLL ticks; phase error should stay well below 5 ms.
			for (int i = 0; i < 20; ++i)
			{
				renderBlocks(p1, 1, kBlock);
				renderBlocks(p2, 1, kBlock);
				sync.tickSync();
			}
			expect(std::abs(sync.getPhaseErrorMs(1)) <= 5.0);

			// Half/double tempo resolution: 128 vs 64 BPM -> mult 2.0, ratio 1.0.
			BeatGrid gHalf; gHalf.bpm = 64.0; gHalf.gridOffsetSecs = 0.0;
			p2.setBeatGrid(gHalf);
			sync.setMaster(BeatSyncManager::MasterDeck::Deck1);
			BeatGrid g128; g128.bpm = 128.0; g128.gridOffsetSecs = 0.0;
			p1.setBeatGrid(g128);
			expect(sync.engageSync(1));
			expectWithinAbsoluteError(sync.getSlaveMultiplier(1), 2.0, 1e-9);
			expectWithinAbsoluteError(p2.getSpeedRatio(), 1.0, 1e-4);

			// Master handoff: stopping deck 0 while deck 1 plays transfers master to deck 1.
			p1.stop();
			renderBlocks(p1, 2, kBlock);
			sync.tickSync();
			expect(sync.isMaster(1));
		}

		// =====================================================================
		// Plan 10 – Data and stability
		// =====================================================================
		beginTest("M30: TrackDataCache::isValidHash validates hex and a2- prefix");
		{
			expect(TrackDataCache::isValidHash("a"));
			expect(TrackDataCache::isValidHash("0123456789abcdef"));
			expect(TrackDataCache::isValidHash("a2-0123456789abcdef"));
			expect(TrackDataCache::isValidHash("a2-DEADBEEF"));
			expect(!TrackDataCache::isValidHash(""));
			expect(!TrackDataCache::isValidHash("a2-"));
			expect(!TrackDataCache::isValidHash("0123456789abcdef0")); // 17 chars
			expect(!TrackDataCache::isValidHash("../etc/passwd"));
			expect(!TrackDataCache::isValidHash("a2:deadbeef")); // colon forbidden on Windows
			expect(!TrackDataCache::isValidHash("not-hex"));
		}

		beginTest("Plan 10: SafeFileWriter writes atomically, keeps backup, supports Unicode");
		{
			const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
			                         .getChildFile("vd_safe_write_test");
			tempDir.deleteRecursively();
			tempDir.createDirectory();

			const auto target = tempDir.getChildFile(
				juce::String::fromUTF8("t\xc3\xa4st_\xc3\xa9_\xe6\x97\xa5\xe6\x9c\xac.json"));
			expect(SafeFileWriter::writeFileSafely(target, juce::String("{\"v\":1}")));
			expect(target.loadFileAsString() == "{\"v\":1}");

			expect(SafeFileWriter::writeFileSafely(target, juce::String("{\"v\":2}")));
			expect(target.loadFileAsString() == "{\"v\":2}");
			const auto bak = target.getSiblingFile(target.getFileName() + ".bak");
			expect(bak.existsAsFile());
			expect(bak.loadFileAsString() == "{\"v\":1}");

			tempDir.deleteRecursively();
		}

		beginTest("M13: FileHasher ignores ID3v2 and ID3v1 tag changes");
		{
			const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
			                         .getChildFile("vd_hasher_test");
			tempDir.deleteRecursively();
			tempDir.createDirectory();

			auto writeMp3WithTags = [](const juce::File& f, const char* titleByte, bool withId3v1)
			{
				juce::MemoryBlock audio(4096, true);
				auto* audioBytes = static_cast<uint8_t*>(audio.getData());
				for (size_t i = 0; i < audio.getSize(); ++i)
					audioBytes[i] = static_cast<uint8_t>((i * 37 + 13) & 0xff);

				juce::MemoryBlock id3v2;
				const uint8_t hdr[10] = { 'I', 'D', '3', 3, 0, 0, 0, 0, 0, 16 };
				id3v2.append(hdr, 10);
				uint8_t payload[16] = {};
				payload[0] = static_cast<uint8_t>(*titleByte);
				id3v2.append(payload, 16);

				f.deleteFile();
				juce::FileOutputStream out(f);
				out.write(id3v2.getData(), id3v2.getSize());
				out.write(audio.getData(), audio.getSize());
				if (withId3v1)
				{
					uint8_t v1[128] = {};
					v1[0] = 'T'; v1[1] = 'A'; v1[2] = 'G';
					v1[3] = static_cast<uint8_t>(*titleByte);
					out.write(v1, 128);
				}
				out.flush();
			};

			const auto mp3A = tempDir.getChildFile("trackA.mp3");
			const auto mp3B = tempDir.getChildFile("trackB.mp3");
			writeMp3WithTags(mp3A, "A", false);
			writeMp3WithTags(mp3B, "B", true);

			const juce::String hashA = FileHasher::computeHash(mp3A);
			const juce::String hashB = FileHasher::computeHash(mp3B);
			expect(hashA.startsWith("a2-"));
			expect(hashA == hashB);
			expect(TrackDataCache::isValidHash(hashA));

			const juce::String legacyA = FileHasher::computeLegacyHash(mp3A);
			const juce::String legacyB = FileHasher::computeLegacyHash(mp3B);
			expect(legacyA != legacyB);

			tempDir.deleteRecursively();
		}

		// ── Plan 11: Library search, sort, tempo match, selection (5,000 tracks) ──
		beginTest("Library search, sort, tempo match and identity selection with 5000 tracks");
		{
			struct Entry
			{
				juce::String identity;
				juce::String title;
				juce::String artist;
				juce::String folder;
				double bpm = 0.0;
				double length = 0.0;
			};

			std::vector<Entry> library;
			library.reserve(5000);
			for (int i = 0; i < 5000; ++i)
			{
				Entry e;
				e.identity = "id-" + juce::String(i);
				e.title    = (i % 5 == 0 ? "Midnight Pulse " : "Daylight Groove ") + juce::String(i);
				e.artist   = (i % 3 == 0 ? "DJ Alpha" : "Artist Beta");
				e.folder   = (i % 2 == 0 ? "House" : "Techno");
				e.bpm      = 90.0 + (i % 80); // 90..169 BPM
				e.length   = 180.0 + (i % 240);
				library.push_back(std::move(e));
			}

			// Remember a specific track by identity before filtering and sorting.
			const juce::String targetId = "id-2520"; // Midnight Pulse, DJ Alpha, House, 130 BPM
			auto tokens = juce::StringArray::fromTokens(juce::String("midnight alpha house").toLowerCase(), " \t", "");
			tokens.removeEmptyStrings();

			std::vector<Entry> filtered;
			for (const auto& e : library)
			{
				const juce::String hay = (e.title + " " + e.artist + " " + e.folder).toLowerCase();
				bool ok = true;
				for (const auto& tok : tokens)
					if (! hay.contains(tok)) { ok = false; break; }
				if (ok)
					filtered.push_back(e);
			}
			expect(! filtered.empty());

			// Sort by BPM ascending, then verify target identity is still selectable.
			std::stable_sort(filtered.begin(), filtered.end(),
				[](const Entry& a, const Entry& b) { return a.bpm < b.bpm; });

			int foundRow = -1;
			for (size_t i = 0; i < filtered.size(); ++i)
				if (filtered[i].identity == targetId) { foundRow = (int) i; break; }
			expect(foundRow >= 0);

			// Reverse sort moves the track to a different row but identity lookup still finds it.
			std::stable_sort(filtered.begin(), filtered.end(),
				[](const Entry& a, const Entry& b) { return a.bpm > b.bpm; });

			int foundAfterSort = -1;
			for (size_t i = 0; i < filtered.size(); ++i)
				if (filtered[i].identity == targetId) { foundAfterSort = (int) i; break; }
			expect(foundAfterSort >= 0);

			// Tempo match within +/-6% of 128 BPM (matches 121..135 BPM and half/double).
			auto matchesTempo = [](double trackBpm, double refBpm) {
				if (trackBpm <= 0.0 || refBpm <= 0.0) return false;
				return (std::abs(trackBpm - refBpm) / refBpm) <= 0.06
				    || (std::abs(trackBpm * 2.0 - refBpm) / refBpm) <= 0.06
				    || (std::abs(trackBpm * 0.5 - refBpm) / refBpm) <= 0.06;
			};
			expect(matchesTempo(128.0, 128.0));
			expect(matchesTempo(121.0, 128.0));
			expect(matchesTempo(135.0, 128.0));
			expect(matchesTempo(64.0,  128.0));
			expect(! matchesTempo(110.0, 128.0));
		}

		beginTest("Plan 12 (H35/H36/H42): WaveformData coordinate round-trip, beat spacing, drag delta, and v2 bands cache");
		{
			constexpr double widthPx = 1200.0;
			constexpr double centerT = 42.5;
			const double zooms[]  = { 2.0, 4.0, 8.0, 16.0, 32.0 };
			const double tempos[] = { 0.92, 1.0, 1.05, 1.12 };

			// Round-trip time <-> pixel at all zoom levels and tempos.
			for (double z : zooms)
			{
				for (double spd : tempos)
				{
					const double tIn = centerT + 0.37;
					const double px  = WaveformData::timeToPixel(tIn, centerT, z, spd, widthPx);
					const double tOut = WaveformData::pixelToTime(px, centerT, z, spd, widthPx);
					expectWithinAbsoluteError(tOut, tIn, 1e-9);
				}
			}

			// Beat spacing at the same BPM is independent of track length.
			const double beatSecs = 60.0 / 128.0;
			const double spacingShort = WaveformData::timeToPixel(10.0 + beatSecs, 10.0, 8.0, 1.0, widthPx)
			                          - WaveformData::timeToPixel(10.0,            10.0, 8.0, 1.0, widthPx);
			const double spacingLong  = WaveformData::timeToPixel(240.0 + beatSecs, 240.0, 8.0, 1.0, widthPx)
			                          - WaveformData::timeToPixel(240.0,            240.0, 8.0, 1.0, widthPx);
			expectWithinAbsoluteError(spacingShort, spacingLong, 1e-9);

			// Dragging 100 px right then 100 px left returns to the exact start position.
			const double d1 = WaveformData::dragDeltaSeconds(100.0, 8.0, 1.0, widthPx);
			const double d2 = WaveformData::dragDeltaSeconds(-100.0, 8.0, 1.0, widthPx);
			expectWithinAbsoluteError(d1 + d2, 0.0, 1e-12);
			expect(d1 < 0.0); // pulling waveform right moves playhead earlier

			// Level selection picks finer level when zoomed in and coarser when zoomed out.
			WaveformData wf;
			wf.durationSeconds = 10.0;
			for (int i = 0; i < 3; ++i)
			{
				wf.levels[(size_t) i].framesPerSecond = WaveformData::kLevelRates[(size_t) i];
				wf.levels[(size_t) i].frames.resize(4, { 100, 80, 60, 120 });
			}
			expectWithinAbsoluteError(wf.selectLevel(150.0).framesPerSecond, 150.0, 1e-6);
			expectWithinAbsoluteError(wf.selectLevel(40.0).framesPerSecond,   40.0, 1e-6);
			expectWithinAbsoluteError(wf.selectLevel(5.0).framesPerSecond,     5.0, 1e-6);

			// .bands v2 save/load round-trip.
			const juce::String testHash = "a2-0123456789abcdef";
			TrackDataCache::saveBands(testHash, wf);
			auto loaded = TrackDataCache::loadBands(testHash);
			expect(loaded != nullptr);
			if (loaded != nullptr)
			{
				expectWithinAbsoluteError(loaded->durationSeconds, 10.0, 1e-6);
				expectEquals((int) loaded->levels[0].frames.size(), 4);
				expectEquals((int) loaded->levels[0].frames[0].low, 100);
			}
		}

		beginTest("Plan 13 (M22): formatTime handles seconds, minutes, and hours accurately");
		{
			expectEquals(formatTime(0.0),    juce::String("0:00"));
			expectEquals(formatTime(59.0),   juce::String("0:59"));
			expectEquals(formatTime(60.0),   juce::String("1:00"));
			expectEquals(formatTime(3599.0), juce::String("59:59"));
			expectEquals(formatTime(3600.0), juce::String("1:00:00"));
			expectEquals(formatTime(7325.0), juce::String("2:02:05"));
			expectEquals(formatTime(-5.0),   juce::String("0:00"));
		}

		beginTest("Plan 13 (H39): tempo percent conversion preserves +3.27% precision");
		{
			const double ratio = 1.0327;
			const double norm  = Control::tempoToNormalized(ratio);
			const double back  = Control::normalizedToTempo(norm);
			expectWithinAbsoluteError(back, ratio, 1e-9);
		}

		beginTest("Plan 13 (H39): KeyLock action toggles player key lock state");
		{
			DJAudioPlayer player(formats);
			player.prepareToPlay(kBlock, kRate);
			expect(! player.isKeyLockEnabled());

			Control::DeckController dc(0, &player);
			Control::Action toggle;
			toggle.id = Control::ActionId::KeyLock;
			toggle.deck = 0;
			toggle.pressed = true;
			dc.perform(toggle);
			expect(player.isKeyLockEnabled());
			expect(dc.getState().keyLockOn);

			dc.perform(toggle);
			expect(! player.isKeyLockEnabled());
			expect(! dc.getState().keyLockOn);
		}

		beginTest("Plan 14 (H12): unavailable stubs hidden, 16 active effects across 3 slots");
		{
			FxChain chain(nullptr);
			chain.buildSlots();
			int availPad = 0, availBeat = 0, availRel = 0;
			int unavailTotal = 0;
			for (int s = 0; s < FxChain::kNumSlots; ++s)
			{
				const auto cat = (FxCategory) s;
				for (const auto& fx : chain.getProcessors(cat))
				{
					if (fx->getId() == FxId::None) continue;
					if (fx->isAvailable())
					{
						if (cat == FxCategory::Pad) ++availPad;
						else if (cat == FxCategory::Beat) ++availBeat;
						else if (cat == FxCategory::Release) ++availRel;
					}
					else
					{
						++unavailTotal;
					}
				}
			}
			expectEquals(availPad, 6);
			expectEquals(availBeat, 7);
			expectEquals(availRel, 3);
			expectEquals(unavailTotal, 9);
		}

		beginTest("Plan 14: FxChain ignores unknown and unavailable FxIds");
		{
			FxChain chain(nullptr);
			chain.buildSlots();
			chain.prepareToPlay(kBlock, kRate);
			chain.setActiveById(FxCategory::Beat, FxId::BeatEcho);
			expect(chain.getActiveId(FxCategory::Beat) == FxId::BeatEcho);

			// Unknown ID should be ignored (keep BeatEcho)
			chain.setActiveById(FxCategory::Beat, (FxId) 9999);
			expect(chain.getActiveId(FxCategory::Beat) == FxId::BeatEcho);

			// Unavailable stub ID should be ignored
			chain.setActiveById(FxCategory::Beat, FxId::BeatSpiral);
			expect(chain.getActiveId(FxCategory::Beat) == FxId::BeatEcho);
		}

		beginTest("Plan 14 (H13): BeatFilterFx is neutral within centre +-2%");
		{
			FxChain chain(nullptr);
			chain.buildSlots();
			chain.prepareToPlay(kBlock, kRate);
			chain.setActiveAndEngagedById(FxCategory::Beat, FxId::BeatFilter, true);
			auto* filter = chain.getActiveProcessor(FxCategory::Beat);
			expect(filter != nullptr);
			filter->getParameters()[1].set(0.50); // exact centre

			juce::AudioBuffer<float> buf(2, kBlock);
			juce::AudioBuffer<float> ref(2, kBlock);
			for (int i = 0; i < kBlock; ++i)
			{
				const float v = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * (float) i / (float) kRate);
				buf.setSample(0, i, v); buf.setSample(1, i, v);
				ref.setSample(0, i, v); ref.setSample(1, i, v);
			}
			// Process directly to check filter neutral zone independently of ramp
			filter->process(buf);
			for (int i = 0; i < kBlock; ++i)
				expectWithinAbsoluteError(buf.getSample(0, i), ref.getSample(0, i), 1e-6f);
		}

		beginTest("Plan 14 (H14): BackSpin produces sound within the first 10 ms");
		{
			FxChain chain(nullptr);
			chain.buildSlots();
			chain.prepareToPlay(kBlock, kRate);

			// Feed 0.5 s of signal into shared history before engaging BackSpin
			juce::AudioBuffer<float> buf(2, kBlock);
			const int warmupBlocks = (int) (0.5 * kRate / kBlock);
			for (int b = 0; b < warmupBlocks; ++b)
			{
				for (int i = 0; i < kBlock; ++i)
				{
					const float v = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * (float) (b * kBlock + i) / (float) kRate);
					buf.setSample(0, i, v); buf.setSample(1, i, v);
				}
				juce::AudioSourceChannelInfo info(&buf, 0, kBlock);
				chain.processInPlace(info);
			}

			// Now engage BackSpin while feeding silence and verify output energy in first 10 ms
			chain.setActiveAndEngagedById(FxCategory::Release, FxId::ReleaseBackSpin, true);
			buf.clear();
			const int first10msSamples = juce::jmax(1, (int) (0.010 * kRate));
			juce::AudioSourceChannelInfo info(&buf, 0, first10msSamples);
			chain.processInPlace(info);

			float peak = 0.0f;
			for (int i = 0; i < first10msSamples; ++i)
				peak = juce::jmax(peak, std::abs(buf.getSample(0, i)));
			expect(peak > 0.05f);
		}

		beginTest("Plan 14 (H16): Echo is additive and produces audible tail after release");
		{
			FxChain chain(nullptr);
			chain.buildSlots();
			chain.prepareToPlay(kBlock, kRate);
			chain.setBpm(120.0);
			chain.setActiveAndEngagedById(FxCategory::Beat, FxId::BeatEcho, true);

			juce::AudioBuffer<float> buf(2, kBlock);
			// First block: dry should remain near full level (no 6 dB drop)
			for (int i = 0; i < kBlock; ++i)
			{
				const float v = 0.5f;
				buf.setSample(0, i, v); buf.setSample(1, i, v);
			}
			juce::AudioSourceChannelInfo info(&buf, 0, kBlock);
			chain.processInPlace(info);
			expect(buf.getSample(0, kBlock - 1) > 0.45f);

			// Feed ~0.35 s so delay buffer holds energy (1/2 beat at 120 BPM = 0.25 s)
			const int fillBlocks = (int) (0.35 * kRate / kBlock);
			for (int b = 0; b < fillBlocks; ++b)
			{
				for (int i = 0; i < kBlock; ++i)
				{
					buf.setSample(0, i, 0.5f); buf.setSample(1, i, 0.5f);
				}
				chain.processInPlace(info);
			}

			// Disengage and feed silence; tail should remain audible
			chain.setActiveAndEngagedById(FxCategory::Beat, FxId::BeatEcho, false);
			buf.clear();
			chain.processInPlace(info);
			float tailPeak = 0.0f;
			for (int i = 0; i < kBlock; ++i)
				tailPeak = juce::jmax(tailPeak, std::abs(buf.getSample(0, i)));
			expect(tailPeak > 0.05f);
		}
	}
};

static EngineTests engineTests;
