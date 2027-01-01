#include <JuceHeader.h>
#include <iostream>

struct ConsoleRunner : juce::UnitTestRunner
{
	void logMessage(const juce::String& message) override
	{
		std::cout << message << std::endl;
	}
};

int main()
{
	juce::MessageManager::getInstance();

	ConsoleRunner runner;
	runner.setAssertOnFailure(false);
	runner.runAllTests();

	int failures = 0;
	for (int i = 0; i < runner.getNumResults(); ++i)
		failures += runner.getResult(i)->failures;

	juce::MessageManager::deleteInstance();
	return failures == 0 ? 0 : 1;
}
