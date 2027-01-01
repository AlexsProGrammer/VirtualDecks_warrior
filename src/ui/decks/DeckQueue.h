#pragma once

#include <JuceHeader.h>
#include "../../core/data/Track.h"
#include <deque>
#include <vector>
#include <cstdint>

//==============================================================================

/**
 * Compact per-deck queue widget. Shows a scrollable list of upcoming tracks
 * with a clean row layout (idx | title | M:SS).
 *
 * Plan 11 (H34, M23):
 * - Single click selects. Double-click or Enter loads and removes the entry.
 * - "Load now" from the context menu also removes it.
 * - Row height 24 px, font 13 px.
 * - Reorder entries by dragging within the queue.
 * - Context menu remembers entry ID instead of row number.
 * - Accepts drag-and-drop payloads from DeckLibrarySidebar via resolveDragSource.
 * - Exposes getTracks() / setTracks() / onQueueChanged for persistence.
 */
class DeckQueue : public juce::Component,
                  public juce::ListBoxModel,
                  public juce::DragAndDropTarget
{
public:
	using TrackCallback = std::function<void(const track&)>;

	DeckQueue(juce::Colour theme, TrackCallback onJumpIn);
	~DeckQueue() override = default;

	//==============================================================================

	/// Append a track to the end of the queue.
	void pushBack(const track& t);

	/// Insert a track at the specified index (clamped to [0, size]).
	void insertAt(int index, const track& t);

	/// Pop and return the front track, or empty if the queue is empty.
	track popFront();

	/// Clear all entries from the queue.
	void clear();

	/// True if the queue is empty.
	bool isEmpty() const { return queue.empty(); }

	/// Number of tracks queued.
	int size() const { return (int) queue.size(); }

	/// Copy all queued tracks (for persistence).
	std::vector<track> getTracks() const;

	/// Replace all queued tracks (for restore on startup).
	void setTracks(const std::vector<track>& tracks);

	/// Fired whenever the queue contents change.
	std::function<void()> onQueueChanged;

	//==============================================================================
	// juce::Component
	void paint(juce::Graphics& g) override;
	void paintOverChildren(juce::Graphics& g) override;
	void resized() override;
	bool keyPressed(const juce::KeyPress& key) override;

	//==============================================================================
	// juce::ListBoxModel
	int getNumRows() override;
	void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height,
	                      bool rowIsSelected) override;
	void listBoxItemClicked(int row, const juce::MouseEvent& e) override;
	void listBoxItemDoubleClicked(int row, const juce::MouseEvent& e) override;
	juce::var getDragSourceDescription(const juce::SparseSet<int>& rowsToDescribe) override;

	//==============================================================================
	// juce::DragAndDropTarget - accepts reorder drags and library drops.
	bool isInterestedInDragSource(const SourceDetails& details) override;
	void itemDragMove(const SourceDetails& details) override;
	void itemDragExit(const SourceDetails& details) override;
	void itemDropped(const SourceDetails& details) override;

	/// Hook from sidebar drag protocol: resolves a drag description string
	/// (from DeckLibrarySidebar::getDragSourceDescription) into a track.
	std::function<track(const juce::var&)> resolveDragSource;

private:
	struct Entry
	{
		uint64_t id = 0;
		track    data;
	};

	int findIndexById(uint64_t id) const;
	void loadAndRemoveById(uint64_t id);
	void notifyChanged();
	int dropRowForY(int localY) const;

	juce::Colour theme;
	TrackCallback onJump;
	std::deque<Entry> queue;
	uint64_t nextEntryId = 1;
	int dragInsertRow = -1;

	juce::ListBox list;
	juce::Label headerLabel { "queueHdr", "QUEUE" };

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeckQueue)
};
