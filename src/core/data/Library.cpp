
#include "../../utilities/UIConstants.h"
#include "Library.h"
#include "SafeFileWriter.h"

//==============================================================================

/**
 * Implementation of a constructor for Library
 *
 * Data members are initialized and initial configurations are applied to
 * components here. File reading occurs from a fixed path defined in the header
 * file. The retrieved value tree from reading off the xml file is used to
 * populate the elements of the trackFolders data structure.
 *
 */
Library::Library(juce::AudioFormatManager &_formatManager)
    : formatManager(_formatManager), playlist(_formatManager),
      bpmAnalysisManager(_formatManager) {
  filePath = juce::File::getSpecialLocation(juce::File::userHomeDirectory)
                 .getChildFile(".otodecks")
                 .getChildFile("Resource.xml")
                 .getFullPathName();

  juce::File file(filePath);
  if (!file.getParentDirectory().exists()) {
    file.getParentDirectory().createDirectory();
  }
  auto loadFoldersFromTree = [this](const juce::ValueTree& tree) {
    for (auto i = 0; i < tree.getNumChildren(); ++i) {
      auto folderNode = tree.getChild(i);
      std::pair<juce::String, std::vector<track>> folder;
      folder.first = folderNode.getProperty("name");
      juce::String fid = folderNode.hasProperty("id")
          ? folderNode.getProperty("id").toString()
          : juce::String();
      if (fid.isEmpty())
        fid = generateFolderId();
      for (auto j = 0; j < folderNode.getNumChildren(); ++j) {
        auto song = folderNode.getChild(j);
        track refSong{song.getProperty("title"), song.getProperty("length"),
                      juce::URL(song.getProperty("url").toString()),
                      song.getProperty("identity")};
        // Read fileHash and bpm if present (new fields)
        if (song.hasProperty("fileHash"))
          refSong.fileHash = song.getProperty("fileHash").toString();
        if (song.hasProperty("bpm")) {
          const double loadedBpm = static_cast<double>(song.getProperty("bpm"));
          refSong.bpm = isPlausibleBpm(loadedBpm) ? loadedBpm : 0.0;
        }
        folder.second.push_back(refSong);
      }
      trackFolders.push_back(folder);
      folderIds.push_back(fid);
    }
  };

  auto tryReadValidTree = [](const juce::File& f, juce::ValueTree& outTree) -> bool {
    if (!f.existsAsFile() || f.getSize() <= 0)
      return false;
    juce::FileInputStream in(f);
    if (!in.openedOk())
      return false;
    outTree = juce::ValueTree::readFromStream(in);
    return outTree.isValid() && outTree.hasType("main");
  };

  if (!file.existsAsFile() || file.getSize() == 0) {
    DBG("FILE DONT EXIST OR EMPTY (first start)");
    std::pair<juce::String, std::vector<track>> folder;
    folder.first = "Main";
    trackFolders.push_back(folder);
    folderIds.push_back(generateFolderId());
  } else {
    DBG("FILE EXIST");
    juce::ValueTree newValueTree;
    if (tryReadValidTree(file, newValueTree)) {
      loadFoldersFromTree(newValueTree);
    } else {
      juce::File bakFile = file.getSiblingFile(file.getFileName() + ".bak");
      juce::ValueTree bakTree;
      if (tryReadValidTree(bakFile, bakTree)) {
        loadFoldersFromTree(bakTree);
        juce::AlertWindow::showMessageBoxAsync(
            juce::MessageBoxIconType::WarningIcon,
            "Library Restored",
            "Resource.xml could not be read and was restored from the backup file ("
                + bakFile.getFileName() + ").");
      } else {
        const juce::String timestamp =
            juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S");
        juce::File damagedFile =
            file.getSiblingFile("Resource.damaged-" + timestamp + ".xml");
        file.moveFileTo(damagedFile);
        juce::AlertWindow::showMessageBoxAsync(
            juce::MessageBoxIconType::WarningIcon,
            "Library Corrupted",
            "Resource.xml could not be read and no valid backup was found. "
            "The damaged file was moved to " + damagedFile.getFileName() + ".");
      }
    }
  }

  if (trackFolders.empty()) {
    std::pair<juce::String, std::vector<track>> folder;
    folder.first = "Main";
    trackFolders.push_back(folder);
    folderIds.push_back(generateFolderId());
  }

  selectedFolderIndex = 0;
  playlist.setTrackTitles(trackFolders[selectedFolderIndex].second);
  addAndMakeVisible(playlist);
  playlist.setLookAndFeel(&customLookAndFeel);

  directoryComponent.getHeader().addColumn("Folders", 1, 360);
  directoryComponent.setModel(this);
  addAndMakeVisible(directoryComponent);
  directoryComponent.setColour(juce::ListBox::ColourIds::backgroundColourId,
                               UI::bgRoot);
  directoryComponent.selectRow(selectedFolderIndex);

  // Setup folder management buttons
  addAndMakeVisible(addFolderBtn);
  addAndMakeVisible(removeFolderBtn);
  addAndMakeVisible(renameFolderBtn);
  addAndMakeVisible(addFilesBtn);
  addAndMakeVisible(removeTrackBtn);

  auto buttonColour = UI::bgCard;
  addFolderBtn.setColour(juce::TextButton::buttonColourId, buttonColour);
  removeFolderBtn.setColour(juce::TextButton::buttonColourId, buttonColour);
  renameFolderBtn.setColour(juce::TextButton::buttonColourId, buttonColour);
  addFilesBtn.setColour(juce::TextButton::buttonColourId, buttonColour);
  removeTrackBtn.setColour(juce::TextButton::buttonColourId, buttonColour);

  addAndMakeVisible(importFolderBtn);
  importFolderBtn.setColour(juce::TextButton::buttonColourId, buttonColour);

  // Progress strip - hidden until an ingest job is running.
  addAndMakeVisible(ingestProgressBar);
  ingestProgressBar.setJustificationType(juce::Justification::centredLeft);
  ingestProgressBar.setColour(juce::Label::backgroundColourId,
                              juce::Colour::fromRGBA(0, 0, 0, 200));
  ingestProgressBar.setColour(juce::Label::textColourId, juce::Colours::white);
  ingestProgressBar.setFont(juce::Font(13.0f, juce::Font::bold));
  ingestProgressBar.setVisible(false);
  ingestProgressBar.setInterceptsMouseClicks(false, false);

  addFolderBtn.addListener(this);
  removeFolderBtn.addListener(this);
  renameFolderBtn.addListener(this);
  addFilesBtn.addListener(this);
  removeTrackBtn.addListener(this);
  importFolderBtn.addListener(this);

  bpmAnalysisManager.addListener(this);

  // 1. Build the snapshot synchronously (we are already on the Message Thread!)
  struct Pending { juce::String identity; juce::File file; };
  std::vector<Pending> pending;
  
  for (auto& folder : trackFolders) {
    for (auto& t : folder.second) {
      if (t.fileHash.isEmpty()) {
        pending.push_back({ t.identity, t.url.getLocalFile() });
      }
    }
  }

  // 2. Defer hashing + BPM dispatch onto Library's hashPool (replaces Thread::launch).
  juce::WeakReference<Library> weakSelf(this);
  hashPool.addJob([weakSelf, pending = std::move(pending)]() {
    auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();
    for (auto& p : pending) {
      if (job != nullptr && job->shouldExit())
        return;
      if (! p.file.existsAsFile())
        continue;

      auto hash = FileHasher::computeHash(p.file);
      if (hash.isEmpty())
        continue;

      auto identity = p.identity;
      juce::MessageManager::callAsync([weakSelf, identity, hash]() {
        auto* self = weakSelf.get();
        if (self == nullptr)
          return;
        for (auto& folder : self->trackFolders) {
          for (auto& t : folder.second) {
            if (t.identity == identity && t.fileHash.isEmpty()) {
              t.fileHash = hash;
            }
          }
        }
      });
    }

    if (job != nullptr && job->shouldExit())
      return;

    // Dispatch BPM analysis once hashing is broadly settled.
    juce::MessageManager::callAsync([weakSelf]() {
      auto* self = weakSelf.get();
      if (self == nullptr)
        return;
      for (auto& folder : self->trackFolders) {
        self->queueBpmAnalysis(folder.second);
      }
    });
  });
}

