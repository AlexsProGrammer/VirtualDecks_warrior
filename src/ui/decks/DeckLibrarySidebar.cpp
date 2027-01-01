#include "../../utilities/UIConstants.h"
#include "../settings/CustomLookAndFeel.h"
#include "../../core/data/AppSettings.h"
#include "DeckLibrarySidebar.h"
#include <algorithm>
#include <cmath>

//==============================================================================
// LibraryViewModel (pure helpers testable without GUI)

namespace LibraryViewModel
{
	juce::StringArray tokenizeQuery(const juce::String& query)
	{
		juce::StringArray raw = juce::StringArray::fromTokens(query.toLowerCase(), " \t", "");
		raw.removeEmptyStrings();
		return raw;
	}

	bool matchesQuery(const Entry& entry, const juce::StringArray& lowerTokens)
	{
		if (lowerTokens.isEmpty())
			return true;

		const juce::String haystack = (entry.data.title + " "
		                             + entry.data.artist + " "
		                             + entry.data.album + " "
		                             + entry.data.genre + " "
		                             + entry.data.key + " "
		                             + entry.folderName).toLowerCase();

		for (const auto& token : lowerTokens)
			if (! haystack.contains(token))
				return false;
		return true;
	}

	bool matchesTempoFilter(double trackBpm, double refBpm, double tolerance)
	{
		if (refBpm <= 0.0 || trackBpm <= 0.0)
			return false;
		const double ratio1 = std::abs(trackBpm - refBpm) / refBpm;
		const double ratioHalf = std::abs(trackBpm * 2.0 - refBpm) / refBpm;
		const double ratioDouble = std::abs(trackBpm * 0.5 - refBpm) / refBpm;
		return ratio1 <= tolerance || ratioHalf <= tolerance || ratioDouble <= tolerance;
	}

	void sortEntries(std::vector<Entry>& entries, int columnId, bool forwards)
	{
		if (columnId <= 0 || entries.size() <= 1)
			return;

		auto cmpStr = [forwards](const juce::String& a, const juce::String& b) {
			const int c = a.compareIgnoreCase(b);
			return forwards ? (c < 0) : (c > 0);
		};
		auto cmpNum = [forwards](double a, double b) {
			return forwards ? (a < b) : (a > b);
		};

		std::stable_sort(entries.begin(), entries.end(),
			[columnId, &cmpStr, &cmpNum](const Entry& a, const Entry& b) {
				switch (columnId)
				{
					case 1: return cmpStr(a.data.title, b.data.title);
					case 2: return cmpStr(a.data.artist, b.data.artist);
					case 3: return cmpStr(a.data.album, b.data.album);
					case 4: return cmpStr(a.data.genre, b.data.genre);
					case 5: return cmpStr(a.data.key, b.data.key);
					case 6: return cmpNum(a.data.lengthInSeconds, b.data.lengthInSeconds);
					case 7: return cmpNum(a.data.bpm, b.data.bpm);
					case 8: return cmpStr(a.folderName, b.folderName);
					default: return false;
				}
			});
	}

	int findRowByIdentity(const std::vector<Entry>& entries, const juce::String& identity)
	{
		if (identity.isEmpty())
			return -1;
		for (size_t i = 0; i < entries.size(); ++i)
			if (entries[i].data.identity == identity)
				return (int) i;
		return -1;
	}
} // namespace LibraryViewModel

//==============================================================================

