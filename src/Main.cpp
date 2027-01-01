/*
  ==============================================================================

	This file contains the basic startup code for a JUCE application.

  ==============================================================================
*/

#include <JuceHeader.h>
#include "MainComponent.h"
#include "utilities/UIConstants.h"

//==============================================================================
class OtoDecksApplication : public juce::JUCEApplication
{
public:
	//==============================================================================
	OtoDecksApplication() {}

	const juce::String getApplicationName() override { return ProjectInfo::projectName; }
	const juce::String getApplicationVersion() override { return ProjectInfo::versionString; }
	bool moreThanOneInstanceAllowed() override { return false; }

	//==============================================================================
	void initialise(const juce::String& commandLine) override
	{
		// This method is where you should put your application's initialisation code..

		mainWindow.reset(new MainWindow(getApplicationName()));
	}

	void shutdown() override
	{
		// Add your application's shutdown code here..

		mainWindow = nullptr; // (deletes our window)
	}

	//==============================================================================
	void systemRequestedQuit() override
	{
		// Plan 11 (H34): ask for confirmation before quitting while a deck is playing.
		if (! quitConfirmed && mainWindow != nullptr)
		{
			if (auto* mc = dynamic_cast<MainComponent*>(mainWindow->getContentComponent()))
			{
				if (mc->isAnyDeckPlaying())
				{
					juce::AlertWindow::showOkCancelBox(
						juce::AlertWindow::WarningIcon,
						"Music is playing",
						"A deck is currently playing. Quit VirtualDecks anyway?",
						"Quit",
						"Cancel",
						mainWindow.get(),
						juce::ModalCallbackFunction::create([this](int result) {
							if (result == 1)
							{
								quitConfirmed = true;
								quit();
							}
						}));
					return;
				}
			}
		}
		quit();
	}

	void anotherInstanceStarted(const juce::String& commandLine) override
	{
		juce::ignoreUnused(commandLine);
		if (mainWindow != nullptr)
			mainWindow->toFront(true);
	}

	//==============================================================================
	/*
		This class implements the desktop window that contains an instance of
		our MainComponent class.
	*/
	class MainWindow : public juce::DocumentWindow
	{
	public:
		MainWindow(juce::String name)
			: DocumentWindow(name,
				juce::Desktop::getInstance().getDefaultLookAndFeel()
				.findColour(juce::ResizableWindow::backgroundColourId),
				DocumentWindow::allButtons)
		{
			setUsingNativeTitleBar(true);
			setContentOwned(new MainComponent(), true);

#if JUCE_IOS || JUCE_ANDROID
			setFullScreen(true);
#else
			setResizable(true, true);
			setResizeLimits(UI::kMinWindowW, UI::kMinWindowH, getParentMonitorArea().getWidth(), getParentMonitorArea().getHeight());
			centreWithSize(1400, 900);
#endif

			setVisible(true);
		}

		void closeButtonPressed() override
		{
			// This is called when the user tries to close this window. Here, we'll just
			// ask the app to quit when this happens, but you can change this to do
			// whatever you need.
			JUCEApplication::getInstance()->systemRequestedQuit();
		}

		/* Note: Be careful if you override any DocumentWindow methods - the base
		   class uses a lot of them, so by overriding you might break its functionality.
		   It's best to do all your work in your content component instead, but if
		   you really have to override any DocumentWindow methods, make sure your
		   subclass also calls the superclass's method.
		*/

	private:
		JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
	};

private:
	std::unique_ptr<MainWindow> mainWindow;
	bool quitConfirmed = false;
};

//==============================================================================
// This macro generates the main() routine that launches the app.
START_JUCE_APPLICATION(OtoDecksApplication)