void Library::cancelBackgroundJobs(int timeoutMs) {
  bpmAnalysisManager.cancelAll(timeoutMs);
  hashPool.removeAllJobs(true, timeoutMs);
  ingestPool.removeAllJobs(true, timeoutMs);
}

void Library::flushPendingSaveNow(int timeoutMs) {
  if (saveDebounceTimer != nullptr)
    saveDebounceTimer->stopTimer();

  const juce::int64 deadlineMs = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
  while (savePool.getNumJobs() > 0) {
    if (juce::Time::getMillisecondCounterHiRes() >= deadlineMs) {
      savePool.removeAllJobs(true, 500);
      break;
    }
    juce::Thread::sleep(5);
  }

  juce::ValueTree tree = buildPersistenceTree();
  if (!Library::persistTreeToDisk(tree, filePath))
    DBG("Library::flushPendingSaveNow - failed to save " + filePath);
  else
    DBG("FILE SAVED (shutdown)");
}

Library::~Library() {
  masterReference.clear();
  bpmAnalysisManager.removeListener(this);
  cancelBackgroundJobs(1000);
  flushPendingSaveNow(5000);
}

//==============================================================================

/**
 * Implementation of selectionIsValid method for Library
 *
 * Returns if the folder and track selection is valid.
 * This is ensured by checking that the selectedFolderIndex respect the bounds
 * of the trackFolders size and that the playlist track is selected
 *
 */
bool Library::selectionIsValid() {
  DBG((playlist.trackIsSelected() ? "true" : "3false"));
  DBG((selectedFolderIndex >= 0 ? "true" : "1false"));
  DBG((selectedFolderIndex < trackFolders.size() ? "true" : "2false"));
  return selectedFolderIndex >= 0 &&
         selectedFolderIndex < trackFolders.size() &&
         playlist.trackIsSelected();
};

/**
 * Implementation of getSelectedTrack method for Library
 *
 * Returns the selected track from the playlist instance
 *
 */
track Library::getSelectedTrack() { return playlist.getSelectedTrack(); };

//==============================================================================

/**
 * Implementation of paint method for Library
 */
void Library::paint(juce::Graphics &g) {}

/**
 * Implementation of resized method for Library
 *
 * Call setBounds method on the juce::Component data members playlist and
 * directoryComponent.
 */