DeckLibrarySidebar::DeckLibrarySidebar(Library& libraryRef,
                                       juce::Colour themeColour,
                                       int deckIndexIn,
                                       TrackCallback onLoadIn,
                                       TrackCallback onAddToQueueIn,
                                       VoidCallback onCloseIn)
	: library(libraryRef),
	  theme(themeColour),
	  deckIndex(deckIndexIn),
	  onLoad(std::move(onLoadIn)),
	  onAddToQueue(std::move(onAddToQueueIn)),
	  onClose(std::move(onCloseIn)),
	  titleLabel("title", "Deck " + juce::String(deckIndexIn + 1) + " - Library")
{
	setOpaque(false);
	setWantsKeyboardFocus(true);

	// Title + close
	titleLabel.setJustificationType(juce::Justification::centredLeft);
	titleLabel.setColour(juce::Label::textColourId, theme);
	titleLabel.setFont(juce::Font(juce::FontOptions{ 16.0f }).boldened());
	addAndMakeVisible(titleLabel);

	closeBtn.setImages(CustomLookAndFeel::loadIcon(BinaryData::iconClose_svg,
	                                               juce::Colours::white).get());
	closeBtn.setColour(juce::DrawableButton::backgroundColourId, juce::Colours::transparentBlack);
	closeBtn.setColour(juce::DrawableButton::backgroundOnColourId, juce::Colours::transparentBlack);
	closeBtn.setTooltip("Close library panel (Esc)");
	closeBtn.addListener(this);
	addAndMakeVisible(closeBtn);

	// Mini transport controls for the covered deck (Plan 11, H33).
	for (auto* b : { &miniPlayBtn, &miniCueBtn })
	{
		b->addListener(this);
		b->setColour(juce::TextButton::buttonColourId, UI::bgCard);
		b->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
		addAndMakeVisible(*b);
	}
	miniPlayBtn.setTooltip("Play / Pause covered deck");
	miniCueBtn.setTooltip("CUE covered deck");
	miniTimeLabel.setFont(juce::Font(juce::FontOptions{ 13.0f }).boldened());
	miniTimeLabel.setColour(juce::Label::textColourId, juce::Colours::white);
	miniTimeLabel.setJustificationType(juce::Justification::centredRight);
	addAndMakeVisible(miniTimeLabel);

	// Folder list
	folderList.setModel(&folderListModel);
	folderList.setRowHeight(26);
	folderList.setColour(juce::ListBox::backgroundColourId, UI::bgRoot.darker(0.2f));
	folderList.setColour(juce::ListBox::outlineColourId,    UI::bgCard);
	folderList.setOutlineThickness(1);
	addAndMakeVisible(folderList);

	addFolderBtn   .setTooltip("Add folder");
	renameFolderBtn.setTooltip("Rename folder");
	removeFolderBtn.setTooltip("Remove folder");
	importFolderBtn.setTooltip("Import folder from disk");
	addFilesBtn    .setTooltip("Add files to folder");
	removeTrackBtn .setTooltip("Remove selected track (Undo with Ctrl+Z)");

	for (auto* b : { &addFolderBtn, &renameFolderBtn, &removeFolderBtn, &importFolderBtn,
	                 &addFilesBtn, &removeTrackBtn, &loadBtn, &queueBtn })
	{
		b->addListener(this);
		b->setColour(juce::TextButton::buttonColourId, UI::bgCard);
		b->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
		addAndMakeVisible(*b);
	}

	loadBtn.setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.9f));
	loadBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
	loadBtn.setTooltip("Load selected track (Enter)");
	queueBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
	queueBtn.setColour(juce::TextButton::textColourOffId, theme.brighter(0.2f));
	queueBtn.setTooltip("Add selected track to queue (Ctrl+Enter)");

	// Search bar + scope + tempo filter
	searchEditor.setTextToShowWhenEmpty("Search title, artist, folder...", juce::Colours::grey);
	searchEditor.setColour(juce::TextEditor::backgroundColourId, UI::bgRoot.darker(0.2f));
	searchEditor.setColour(juce::TextEditor::outlineColourId, UI::bgCard);
	searchEditor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
	searchEditor.addListener(this);
	addAndMakeVisible(searchEditor);

	searchEverywhere = AppSettings::loadLibrarySearchScopeAll();
	scopeToggle.setToggleState(searchEverywhere, juce::dontSendNotification);
	scopeToggle.setTooltip("Toggle search scope: current folder vs everywhere");
	scopeToggle.setColour(juce::ToggleButton::textColourId, juce::Colours::lightgrey);
	scopeToggle.addListener(this);
	addAndMakeVisible(scopeToggle);

	tempoFilterToggle.setTooltip("Filter tracks within +/-6% BPM of the playing deck");
	tempoFilterToggle.setColour(juce::ToggleButton::textColourId, theme.brighter(0.2f));
	tempoFilterToggle.addListener(this);
	addAndMakeVisible(tempoFilterToggle);

	// Track table with sortable tag columns (Plan 11, H38).
	trackList.setModel(this);
	trackList.setColour(juce::ListBox::backgroundColourId, UI::bgRoot.darker(0.2f));
	trackList.setColour(juce::ListBox::outlineColourId,    UI::bgCard);
	trackList.setOutlineThickness(1);
	trackList.setRowHeight(24);
	trackList.setWantsKeyboardFocus(true);
	auto& header = trackList.getHeader();
	const int colFlags = juce::TableHeaderComponent::defaultFlags;
	header.addColumn("Title",  1, 180, 70, -1,  colFlags);
	header.addColumn("Artist", 2, 110, 50, 260, colFlags);
	header.addColumn("Album",  3,  90, 40, 220, colFlags | juce::TableHeaderComponent::notSortable);
	header.addColumn("Genre",  4,  70, 40, 180, colFlags);
	header.addColumn("Key",    5,  46, 32,  80, colFlags);
	header.addColumn("Length", 6,  54, 40,  90, colFlags);
	header.addColumn("BPM",    7,  48, 34,  80, colFlags);
	header.addColumn("Folder", 8,  80, 40, 200, colFlags);
	header.setColumnVisible(3, false); // Album hidden by default on narrow decks; user can toggle in header.
	header.setColumnVisible(8, searchEverywhere);
	addAndMakeVisible(trackList);

	// Restore persisted sort order.
	sortColumnId = AppSettings::loadLibrarySortColumn();
	sortForwards = AppSettings::loadLibrarySortForwards();
	if (sortColumnId > 0)
		header.setSortColumnId(sortColumnId, sortForwards);

	// Import progress bar + Cancel button (Plan 11, H38).
	ingestProgressLabel.setJustificationType(juce::Justification::centredLeft);
	ingestProgressLabel.setColour(juce::Label::backgroundColourId, UI::bgElevated);
	ingestProgressLabel.setColour(juce::Label::textColourId, juce::Colours::white);
	ingestProgressLabel.setFont(juce::Font(juce::FontOptions{ 11.5f }));
	ingestProgressLabel.setVisible(false);
	addAndMakeVisible(ingestProgressLabel);

	cancelIngestBtn.setColour(juce::TextButton::buttonColourId, UI::accentWarning.withAlpha(0.85f));
	cancelIngestBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
	cancelIngestBtn.addListener(this);
	cancelIngestBtn.setVisible(false);
	addAndMakeVisible(cancelIngestBtn);

	library.addListener(this);
	library.addIngestProgressListener(this);

	if (library.getNumFolders() > 0)
		selectedFolder = 0;
	rebuildFilter();
	refreshLists();
	ingestProgressChanged();
}

