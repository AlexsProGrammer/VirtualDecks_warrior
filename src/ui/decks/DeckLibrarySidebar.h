#pragma once

#include <JuceHeader.h>
#include "../../core/data/Library.h"
#include "../../core/data/Track.h"
#include <unordered_set>
#include <vector>

//==============================================================================

/**
 * Pure filtering & sorting helpers for the library track view.
 * Exposed in a namespace so unit tests can exercise 5,000-track search/sort/
 * selection preservation without constructing JUCE GUI widgets.
 */
namespace LibraryViewModel
{
	struct Entry
	{
		int folderIndex = -1;
		int trackIndex  = -1;
		juce::String folderName;
		track data;
	};

	/// Multi-word AND match across title, artist, album, genre, key, and folder name.
	bool matchesQuery(const Entry& entry, const juce::StringArray& lowerTokens);

	/// Split a search string into lower-cased non-empty whitespace tokens.
	juce::StringArray tokenizeQuery(const juce::String& query);

	/// True if trackBpm is within +/-6% of refBpm (also matches half/double tempo).
	bool matchesTempoFilter(double trackBpm, double refBpm, double tolerance = 0.06);

	/// Sort entries in-place by TableListBox column ID (1..8).
	void sortEntries(std::vector<Entry>& entries, int columnId, bool forwards);

	/// Find row index matching the given identity, or -1 if absent.
	int findRowByIdentity(const std::vector<Entry>& entries, const juce::String& identity);
}

//==============================================================================

/**
 * Slide-in sidebar panel opened over the target deck (deck 1 left, deck 2 right)
 * so the mixer and the other playing deck stay visible while browsing.
 *
 * Implements Plan 11 (H33, H38, M15, M23):
 * - No longer its own DragAndDropContainer; MainComponent owns dragging so
 *   library drags can reach DeckQueue.
 * - Always derives the selected row from trackList.getSelectedRow() and restores
 *   selection by track identity across search/sort/library changes.
 * - Multi-word search across title/artist/album/genre/key/folder with
 *   "This folder / Everywhere" scope and "±6% BPM" tempo match filter.
 * - Sortable columns persisted via AppSettings.
 * - Import progress strip with Cancel button (Library::IngestProgressListener).
 * - Session markers (loaded now, played this session, cues available) and
 *   missing-file greying with "Locate…".
 */