void Library::resized() {
  auto buttonBarHeight = 28;
  auto dirWidth = 1.5 * getWidth() / 8;
  auto playlistX = dirWidth;
  auto playlistWidth = getWidth() - dirWidth;
  auto contentHeight = getHeight() - buttonBarHeight;

  directoryComponent.setBounds(0, 0, dirWidth, contentHeight);

  if (selectedFolderIndex != -1) {
    playlist.setBounds(playlistX, 0, playlistWidth, contentHeight);
  }

  // Folder buttons below the directory list
  auto folderBtnWidth = dirWidth / 4;
  addFolderBtn.setBounds(0, contentHeight, folderBtnWidth, buttonBarHeight);
  removeFolderBtn.setBounds(folderBtnWidth, contentHeight, folderBtnWidth, buttonBarHeight);
  renameFolderBtn.setBounds(2 * folderBtnWidth, contentHeight, folderBtnWidth, buttonBarHeight);
  importFolderBtn.setBounds(3 * folderBtnWidth, contentHeight, dirWidth - 3 * folderBtnWidth, buttonBarHeight);

  // Track buttons below the playlist
  auto trackBtnWidth = playlistWidth / 2;
  addFilesBtn.setBounds(playlistX, contentHeight, trackBtnWidth, buttonBarHeight);
  removeTrackBtn.setBounds(playlistX + trackBtnWidth, contentHeight, playlistWidth - trackBtnWidth, buttonBarHeight);

  // Progress strip overlays the bottom button bar across full width while
  // an ingest job is running.
  ingestProgressBar.setBounds(0, contentHeight, getWidth(), buttonBarHeight);
}

//==============================================================================

/**
 * Implementation of getNumRows method for Library
 *
 * Returns the size of the data structure trackFolders
 */
int Library::getNumRows() { return trackFolders.size(); };

/**
 * Implementation of paintRowBackground method for Library
 *
 * Change the colour of the row if they are selected.
 */
void Library::paintRowBackground(juce::Graphics &g, int rowNumber, int width,
                                 int height, bool rowIsSelected) {
  if (rowNumber < trackFolders.size()) {
    if (rowIsSelected) {
      g.fillAll(juce::Colour::fromRGBA(0, 125, 225, 255));
    } else {
      g.fillAll(juce::Colour::fromRGBA(100, 100, 100, 255));
    }
  }
};

/**
 * Implementation of paintCell method for Library
 *
 * Draw the text of the folder names on the rows
 *
 */
void Library::paintCell(juce::Graphics &g, int rowNumber, int columnId,
                        int width, int height, bool rowIsSelected) {
  g.setColour(juce::Colours::white);
  if (rowNumber < trackFolders.size()) {
    g.drawText(trackFolders[rowNumber].first, 2, 0, width - 4, height,
               juce::Justification::centredLeft, true);
  }
};

/**
 * Implementation of cellClicked method for Library
 *
 * Sets the selected folder index
 * Sets the playlist folder with the selected folder
 *
 */
void Library::cellClicked(int rowNumber, int columnId,
                          const juce::MouseEvent &e) {
  DBG(" PlaylistComponent::cellClicked " << rowNumber);
  selectedFolderIndex = rowNumber;
  playlist.setTrackTitles(trackFolders[selectedFolderIndex].second);

  if (e.mods.isPopupMenu()) {
    juce::PopupMenu menu;
    menu.addItem(1, "Add Folder");
    menu.addItem(2, "Rename Folder");
    menu.addItem(3, "Remove Folder", trackFolders.size() > 1);
    menu.addSeparator();
    menu.addItem(4, "Add Files to Folder");

    menu.showMenuAsync(juce::PopupMenu::Options(),
      [this](int result) {
        if (result == 1)
          addFolder();
        else if (result == 2)
          renameFolder();
        else if (result == 3)
          removeFolder();
        else if (result == 4)
          addFilesToFolder();
      });
  }
};

//==============================================================================

/**
 * Implementation of isInterestedInFileDrag method for Library
 *
 * Returns true
 *
 */
bool Library::isInterestedInFileDrag(const juce::StringArray &files) {
  return true;
};

/**
 * Implementation of filesDropped method for Library
 *
 * Checks if the dropped items are in the library or playlist components.
 * The addition of tracks/folders are performed on the trackFolders data
 * structure, storing all the folder/track data in the library level. Selection
 * of the folder and what the playlist displays is communicated to the playlist
 * instance using the trackFolders data. Adds tracks into the currently selected
 * folder if items are dropped on the playlist component. Adds folder of tracks
 * into the library if items are dropped on the library component.
 *
 */
void Library::filesDropped(const juce::StringArray &files, int x, int y) {
  // Drop on playlist area => add to currently selected folder.
  // Drop on directory area => create new folder per dropped directory and
  // import its contents.
  if (x > 1.5 * getWidth() / 8) {
    if (selectedFolderIndex < 0)
      return;

    juce::Array<juce::File> audioFiles;
    for (auto i = 0; i < files.size(); ++i) {
      juce::File f { files[i] };
      if (f.isDirectory()) {
        for (auto& child : f.findChildFiles(juce::File::TypesOfFileToFind::findFiles, false))
          audioFiles.add(child);
      } else {
        audioFiles.add(f);
      }
    }
    enqueueIngest(audioFiles, selectedFolderIndex, {});
  } else {
    for (auto i = 0; i < files.size(); ++i) {
      juce::File audioFile { files[i] };
      if (audioFile.isDirectory()) {
        juce::Array<juce::File> contents = audioFile.findChildFiles(
            juce::File::TypesOfFileToFind::findFiles, false);
        enqueueIngest(contents, -1, audioFile.getFileNameWithoutExtension());
      }
    }
  }
}