DeckLibrarySidebar::~DeckLibrarySidebar()
{
	library.removeIngestProgressListener(this);
	library.removeListener(this);
}

//==============================================================================

void DeckLibrarySidebar::paint(juce::Graphics& g)
{
	auto content = contentBounds().toFloat();

	CustomLookAndFeel::paintPanelBackground(g, content, true, UI::kPanelRadius);

	// Plan 11 (H33): accent stripe sits on the inner edge facing the mixer.
	// Deck 0 (left side) -> inner edge is RIGHT; Deck 1 (right side) -> inner edge is LEFT.
	const float stripW = 3.0f;
	const float stripX = (deckIndex == 0) ? (content.getRight() - stripW)
	                                      : content.getX();
	g.setColour(theme);
	g.fillRect(juce::Rectangle<float>(stripX, content.getY() + 6.0f,
	                                  stripW, content.getHeight() - 12.0f));
}

juce::Rectangle<int> DeckLibrarySidebar::contentBounds() const
{
	auto r = getLocalBounds();
	// Plan 11 (H33): reserve outer edge clearance matching the deck position.
	const int stripClear = 4;
	if (deckIndex == 0)
		r.removeFromRight(stripClear);
	else
		r.removeFromLeft(stripClear);
	return r;
}

void DeckLibrarySidebar::resized()
{
	auto r = contentBounds().reduced(8);

	if (deckIndex == 0) r.removeFromRight(5);
	else                r.removeFromLeft(5);

	// Header row: title + close
	auto header = r.removeFromTop(26);
	closeBtn.setBounds(header.removeFromRight(26));
	header.removeFromRight(4);
	titleLabel.setBounds(header);

	r.removeFromTop(4);

	// Mini transport bar (Play, CUE, Time) for the covered deck.
	auto miniRow = r.removeFromTop(26);
	miniPlayBtn.setBounds(miniRow.removeFromLeft(54));
	miniRow.removeFromLeft(4);
	miniCueBtn.setBounds(miniRow.removeFromLeft(50));
	miniTimeLabel.setBounds(miniRow);

	r.removeFromTop(6);

	// Bottom action bar
	auto actionBar = r.removeFromBottom(34);
	loadBtn .setBounds(actionBar.removeFromLeft(actionBar.getWidth() / 2).reduced(2));
	queueBtn.setBounds(actionBar.reduced(2));

	r.removeFromBottom(4);

	// Import progress bar (only takes space when visible).
	if (ingestProgressLabel.isVisible())
	{
		auto progRow = r.removeFromBottom(24);
		cancelIngestBtn.setBounds(progRow.removeFromRight(58));
		progRow.removeFromRight(4);
		ingestProgressLabel.setBounds(progRow);
		r.removeFromBottom(4);
	}

	// Folder section: top ~32% of remaining area.
	int folderHeight = juce::jmax(100, r.getHeight() * 32 / 100);
	auto folderArea = r.removeFromTop(folderHeight);

	auto folderBtns = folderArea.removeFromBottom(26);
	{
		juce::FlexBox fb;
		fb.flexDirection = juce::FlexBox::Direction::row;
		for (auto* b : { &addFolderBtn, &renameFolderBtn, &removeFolderBtn, &importFolderBtn })
			fb.items.add(juce::FlexItem(*b).withFlex(1.0f).withMargin({ 0, 2, 0, 2 }));
		fb.performLayout(folderBtns.toFloat());
	}
	folderList.setBounds(folderArea);

	r.removeFromTop(6);

	// Search bar + scope + tempo match toggle
	auto searchRow = r.removeFromTop(24);
	tempoFilterToggle.setBounds(searchRow.removeFromRight(54));
	scopeToggle.setBounds(searchRow.removeFromRight(46));
	searchRow.removeFromRight(4);
	searchEditor.setBounds(searchRow);
	r.removeFromTop(4);

	// Track buttons below the table
	auto trackBtns = r.removeFromBottom(26);
	{
		juce::FlexBox fb;
		fb.flexDirection = juce::FlexBox::Direction::row;
		for (auto* b : { &addFilesBtn, &removeTrackBtn })
			fb.items.add(juce::FlexItem(*b).withFlex(1.0f).withMargin({ 0, 2, 0, 2 }));
		fb.performLayout(trackBtns.toFloat());
	}

	trackList.setBounds(r);
}

