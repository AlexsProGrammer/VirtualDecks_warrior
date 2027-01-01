#include <JuceHeader.h>
#include "TestHelpers.h"
#include "core/audio/AudioEngine.h"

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

		beginTest("H2: cueing the same deck twice keeps it off the master");
		{
			AudioEngine engine(formats);
			engine.prepareToPlay(kBlock, kRate);
			loadSignal(engine.getPlayer(0), 20.0, tone);
			engine.getPlayer(0).start();
			engine.setCueDeck(0);
			engine.setCueDeck(0);
			expectLessThan(render(engine, 1.0), 0.001f);
		}
	}
};

static EngineTests engineTests;