//==============================================================================

/**
 * Implementation of buttonClicked method for Library
 *
 * Routes button clicks to the appropriate action method.
 */
void Library::buttonClicked(juce::Button *button) {
  if (button == &addFolderBtn)
    addFolder();
  else if (button == &removeFolderBtn)
    removeFolder();
  else if (button == &renameFolderBtn)
    renameFolder();
  else if (button == &addFilesBtn)
    addFilesToFolder();
  else if (button == &removeTrackBtn)
    removeSelectedTrack();
  else if (button == &importFolderBtn)
    importFolderFromDisk();
}

//==============================================================================

/**
 * Implementation of addFolder method for Library
 *
 * Prompts user for a folder name and creates a new empty folder.
 */
void Library::addFolder() {
  auto *editor = new juce::AlertWindow("New Folder", "Enter folder name:",
                                       juce::MessageBoxIconType::NoIcon);
  editor->addTextEditor("name", "New Folder", "Folder Name:");
  editor->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
  editor->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

  editor->enterModalState(true, juce::ModalCallbackFunction::create(
    [this, editor](int result) {
      if (result == 1) {
        auto name = editor->getTextEditorContents("name").trim();
        if (name.isNotEmpty()) {
          std::pair<juce::String, std::vector<track>> folder;
          folder.first = name;
          trackFolders.push_back(folder);
          folderIds.push_back(generateFolderId());
          selectedFolderIndex = static_cast<int>(trackFolders.size()) - 1;
          directoryComponent.updateContent();
          directoryComponent.selectRow(selectedFolderIndex);
          playlist.setTrackTitles(trackFolders[selectedFolderIndex].second);
          scheduleAsyncSave();
        }
      }
      delete editor;
    }), true);
}

/**
 * Implementation of removeFolder method for Library
 *
 * Removes the currently selected folder (if more than one exists).
 */
void Library::removeFolder() {
  if (selectedFolderIndex >= 0 &&
      selectedFolderIndex < static_cast<int>(trackFolders.size()) &&
      trackFolders.size() > 1) {
    trackFolders.erase(trackFolders.begin() + selectedFolderIndex);
    if (selectedFolderIndex < static_cast<int>(folderIds.size()))
      folderIds.erase(folderIds.begin() + selectedFolderIndex);
    selectedFolderIndex = 0;
    directoryComponent.updateContent();
    directoryComponent.selectRow(selectedFolderIndex);
    playlist.setTrackTitles(trackFolders[selectedFolderIndex].second);
    scheduleAsyncSave();
  }
}

/**
 * Implementation of renameFolder method for Library
 *
 * Prompts user for a new name for the selected folder.
 */
void Library::renameFolder() {
  if (selectedFolderIndex < 0 ||
      selectedFolderIndex >= static_cast<int>(trackFolders.size()))
    return;

  auto currentName = trackFolders[selectedFolderIndex].first;
  auto *editor = new juce::AlertWindow("Rename Folder", "Enter new name:",
                                       juce::MessageBoxIconType::NoIcon);
  editor->addTextEditor("name", currentName, "Folder Name:");
  editor->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
  editor->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

  editor->enterModalState(true, juce::ModalCallbackFunction::create(
    [this, editor](int result) {
      if (result == 1) {
        auto name = editor->getTextEditorContents("name").trim();
        if (name.isNotEmpty() && selectedFolderIndex >= 0 &&
            selectedFolderIndex < static_cast<int>(trackFolders.size())) {
          trackFolders[selectedFolderIndex].first = name;
          directoryComponent.updateContent();
          directoryComponent.repaint();
          scheduleAsyncSave();
        }
      }
      delete editor;
    }), true);
}

/**
 * Implementation of addFilesToFolder method for Library
 *
 * Opens a file chooser dialog allowing multi-selection of audio files,
 * then adds them to the currently selected folder.
 */
void Library::addFilesToFolder() {
  if (selectedFolderIndex < 0 ||
      selectedFolderIndex >= static_cast<int>(trackFolders.size()))
    return;

  fileChooser = std::make_unique<juce::FileChooser>(
      "Select audio files to add",
      juce::File::getSpecialLocation(juce::File::userHomeDirectory),
      formatManager.getWildcardForAllFormats());

  fileChooser->launchAsync(
      juce::FileBrowserComponent::openMode |
          juce::FileBrowserComponent::canSelectFiles |
          juce::FileBrowserComponent::canSelectMultipleItems,
      [this](const juce::FileChooser &chooser) {
        auto results = chooser.getResults();
        if (results.isEmpty())
          return;
        if (selectedFolderIndex < 0 ||
            selectedFolderIndex >= static_cast<int>(trackFolders.size()))
          return;
        enqueueIngest(results, selectedFolderIndex, {});
      });
}

/**
 * Implementation of importFolderFromDisk method for Library
 *
 * Opens a directory chooser, scans the selected folder for audio files,
 * and adds them as a new library folder.
 */