bool DeckLibrarySidebar::keyPressed(const juce::KeyPress& key)
{
	if (key == juce::KeyPress::escapeKey)
	{
		if (onClose) onClose();
		return true;
	}
	if (key == juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0))
	{
		if (onUndoRequested)
			onUndoRequested();
		else
			library.undo();
		return true;
	}
	if (key == juce::KeyPress::returnKey)
	{
		if (key.getModifiers().isCommandDown() || key.getModifiers().isCtrlDown())
		{
			track t;
			if (getSelectedTrack(t) && onAddToQueue)
				onAddToQueue(t);
			return true;
		}
		return loadSelectedTrack();
	}
	return false;
}

//==============================================================================
// Folder list

int DeckLibrarySidebar::FolderListModel::getNumRows()
{
	return owner.library.getNumFolders();
}

void DeckLibrarySidebar::FolderListModel::paintListBoxItem(int rowNumber, juce::Graphics& g,
                                                            int width, int height, bool rowIsSelected)
{
	auto& lib = owner.library;
	auto  th  = owner.theme;
	if (rowNumber < 0 || rowNumber >= lib.getNumFolders())
		return;

	if (rowIsSelected)
		g.fillAll(th.withAlpha(0.35f));
	else if (rowNumber == owner.selectedFolder)
		g.fillAll(th.withAlpha(0.18f));

	if (rowIsSelected || rowNumber == owner.selectedFolder)
	{
		g.setColour(th);
		g.fillRect(0, 4, 2, height - 8);
	}

	auto name  = lib.getFolderName(rowNumber);
	auto count = lib.getNumTracksInFolder(rowNumber);

	g.setColour(juce::Colours::white);
	g.setFont(12.5f);
	g.drawText(name, 10, 0, width - 52, height, juce::Justification::centredLeft, true);

	juce::Rectangle<int> pill(width - 36, height / 2 - 8, 30, 16);
	g.setColour(th.withAlpha(0.25f));
	g.fillRoundedRectangle(pill.toFloat(), 8.0f);
	g.setColour(th.brighter(0.3f));
	g.setFont(10.5f);
	g.drawText(juce::String(count), pill, juce::Justification::centred);
}