class DeckLibrarySidebar : public juce::Component,
                           public juce::TableListBoxModel,
                           public juce::TextEditor::Listener,
                           public juce::Button::Listener,
                           public Library::Listener,
                           public Library::IngestProgressListener
{
public:
	//==============================================================================

	using TrackCallback = std::function<void(const track&)>;
	using VoidCallback  = std::function<void()>;

	DeckLibrarySidebar(Library& libraryRef,
	                   juce::Colour themeColour,
	                   int deckIndex,
	                   TrackCallback onLoadIn,
	                   TrackCallback onAddToQueueIn,
	                   VoidCallback onCloseIn);

	~DeckLibrarySidebar() override;

	//==============================================================================
	// juce::Component

	void paint(juce::Graphics& g) override;
	void resized() override;
	bool keyPressed(const juce::KeyPress& key) override;

	//==============================================================================
	// Track list (juce::TableListBoxModel)

	int  getNumRows() override;
	void paintRowBackground(juce::Graphics& g, int rowNumber, int width, int height,
	                        bool rowIsSelected) override;
	void paintCell(juce::Graphics& g, int rowNumber, int columnId, int width,
	               int height, bool rowIsSelected) override;
	void cellClicked(int rowNumber, int columnId, const juce::MouseEvent& e) override;
	void cellDoubleClicked(int rowNumber, int columnId, const juce::MouseEvent&) override;
	void selectedRowsChanged(int lastRowSelected) override;
	void sortOrderChanged(int newSortColumnId, bool isForwards) override;
	juce::var getDragSourceDescription(const juce::SparseSet<int>& rowsToDescribe) override;

	//==============================================================================

	void buttonClicked(juce::Button* button) override;
	void textEditorTextChanged(juce::TextEditor& editor) override;

	//==============================================================================
	// Library listeners

	void libraryChanged() override;
	void ingestProgressChanged() override;

	//==============================================================================
	// Host callbacks & live deck status (Plan 11, H33 / H38)

	/// Update the mini transport strip for the covered deck.
	void updateCoveredDeckStatus(bool isPlaying, const juce::String& timeText);

	/// Wire mini transport strip buttons (Play, CUE) to the covered deck.
	VoidCallback onDeckPlayToggle;
	VoidCallback onDeckCueTrigger;

	/// Host hook returning reference BPM for the "±6% BPM" filter.
	std::function<double()> getReferenceBpm;

	/// Host hook returning currently loaded track identity/hash and played hashes.
	void setSessionMarkers(const juce::String& loadedIdentity1,
	                       const juce::String& loadedIdentity2,
	                       const std::unordered_set<std::string>& playedHashes);

	/// Host hook for Ctrl+Z undo.
	VoidCallback onUndoRequested;

	//==============================================================================
	// Keyboard navigation helpers

	void moveSelection(int delta);
	void focusSearch();
	bool loadSelectedTrack();
	bool getSelectedTrack(track& out) const;
	void removeSelectedTrackWithConfirm();

private:
	//==============================================================================

	Library& library;
	juce::Colour theme;
	int deckIndex;

	TrackCallback onLoad;
	TrackCallback onAddToQueue;
	VoidCallback  onClose;

	//==============================================================================
	// UI children

	juce::Label          titleLabel;
	juce::DrawableButton closeBtn { "close", juce::DrawableButton::ImageFitted };

	// Mini transport bar so the covered deck stays controllable while browsing (H33).
	juce::TextButton miniPlayBtn { "PLAY" };
	juce::TextButton miniCueBtn  { "CUE" };
	juce::Label      miniTimeLabel { "miniTime", "00:00" };

	struct FolderListModel : public juce::ListBoxModel
	{
		DeckLibrarySidebar& owner;
		explicit FolderListModel(DeckLibrarySidebar& o) : owner(o) {}
		int  getNumRows() override;
		void paintListBoxItem(int rowNumber, juce::Graphics& g,
		                      int width, int height, bool rowIsSelected) override;
		void listBoxItemClicked(int row, const juce::MouseEvent&) override;
	};
	FolderListModel folderListModel { *this };

	juce::ListBox    folderList;
	juce::TextButton addFolderBtn    { "+" };
	juce::TextButton renameFolderBtn { juce::CharPointer_UTF8("\xe2\x9c\x8e") };
	juce::TextButton removeFolderBtn { juce::CharPointer_UTF8("\xe2\x88\x92") };
	juce::TextButton importFolderBtn { juce::CharPointer_UTF8("\xe2\xac\x87") };

	juce::TextEditor   searchEditor;
	juce::ToggleButton scopeToggle { "All" };
	juce::ToggleButton tempoFilterToggle { juce::CharPointer_UTF8("\xc2\xb1" "6%") };

	juce::TableListBox trackList;
	juce::TextButton addFilesBtn    { "+" };
	juce::TextButton removeTrackBtn { juce::CharPointer_UTF8("\xe2\x88\x92") };

	// Import progress strip with Cancel button (Plan 11, H38).
	juce::Label      ingestProgressLabel;
	juce::TextButton cancelIngestBtn { "Cancel" };

	juce::TextButton loadBtn  { "LOAD" };
	juce::TextButton queueBtn { "ADD TO QUEUE" };

	std::unique_ptr<juce::FileChooser> locateChooser;

	//==============================================================================

	juce::Rectangle<int> contentBounds() const;

	int selectedFolder = -1;
	juce::String lastSelectedIdentity;
	juce::String searchQuery;
	bool searchEverywhere = false;
	bool tempoFilterActive = false;
	int  sortColumnId = 0;
	bool sortForwards = true;

	std::vector<LibraryViewModel::Entry> visibleEntries;

	// Session markers for visual badges in the Title column.
	juce::String loadedId1;
	juce::String loadedId2;
	std::unordered_set<std::string> playedHashSet;

	void rebuildFilter();
	void refreshLists();
	void restoreSelectionByIdentity();
	void promptLocateMissingTrack(int folderIdx, int trackIdx);

	bool entryForRow(int row, LibraryViewModel::Entry& out) const;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeckLibrarySidebar)
};