void Library::importFolderFromDisk() {
  fileChooser = std::make_unique<juce::FileChooser>(
      "Select a folder to import",
      juce::File::getSpecialLocation(juce::File::userHomeDirectory));

  fileChooser->launchAsync(
      juce::FileBrowserComponent::openMode |
          juce::FileBrowserComponent::canSelectDirectories,
      [this](const juce::FileChooser &chooser) {
        auto result = chooser.getResult();
        if (!result.isDirectory())
          return;

        auto childFiles = result.findChildFiles(
            juce::File::TypesOfFileToFind::findFiles, false,
            formatManager.getWildcardForAllFormats());

        if (childFiles.isEmpty())
          return;

        enqueueIngest(childFiles, -1, result.getFileNameWithoutExtension());
      });
}

/**
 * Implementation of removeSelectedTrack method for Library
 *
 * Removes the currently selected track from the current folder.
 */
void Library::removeSelectedTrack() {
  if (selectedFolderIndex < 0 ||
      selectedFolderIndex >= static_cast<int>(trackFolders.size()))
    return;

  if (!playlist.trackIsSelected())
    return;

  auto selectedTrackObj = playlist.getSelectedTrack();
  auto &selectedPlaylist = trackFolders[selectedFolderIndex].second;
  for (auto it = selectedPlaylist.begin(); it != selectedPlaylist.end(); ++it) {
    if (it->identity == selectedTrackObj.identity) {
      selectedPlaylist.erase(it);
      break;
    }
  }
  playlist.setTrackTitles(trackFolders[selectedFolderIndex].second);
  scheduleAsyncSave();
}

//==============================================================================

/**
 * Implementation of queueBpmAnalysis method for Library
 *
 * Queues background BPM analysis for tracks that don't yet have a BPM value.
 * If a track is missing its fileHash (legacy library entry saved before hashing
 * was introduced), the hash is computed on a background thread rather than
 * blocking the message thread.
 */
void Library::queueBpmAnalysis(std::vector<track>& tracks)
{
	DBG("Library::queueBpmAnalysis - " + juce::String(static_cast<int>(tracks.size())) + " tracks");

	// Collect identities of tracks that need a hash computed first (rare:
	// only old library entries persisted before the hashing feature was added).
	std::vector<juce::String> needsHash;
	for (auto& t : tracks)
	{
		if (t.fileHash.isEmpty())
		{
			DBG("  Hash missing for: " + t.title + " (will compute off-thread)");
			needsHash.push_back(t.identity);
		}
	}

	// Queue analysis for tracks whose hash is already known.
	for (auto& t : tracks)
	{
		if (t.bpm <= 0.0 && t.fileHash.isNotEmpty())
		{
			juce::File audioFile = t.url.getLocalFile();
			bpmAnalysisManager.analyzeTrack(audioFile, t.fileHash);
		}
	}

	// For tracks without a hash, compute off-thread and then queue analysis.
	if (!needsHash.empty())
	{
		// Capture data needed off-thread by value.
		struct PendingEntry { juce::String identity; juce::File file; };
		std::vector<PendingEntry> pending;
		for (auto& t : tracks)
		{
			if (t.fileHash.isEmpty())
				pending.push_back({ t.identity, t.url.getLocalFile() });
		}

		juce::WeakReference<Library> weakSelf(this);
		hashPool.addJob([weakSelf, pending = std::move(pending)]() mutable
		{
			auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();
			for (auto& entry : pending)
			{
				if (job != nullptr && job->shouldExit())
					return;
				if (!entry.file.existsAsFile())
					continue;

				const juce::String hash = FileHasher::computeHash(entry.file);
				if (hash.isEmpty())
					continue;

				// Marshal result back to message thread to update the track record.
				juce::MessageManager::callAsync([weakSelf, id = entry.identity,
				                                 file = entry.file, h = hash]()
				{
					auto* self = weakSelf.get();
					if (self == nullptr)
						return;
					for (auto& folder : self->trackFolders)
					{
						for (auto& t : folder.second)
						{
							if (t.identity == id && t.fileHash.isEmpty())
							{
								t.fileHash = h;
								if (t.bpm <= 0.0)
									self->bpmAnalysisManager.analyzeTrack(file, h);
								break;
							}
						}
					}
				});
			}
		});
	}
}

/**
 * Implementation of bpmAnalysisComplete callback for Library
 *
 * Called on the message thread when a background BPM analysis finishes.
 * Updates all tracks with the matching fileHash and coalesces the playlist
 * UI refresh so that rapid back-to-back completions cause only one
 * setTrackTitles() call per message-loop cycle (avoids N UI updates for N
 * tracks analyzed in quick succession).
 */
void Library::analyzeTrackFile(const juce::File& audioFile, const juce::String& fileHash, bool highPriority)
{
	bpmAnalysisManager.analyzeTrack(audioFile, fileHash, highPriority);
}

void Library::bpmAnalysisComplete(const juce::String& fileHash, const BpmResult& result)
{
	const double bpm = result.bpm;
	DBG("Library::bpmAnalysisComplete - hash=" + fileHash + " bpm=" + juce::String(bpm, 2));
	bool updated = false;
	for (auto& folder : trackFolders)
	{
		for (auto& t : folder.second)
		{
			if (t.fileHash == fileHash)
			{
				const double newVal = (bpm > 0.0) ? bpm : -1.0;
				if (t.bpm <= 0.0 && t.bpm != newVal)
				{
					t.bpm = newVal;
					updated = true;
				}
			}
		}
	}

	if (updated)
	{
		scheduleAsyncSave();

		// Coalesce: only post one deferred refresh per message-loop cycle.
		if (!playlistRefreshScheduled &&
		    selectedFolderIndex >= 0 &&
		    selectedFolderIndex < static_cast<int>(trackFolders.size()))
		{
			playlistRefreshScheduled = true;
			juce::WeakReference<Library> weakSelf(this);
			juce::MessageManager::callAsync([weakSelf]()
			{
				auto* self = weakSelf.get();
				if (self == nullptr)
					return;
				self->playlistRefreshScheduled = false;
				if (self->selectedFolderIndex >= 0 &&
				    self->selectedFolderIndex < static_cast<int>(self->trackFolders.size()))
				{
					self->playlist.setTrackTitles(self->trackFolders[self->selectedFolderIndex].second);
				}
			});
		}
	}

	// Plan 08 (H19): notify decks so loaded tracks update immediately.
	if (onBpmAnalysisComplete)
		onBpmAnalysisComplete(fileHash, result);
}