void DeckLibrarySidebar::FolderListModel::listBoxItemClicked(int row, const juce::MouseEvent&)
{
	if (row < 0 || row >= owner.library.getNumFolders())
		return;
	owner.selectedFolder = row;
	owner.library.setActiveFolder(row);
	owner.rebuildFilter();
	owner.refreshLists();
	owner.library.checkMissingFilesInBackground(row);
}

//==============================================================================
// Track list

int DeckLibrarySidebar::getNumRows()
{
	return (int) visibleEntries.size();
}

void DeckLibrarySidebar::paintRowBackground(juce::Graphics& g, int rowNumber,
                                            int /*width*/, int height, bool rowIsSelected)
{
	if (rowIsSelected)
	{
		g.fillAll(theme.withAlpha(0.28f));
		g.setColour(theme);
		g.fillRect(0, 0, 2, height);
	}
	else if ((rowNumber & 1) == 0)
		g.fillAll(UI::bgElevated);
	else
		g.fillAll(juce::Colours::transparentBlack);
}

void DeckLibrarySidebar::paintCell(juce::Graphics& g, int rowNumber, int columnId,
                                   int width, int height, bool /*rowIsSelected*/)
{
	LibraryViewModel::Entry entry;
	if (! entryForRow(rowNumber, entry))
		return;

	const auto& t = entry.data;
	const bool isMissing = t.fileMissing;
	g.setFont(12.0f);

	juce::String text;
	juce::Justification just = juce::Justification::centredLeft;
	juce::Colour colour = isMissing ? juce::Colours::grey : juce::Colours::white;

	switch (columnId)
	{
		case 1:
		{
			juce::String prefix;
			const bool isLoadedNow = t.identity.isNotEmpty() && (t.identity == loadedId1 || t.identity == loadedId2);
			const bool wasPlayed   = t.fileHash.isNotEmpty() && playedHashSet.count(t.fileHash.toStdString()) > 0;
			const bool hasCues     = Library::hasCachedTrackData(t.fileHash);
			if (isLoadedNow)      prefix += juce::String::fromUTF8("\xe2\x97\x8f "); // ●
			else if (wasPlayed)   prefix += juce::String::fromUTF8("\xe2\x9c\x93 "); // ✓
			if (hasCues)          prefix += juce::String::fromUTF8("\xe2\x97\x86 "); // ◆
			if (isMissing)        prefix  = "[?] ";

			text = prefix + t.title;
			colour = isMissing ? juce::Colours::grey
			       : isLoadedNow ? theme.brighter(0.3f)
			       : juce::Colours::white;
			break;
		}
		case 2: text = t.artist; colour = isMissing ? juce::Colours::grey : juce::Colours::lightgrey; break;
		case 3: text = t.album;  colour = isMissing ? juce::Colours::grey : juce::Colours::lightgrey; break;
		case 4: text = t.genre;  colour = isMissing ? juce::Colours::grey : juce::Colours::lightgrey; break;
		case 5: text = t.key;    colour = isMissing ? juce::Colours::grey : juce::Colours::lightgrey; break;
		case 6:
			text = juce::String(track::getLengthString(t.lengthInSeconds));
			colour = isMissing ? juce::Colours::grey : juce::Colours::lightgrey;
			break;
		case 7:
			text = t.bpm > 0.0 ? juce::String(t.bpm, 1) : juce::String("-");
			colour = isMissing ? juce::Colours::grey
			       : (t.bpm > 0.0 ? theme.withAlpha(0.85f) : juce::Colours::grey);
			just = juce::Justification::centredRight;
			break;
		case 8:
			text = entry.folderName;
			colour = juce::Colours::grey;
			break;
		default:
			break;
	}

	g.setColour(colour);
	g.drawText(text, 4, 0, width - 8, height, just, true);
}

void DeckLibrarySidebar::selectedRowsChanged(int lastRowSelected)
{
	LibraryViewModel::Entry entry;
	if (entryForRow(lastRowSelected, entry))
		lastSelectedIdentity = entry.data.identity;
	else
		lastSelectedIdentity.clear();
}