//==============================================================================
// Phase 2 - Off-thread library ingestion

/**
 * Background ingest job. Builds completed track records (probing duration via
 * a thread-local AudioFormatManager, computing FileHasher hash, looking up
 * cached BPM) and streams them back to the message thread in small batches
 * so the UI can update progressively.
 */
class Library::LibraryIngestJob : public juce::ThreadPoolJob
{
public:
	LibraryIngestJob(Library& ownerRef,
	                 juce::Array<juce::File> filesToScan,
	                 juce::String targetFolderIdIn,
	                 juce::String targetFolderNameIn)
		: juce::ThreadPoolJob("LibraryIngest"),
		  ownerWeak(&ownerRef),
		  files(std::move(filesToScan)),
		  targetFolderId(std::move(targetFolderIdIn)),
		  targetFolderName(std::move(targetFolderNameIn))
	{}

	juce::ThreadPoolJob::JobStatus runJob() override
	{
		// Use a thread-local AudioFormatManager: the shared one is not
		// guaranteed thread-safe for concurrent createReaderFor() calls.
		juce::AudioFormatManager localFormatManager;
		localFormatManager.registerBasicFormats();

		auto t = std::time(nullptr);
		auto tm = *std::localtime(&t);
		std::ostringstream oss;
		oss << std::put_time(&tm, "%d-%m-%Y %H-%M-%S");
		const std::string timeString = oss.str();

		std::vector<track> batch;
		const int batchSize     = 8;
		const int totalCount    = files.size();
		int       processedSoFar = 0;
		std::hash<std::string> hasher;

		for (auto& audioFile : files)
		{
			if (shouldExit())
				break;

			++processedSoFar;
			juce::String currentName = audioFile.getFileName();

			std::unique_ptr<juce::AudioFormatReader> reader(
				localFormatManager.createReaderFor(audioFile));
			if (reader == nullptr)
			{
				notifyProgressOnly(processedSoFar, totalCount, currentName);
				continue;
			}

			track t {
				audioFile.getFileNameWithoutExtension(),
				reader->lengthInSamples / reader->sampleRate,
				juce::URL { audioFile }
			};

			size_t h = hasher(
				t.title.toStdString() +
				std::to_string(t.lengthInSeconds) +
				t.url.toString(false).toStdString() +
				std::to_string(processedSoFar) +
				timeString);
			char hashString[64] = "";
			std::snprintf(hashString, sizeof hashString, "%zu", h);
			t.identity = juce::String(hashString);

			t.fileHash = FileHasher::computeHash(audioFile);
			if (t.fileHash.isNotEmpty() && ! TrackDataCache::exists(t.fileHash))
			{
				const juce::String legacyHash = FileHasher::computeLegacyHash(audioFile);
				if (legacyHash.isNotEmpty())
					TrackDataCache::migrateFromLegacyHash(t.fileHash, legacyHash);
			}
			if (t.fileHash.isNotEmpty() && TrackDataCache::exists(t.fileHash))
				t.bpm = TrackDataCache::load(t.fileHash).detectedBpm;

			batch.push_back(std::move(t));

			if (static_cast<int>(batch.size()) >= batchSize)
				flushBatch(batch, processedSoFar, totalCount, currentName, false);
		}

		// Always send a final batch (even if empty) so the UI knows we are done.
		flushBatch(batch, processedSoFar, totalCount, {}, true);
		return jobHasFinished;
	}

private:
	void flushBatch(std::vector<track>& batch,
	                int processed,
	                int total,
	                juce::String currentName,
	                bool isFinal)
	{
		auto weakOwner = ownerWeak;
		auto fid       = targetFolderId;
		auto name      = targetFolderName;
		auto payload   = std::make_shared<std::vector<track>>(std::move(batch));
		batch.clear();

		juce::MessageManager::callAsync([weakOwner, fid, name, payload, processed, total, currentName, isFinal]() {
			if (auto* ownerPtr = weakOwner.get())
				ownerPtr->onIngestBatchReady(fid, name, std::move(*payload),
				                             processed, total, currentName, isFinal);
		});
	}

	void notifyProgressOnly(int processed, int total, juce::String currentName)
	{
		auto weakOwner = ownerWeak;
		juce::MessageManager::callAsync([weakOwner, processed, total, currentName]() {
			auto* ownerPtr = weakOwner.get();
			if (ownerPtr == nullptr)
				return;
			{
				juce::ScopedLock sl(ownerPtr->ingestProgressLock);
				ownerPtr->ingestProgressText = "Importing " + juce::String(processed) + " / "
				                              + juce::String(total) + "  \u2014  " + currentName;
			}
			ownerPtr->ingestListeners.call([](IngestProgressListener& l){ l.ingestProgressChanged(); });
			ownerPtr->refreshIngestProgressUI();
		});
	}