void DeckLibrarySidebar::sortOrderChanged(int newSortColumnId, bool isForwards)
{
	sortColumnId = newSortColumnId;
	sortForwards = isForwards;
	AppSettings::saveLibrarySortColumn(sortColumnId);
	AppSettings::saveLibrarySortForwards(sortForwards);

	rebuildFilter();
	trackList.updateContent();
	restoreSelectionByIdentity();
	trackList.repaint();
}

void DeckLibrarySidebar::cellClicked(int rowNumber, int /*columnId*/, const juce::MouseEvent& e)
{
	LibraryViewModel::Entry entry;
	if (! entryForRow(rowNumber, entry))
		return;

	lastSelectedIdentity = entry.data.identity;

	if (e.mods.isPopupMenu())
	{
		// Plan 11 (H38): remember identity, not row position.
		const juce::String identity = entry.data.identity;
		const bool missing = entry.data.fileMissing;
		juce::Component::SafePointer<DeckLibrarySidebar> safe(this);

		juce::PopupMenu menu;
		menu.addItem(1, "Load to deck", !missing);
		menu.addItem(2, "Add to queue", !missing);
		if (missing)
			menu.addItem(4, juce::CharPointer_UTF8("Locate\xe2\x80\xa6"));
		menu.addSeparator();
		menu.addItem(3, "Remove track");

		menu.showMenuAsync(juce::PopupMenu::Options(),
			[safe, identity](int result)
			{
				auto* self = safe.getComponent();
				if (self == nullptr)
					return;

				int fi = -1, ti = -1;
				if (! self->library.findTrackByIdentity(identity, fi, ti))
					return;
				const track trk = self->library.getTrack(fi, ti);

				if (result == 1)      { if (self->onLoad)       self->onLoad(trk); }
				else if (result == 2) { if (self->onAddToQueue) self->onAddToQueue(trk); }
				else if (result == 3) { self->library.removeTrackWithUndo(fi, ti); }
				else if (result == 4) { self->promptLocateMissingTrack(fi, ti); }
			});
	}
}

void DeckLibrarySidebar::cellDoubleClicked(int rowNumber, int /*columnId*/, const juce::MouseEvent&)
{
	LibraryViewModel::Entry entry;
	if (! entryForRow(rowNumber, entry))
		return;
	if (entry.data.fileMissing)
	{
		int fi = -1, ti = -1;
		if (library.findTrackByIdentity(entry.data.identity, fi, ti))
			promptLocateMissingTrack(fi, ti);
		return;
	}
	if (onLoad)
		onLoad(entry.data);
}

juce::var DeckLibrarySidebar::getDragSourceDescription(const juce::SparseSet<int>& rowsToDescribe)
{
	if (rowsToDescribe.isEmpty())
		return {};
	LibraryViewModel::Entry entry;
	if (! entryForRow(rowsToDescribe[0], entry))
		return {};
	// Encode "folderIdx|trackIdx|identity" so receivers can resolve by identity.
	return juce::String(entry.folderIndex) + "|" + juce::String(entry.trackIndex) + "|" + entry.data.identity;
}

//==============================================================================

void DeckLibrarySidebar::buttonClicked(juce::Button* button)
{
	if (button == &closeBtn)
	{
		if (onClose) onClose();
		return;
	}
	if (button == &miniPlayBtn)
	{
		if (onDeckPlayToggle) onDeckPlayToggle();
		return;
	}
	if (button == &miniCueBtn)
	{
		if (onDeckCueTrigger) onDeckCueTrigger();
		return;
	}
	if (button == &cancelIngestBtn)
	{
		library.cancelCurrentIngest();
		return;
	}
	if (button == &scopeToggle)
	{
		searchEverywhere = scopeToggle.getToggleState();
		AppSettings::saveLibrarySearchScopeAll(searchEverywhere);
		trackList.getHeader().setColumnVisible(8, searchEverywhere);
		rebuildFilter();
		trackList.updateContent();
		restoreSelectionByIdentity();
		trackList.repaint();
		return;
	}
	if (button == &tempoFilterToggle)
	{
		tempoFilterActive = tempoFilterToggle.getToggleState();
		rebuildFilter();
		trackList.updateContent();
		restoreSelectionByIdentity();
		trackList.repaint();
		return;
	}

	if (button == &addFolderBtn)    { library.addFolder();            return; }
	if (button == &importFolderBtn) { library.importFolderFromDisk(); return; }

	if (selectedFolder >= 0)
		library.setActiveFolder(selectedFolder);

	if (button == &renameFolderBtn) { library.renameFolder(); return; }
	if (button == &removeFolderBtn)
	{
		if (selectedFolder >= 0)
			library.removeFolderWithConfirm(selectedFolder, this);
		return;
	}
	if (button == &addFilesBtn)     { library.addFilesToFolder(); return; }

	if (button == &removeTrackBtn)
	{
		LibraryViewModel::Entry entry;
		if (entryForRow(trackList.getSelectedRow(), entry))
		{
			int fi = -1, ti = -1;
			if (library.findTrackByIdentity(entry.data.identity, fi, ti))
				library.removeTrackWithUndo(fi, ti);
		}
		return;
	}

	if (button == &loadBtn)
	{
		loadSelectedTrack();
		return;
	}

	if (button == &queueBtn)
	{
		track t;
		if (getSelectedTrack(t) && onAddToQueue)
			onAddToQueue(t);
		return;
	}
}

void DeckLibrarySidebar::textEditorTextChanged(juce::TextEditor& editor)
{
	if (&editor != &searchEditor)
		return;
	searchQuery = editor.getText();
	rebuildFilter();
	trackList.updateContent();
	restoreSelectionByIdentity();
	trackList.repaint();
}

//==============================================================================

void DeckLibrarySidebar::libraryChanged()
{
	if (selectedFolder >= library.getNumFolders())
		selectedFolder = library.getNumFolders() - 1;
	rebuildFilter();
	refreshLists();
}

void DeckLibrarySidebar::ingestProgressChanged()
{
	const auto text = library.getIngestProgressText();
	const bool active = library.isIngesting() && text.isNotEmpty();
	const bool visChanged = (ingestProgressLabel.isVisible() != active);
	ingestProgressLabel.setText(" " + text, juce::dontSendNotification);
	ingestProgressLabel.setVisible(active);
	cancelIngestBtn.setVisible(active);
	if (visChanged)
		resized();
}

//==============================================================================
// Host status & markers

void DeckLibrarySidebar::updateCoveredDeckStatus(bool isPlaying, const juce::String& timeText)
{
	miniPlayBtn.setButtonText(isPlaying ? "PAUSE" : "PLAY");
	miniPlayBtn.setColour(juce::TextButton::buttonColourId,
	                      isPlaying ? theme.withAlpha(0.85f) : UI::bgCard);
	miniPlayBtn.setColour(juce::TextButton::textColourOffId,
	                      isPlaying ? juce::Colours::black : juce::Colours::white);
	miniTimeLabel.setText(timeText, juce::dontSendNotification);
}

void DeckLibrarySidebar::setSessionMarkers(const juce::String& loadedIdentity1,
                                           const juce::String& loadedIdentity2,
                                           const std::unordered_set<std::string>& playedHashes)
{
	if (loadedId1 == loadedIdentity1 && loadedId2 == loadedIdentity2
	    && playedHashSet.size() == playedHashes.size())
		return;
	loadedId1 = loadedIdentity1;
	loadedId2 = loadedIdentity2;
	playedHashSet = playedHashes;
	trackList.repaint();
}

//==============================================================================
// Keyboard navigation helpers

void DeckLibrarySidebar::moveSelection(int delta)
{
	const int n = getNumRows();
	if (n <= 0)
		return;

	int row = trackList.getSelectedRow();
	if (row < 0)
		row = (delta >= 0) ? 0 : (n - 1);
	else
		row = juce::jlimit(0, n - 1, row + delta);

	trackList.selectRow(row);
	trackList.scrollToEnsureRowIsOnscreen(row);
}

void DeckLibrarySidebar::focusSearch()
{
	searchEditor.grabKeyboardFocus();
	searchEditor.selectAll();
}

bool DeckLibrarySidebar::getSelectedTrack(track& out) const
{
	LibraryViewModel::Entry entry;
	if (! entryForRow(trackList.getSelectedRow(), entry))
		return false;
	out = entry.data;
	return true;
}