	juce::WeakReference<Library> ownerWeak;
	juce::Array<juce::File>      files;
	juce::String                 targetFolderId;
	juce::String                 targetFolderName;
};

juce::String Library::generateFolderId()
{
	return juce::Uuid().toString();
}

juce::String Library::makeUniqueFolderName(const juce::String& baseName) const
{
	const juce::String trimmed = baseName.trim().isNotEmpty() ? baseName.trim() : juce::String("Imported");
	auto exists = [this](const juce::String& candidate) {
		for (const auto& f : trackFolders)
			if (f.first == candidate)
				return true;
		return false;
	};
	if (! exists(trimmed))
		return trimmed;
	for (int n = 2; n < 10000; ++n)
	{
		const juce::String candidate = trimmed + " (" + juce::String(n) + ")";
		if (! exists(candidate))
			return candidate;
	}
	return trimmed + " (" + juce::Uuid().toString().substring(0, 6) + ")";
}

int Library::findFolderIndexById(const juce::String& folderId) const
{
	if (folderId.isEmpty())
		return -1;
	for (size_t i = 0; i < folderIds.size() && i < trackFolders.size(); ++i)
		if (folderIds[i] == folderId)
			return static_cast<int>(i);
	return -1;
}

void Library::enqueueIngest(juce::Array<juce::File> files,
                            int targetFolderIndex,
                            juce::String newFolderName)
{
	if (files.isEmpty())
		return;

	juce::String targetId;
	juce::String targetName;
	if (targetFolderIndex >= 0 && targetFolderIndex < static_cast<int>(trackFolders.size()))
	{
		while (folderIds.size() < trackFolders.size())
			folderIds.push_back(generateFolderId());
		targetId   = folderIds[(size_t)targetFolderIndex];
		targetName = trackFolders[(size_t)targetFolderIndex].first;
	}
	else
	{
		// New-folder import (M14): assign a permanent unique ID and deduplicated name
		// so two imported folders with the same name stay separate ("House", "House (2)").
		targetId   = generateFolderId();
		targetName = makeUniqueFolderName(newFolderName);
	}

	ingestInFlight.fetch_add(1, std::memory_order_acq_rel);
	ingestActive.store(true, std::memory_order_release);

	{
		juce::ScopedLock sl(ingestProgressLock);
		ingestProgressText = "Importing 0 / " + juce::String(files.size()) + "\u2026";
	}
	ingestListeners.call([](IngestProgressListener& l){ l.ingestProgressChanged(); });

	refreshIngestProgressUI();

	ingestPool.addJob(new LibraryIngestJob(*this, std::move(files),
	                                       std::move(targetId),
	                                       std::move(targetName)),
	                  true);
}

void Library::onIngestBatchReady(juce::String targetFolderId,
                                 juce::String targetFolderName,
                                 std::vector<track> batch,
                                 int processedCount,
                                 int totalCount,
                                 juce::String currentFileName,
                                 bool isFinalBatch)
{
	// Resolve folder by permanent ID; recreate if it was deleted while importing (M14).
	int destIndex = findFolderIndexById(targetFolderId);
	if (destIndex < 0)
	{
		std::pair<juce::String, std::vector<track>> folder;
		folder.first = targetFolderName.isNotEmpty() ? targetFolderName : juce::String("Imported");
		trackFolders.push_back(std::move(folder));
		folderIds.push_back(targetFolderId.isNotEmpty() ? targetFolderId : generateFolderId());
		destIndex = static_cast<int>(trackFolders.size()) - 1;
		selectedFolderIndex = destIndex;
		directoryComponent.updateContent();
		directoryComponent.selectRow(destIndex);
	}

	if (destIndex >= 0 && destIndex < static_cast<int>(trackFolders.size()))
	{
		auto& dest = trackFolders[destIndex].second;
		for (auto& t : batch)
			dest.push_back(std::move(t));

		if (selectedFolderIndex == destIndex)
			playlist.setTrackTitles(dest);
	}

	// Update progress text + notify listeners.
	{
		juce::ScopedLock sl(ingestProgressLock);
		if (isFinalBatch)
			ingestProgressText = {};
		else
			ingestProgressText = "Importing " + juce::String(processedCount) + " / "
			                    + juce::String(totalCount)
			                    + (currentFileName.isNotEmpty()
			                           ? juce::String("  \u2014  ") + currentFileName
			                           : juce::String());
	}
	ingestListeners.call([](IngestProgressListener& l){ l.ingestProgressChanged(); });

	refreshIngestProgressUI();

	if (isFinalBatch)
	{
		auto remaining = ingestInFlight.fetch_sub(1, std::memory_order_acq_rel) - 1;
		if (remaining <= 0)
			ingestActive.store(false, std::memory_order_release);

		// Newly-imported tracks need BPM analysis dispatch (cache lookup + queue).
		if (destIndex >= 0 && destIndex < static_cast<int>(trackFolders.size()))
			queueBpmAnalysis(trackFolders[destIndex].second);

		scheduleAsyncSave();
	}
}

juce::String Library::getIngestProgressText() const
{
	juce::ScopedLock sl(ingestProgressLock);
	return ingestProgressText;
}

void Library::refreshIngestProgressUI()
{
	const auto text = getIngestProgressText();
	ingestProgressBar.setText("  " + text, juce::dontSendNotification);
	ingestProgressBar.setVisible(text.isNotEmpty());
	if (text.isNotEmpty())
		ingestProgressBar.toFront(false);
}

//==============================================================================
// Phase 2.5 - Async XML persistence

void Library::scheduleAsyncSave()
{
	saveDirtyCount.fetch_add(1, std::memory_order_relaxed);

	// Fire data-change listeners (sidebars rendering their own UI). Always
	// dispatched on the message thread.
	notifyLibraryChanged();

	if (saveDebounceTimer == nullptr)
	{
		struct DebTimer : public juce::Timer
		{
			Library* lib;
			explicit DebTimer(Library* l) : lib(l) {}
			void timerCallback() override
			{
				stopTimer();
				lib->flushSaveNow();
			}
		};
		saveDebounceTimer = std::make_unique<DebTimer>(this);
	}

	// Restart the debounce window. Multiple rapid mutations coalesce into
	// a single write 2 s after the last edit.
	saveDebounceTimer->startTimer(2000);
}

void Library::flushSaveNow()
{
	saveDirtyCount.store(0, std::memory_order_relaxed);

	juce::ValueTree tree = buildPersistenceTree();
	juce::String    path = filePath;

	struct SaveJob : public juce::ThreadPoolJob
	{
		juce::ValueTree tree;
		juce::String    path;
		SaveJob(juce::ValueTree t, juce::String p)
			: juce::ThreadPoolJob("LibrarySave"),
			  tree(std::move(t)),
			  path(std::move(p)) {}

		juce::ThreadPoolJob::JobStatus runJob() override
		{
			Library::persistTreeToDisk(tree, path);
			return jobHasFinished;
		}
	};

	savePool.addJob(new SaveJob(std::move(tree), std::move(path)), true);
}

juce::ValueTree Library::buildPersistenceTree() const
{
	juce::ValueTree main(juce::Identifier("main"));
	for (size_t i = 0; i < trackFolders.size(); ++i)
	{
		juce::ValueTree folder(juce::Identifier(std::to_string(i)));
		folder.setProperty(juce::Identifier("name"), trackFolders[i].first, nullptr);
		if (i < folderIds.size() && folderIds[i].isNotEmpty())
			folder.setProperty(juce::Identifier("id"), folderIds[i], nullptr);
		for (size_t j = 0; j < trackFolders[i].second.size(); ++j)
		{
			juce::ValueTree song(juce::Identifier(std::to_string(j)));
			const auto& tr = trackFolders[i].second[j];
			song.setProperty("title", tr.title, nullptr);
			song.setProperty("length", tr.lengthInSeconds, nullptr);
			song.setProperty("url", tr.url.toString(false), nullptr);
			song.setProperty("identity", tr.identity, nullptr);
			song.setProperty("fileHash", tr.fileHash, nullptr);
			song.setProperty("bpm", tr.bpm, nullptr);
			folder.addChild(song, static_cast<int>(j), nullptr);
		}
		main.addChild(folder, static_cast<int>(i), nullptr);
	}
	return main;
}

bool Library::persistTreeToDisk(juce::ValueTree tree, juce::String filePath)
{
	juce::MemoryBlock buf;
	juce::MemoryOutputStream out(buf, false);
	tree.writeToStream(out);
	out.flush();
	if (out.getStatus().failed())
		return false;

	return SafeFileWriter::writeFileSafely(juce::File(filePath), buf.getData(), buf.getSize());
}

//==============================================================================
// Public read accessors and mutators used by per-deck sidebars.

juce::String Library::getFolderName(int folderIndex) const
{
if (folderIndex < 0 || folderIndex >= (int) trackFolders.size())
return {};
return trackFolders[(size_t) folderIndex].first;
}

int Library::getNumTracksInFolder(int folderIndex) const
{
if (folderIndex < 0 || folderIndex >= (int) trackFolders.size())
return 0;
return (int) trackFolders[(size_t) folderIndex].second.size();
}

track Library::getTrack(int folderIndex, int trackIndex) const
{
if (folderIndex < 0 || folderIndex >= (int) trackFolders.size())
return {};
const auto& tracks = trackFolders[(size_t) folderIndex].second;
if (trackIndex < 0 || trackIndex >= (int) tracks.size())
return {};
return tracks[(size_t) trackIndex];
}

void Library::setActiveFolder(int folderIndex)
{
if (folderIndex < 0 || folderIndex >= (int) trackFolders.size())
return;
selectedFolderIndex = folderIndex;
playlist.setTrackTitles(trackFolders[(size_t) folderIndex].second);
}

void Library::removeTrackAt(int folderIndex, int trackIndex)
{
if (folderIndex < 0 || folderIndex >= (int) trackFolders.size())
return;
auto& tracks = trackFolders[(size_t) folderIndex].second;
if (trackIndex < 0 || trackIndex >= (int) tracks.size())
return;
tracks.erase(tracks.begin() + trackIndex);
if (selectedFolderIndex == folderIndex)
playlist.setTrackTitles(tracks);
scheduleAsyncSave();
}

void Library::notifyLibraryChanged()
{
auto fire = [this]() { listeners.call([](Listener& l) { l.libraryChanged(); }); };
if (juce::MessageManager::getInstance()->isThisTheMessageThread())
fire();
else
juce::MessageManager::callAsync(std::move(fire));
}