bool DeckLibrarySidebar::loadSelectedTrack()
{
	track t;
	if (! getSelectedTrack(t))
		return false;
	if (onLoad)
		onLoad(t);
	return true;
}

void DeckLibrarySidebar::removeSelectedTrackWithConfirm()
{
	LibraryViewModel::Entry entry;
	if (! entryForRow(trackList.getSelectedRow(), entry))
		return;

	const juce::String identity = entry.data.identity;
	const auto name = entry.data.title.isNotEmpty()
	    ? entry.data.title
	    : entry.data.url.getLocalFile().getFileName();

	juce::Component::SafePointer<DeckLibrarySidebar> safe(this);
	juce::AlertWindow::showOkCancelBox(
		juce::AlertWindow::WarningIcon,
		"Remove track",
		"Remove \"" + name + "\" from the library folder?",
		"Remove",
		"Cancel",
		this,
		juce::ModalCallbackFunction::create([safe, identity](int result) {
			if (result != 1)
				return;
			auto* self = safe.getComponent();
			if (self == nullptr)
				return;
			int fi = -1, ti = -1;
			if (self->library.findTrackByIdentity(identity, fi, ti))
				self->library.removeTrackWithUndo(fi, ti);
		}));
}

//==============================================================================

void DeckLibrarySidebar::rebuildFilter()
{
	// Preserve currently highlighted identity before rebuilding.
	LibraryViewModel::Entry currentEntry;
	if (entryForRow(trackList.getSelectedRow(), currentEntry))
		lastSelectedIdentity = currentEntry.data.identity;

	visibleEntries.clear();

	const auto tokens = LibraryViewModel::tokenizeQuery(searchQuery);
	const double refBpm = (tempoFilterActive && getReferenceBpm) ? getReferenceBpm() : 0.0;

	auto addFolder = [&](int fIdx) {
		if (fIdx < 0 || fIdx >= library.getNumFolders())
			return;
		const auto folderName = library.getFolderName(fIdx);
		const int n = library.getNumTracksInFolder(fIdx);
		for (int i = 0; i < n; ++i)
		{
			LibraryViewModel::Entry entry { fIdx, i, folderName, library.getTrack(fIdx, i) };
			if (! LibraryViewModel::matchesQuery(entry, tokens))
				continue;
			if (tempoFilterActive && refBpm > 0.0
			    && ! LibraryViewModel::matchesTempoFilter(entry.data.bpm, refBpm, 0.06))
				continue;
			visibleEntries.push_back(std::move(entry));
		}
	};

	if (searchEverywhere)
	{
		for (int f = 0; f < library.getNumFolders(); ++f)
			addFolder(f);
	}
	else if (selectedFolder >= 0)
	{
		addFolder(selectedFolder);
	}

	LibraryViewModel::sortEntries(visibleEntries, sortColumnId, sortForwards);
}

void DeckLibrarySidebar::restoreSelectionByIdentity()
{
	const int newRow = LibraryViewModel::findRowByIdentity(visibleEntries, lastSelectedIdentity);
	if (newRow >= 0)
	{
		trackList.selectRow(newRow, false, true);
	}
	else
	{
		trackList.deselectAllRows();
	}
}

void DeckLibrarySidebar::refreshLists()
{
	folderList.updateContent();
	folderList.repaint();
	trackList.updateContent();
	restoreSelectionByIdentity();
	trackList.repaint();
}

void DeckLibrarySidebar::promptLocateMissingTrack(int folderIdx, int trackIdx)
{
	locateChooser = std::make_unique<juce::FileChooser>(
		"Locate missing audio file",
		juce::File::getSpecialLocation(juce::File::userHomeDirectory));

	juce::WeakReference<Library> weakLib(&library);
	locateChooser->launchAsync(
		juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
		[weakLib, folderIdx, trackIdx](const juce::FileChooser& chooser) {
			const auto file = chooser.getResult();
			if (! file.existsAsFile())
				return;
			if (auto* lib = weakLib.get())
				lib->relocateTrack(folderIdx, trackIdx, file);
		});
}

bool DeckLibrarySidebar::entryForRow(int row, LibraryViewModel::Entry& out) const
{
	if (row < 0 || row >= (int) visibleEntries.size())
		return false;
	out = visibleEntries[(size_t) row];
	return true;
}
