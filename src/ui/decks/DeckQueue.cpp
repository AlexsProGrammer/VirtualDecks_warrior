#include "../../utilities/UIConstants.h"
#include "DeckQueue.h"

namespace
{
	static constexpr const char* kInternalDragPrefix = "queue-entry:";
}

//==============================================================================

DeckQueue::DeckQueue(juce::Colour themeColour, TrackCallback onJumpIn)
	: theme(themeColour), onJump(std::move(onJumpIn))
{
	setWantsKeyboardFocus(false);

	headerLabel.setColour(juce::Label::textColourId, theme);
	headerLabel.setFont(juce::Font(juce::FontOptions{ 10.0f }).boldened());
	headerLabel.setJustificationType(juce::Justification::centredLeft);
	addAndMakeVisible(headerLabel);

	list.setModel(this);
	list.setRowHeight(24);
	list.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
	list.setColour(juce::ListBox::outlineColourId,    juce::Colours::transparentBlack);
	list.setOutlineThickness(0);
	list.setOpaque(false);
	list.setWantsKeyboardFocus(true);
	addAndMakeVisible(list);
}

//==============================================================================

void DeckQueue::pushBack(const track& t)
{
	queue.push_back({ nextEntryId++, t });
	list.updateContent();
	list.repaint();
	notifyChanged();
}

void DeckQueue::insertAt(int index, const track& t)
{
	const int clamped = juce::jlimit(0, (int) queue.size(), index);
	queue.insert(queue.begin() + clamped, { nextEntryId++, t });
	list.updateContent();
	list.repaint();
	notifyChanged();
}

track DeckQueue::popFront()
{
	if (queue.empty())
		return {};
	auto t = queue.front().data;
	queue.pop_front();
	list.updateContent();
	list.repaint();
	notifyChanged();
	return t;
}

void DeckQueue::clear()
{
	if (queue.empty())
		return;
	queue.clear();
	list.updateContent();
	list.repaint();
	notifyChanged();
}

std::vector<track> DeckQueue::getTracks() const
{
	std::vector<track> out;
	out.reserve(queue.size());
	for (const auto& entry : queue)
		out.push_back(entry.data);
	return out;
}

void DeckQueue::setTracks(const std::vector<track>& tracks)
{
	queue.clear();
	for (const auto& t : tracks)
		queue.push_back({ nextEntryId++, t });
	list.updateContent();
	list.repaint();
}

int DeckQueue::findIndexById(uint64_t id) const
{
	for (size_t i = 0; i < queue.size(); ++i)
		if (queue[i].id == id)
			return (int) i;
	return -1;
}

void DeckQueue::loadAndRemoveById(uint64_t id)
{
	const int idx = findIndexById(id);
	if (idx < 0)
		return;
	const track t = queue[(size_t) idx].data;
	queue.erase(queue.begin() + idx);
	list.updateContent();
	list.repaint();
	notifyChanged();
	if (onJump)
		onJump(t);
}

void DeckQueue::notifyChanged()
{
	if (onQueueChanged)
		onQueueChanged();
}

int DeckQueue::dropRowForY(int localY) const
{
	const int relY = localY - list.getY();
	const int rowH = juce::jmax(1, list.getRowHeight());
	const int firstRow = list.getRowContainingPosition(4, 2);
	const int scrollRows = (firstRow >= 0) ? firstRow : 0;
	const int rawRow = scrollRows + (relY + rowH / 2) / rowH;
	return juce::jlimit(0, (int) queue.size(), rawRow);
}

//==============================================================================

void DeckQueue::paint(juce::Graphics& g)
{
	const float radius = UI::kCardRadius;
	auto bounds = getLocalBounds().toFloat();
	g.setColour(UI::bgRoot);
	g.fillRoundedRectangle(bounds, radius);
	juce::Path clip;
	clip.addRoundedRectangle(bounds.reduced(1.0f), radius - 1.0f);
	g.reduceClipRegion(clip);
}

void DeckQueue::paintOverChildren(juce::Graphics& g)
{
	g.setColour(theme.withAlpha(0.4f));
	g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), UI::kCardRadius, 1.0f);

	if (dragInsertRow >= 0)
	{
		const int rowH = list.getRowHeight();
		const int lineY = list.getY() + dragInsertRow * rowH;
		if (lineY >= list.getY() && lineY <= list.getBottom())
		{
			g.setColour(theme);
			g.fillRect(list.getX() + 4, lineY - 1, list.getWidth() - 8, 2);
		}
	}
}

void DeckQueue::resized()
{
	auto r = getLocalBounds().reduced(2);
	headerLabel.setBounds(r.removeFromTop(14));
	list.setBounds(r);
}

bool DeckQueue::keyPressed(const juce::KeyPress& key)
{
	if (key == juce::KeyPress::returnKey)
	{
		const int sel = list.getSelectedRow();
		if (sel >= 0 && sel < (int) queue.size())
		{
			loadAndRemoveById(queue[(size_t) sel].id);
			return true;
		}
	}
	else if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
	{
		const int sel = list.getSelectedRow();
		if (sel >= 0 && sel < (int) queue.size())
		{
			queue.erase(queue.begin() + sel);
			list.updateContent();
			list.repaint();
			notifyChanged();
			return true;
		}
	}
	return false;
}

//==============================================================================

int DeckQueue::getNumRows()
{
	return (int) queue.size();
}

void DeckQueue::paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height,
                                 bool rowIsSelected)
{
	if (rowNumber < 0 || rowNumber >= (int) queue.size())
		return;

	if (rowIsSelected)
		g.fillAll(theme.withAlpha(0.35f));
	else if ((rowNumber & 1) == 0)
		g.fillAll(UI::bgElevated);

	const auto& t = queue[(size_t) rowNumber].data;
	g.setColour(juce::Colours::white);
	g.setFont(13.0f);
	auto idxStr = juce::String(rowNumber + 1) + ".";
	g.drawText(idxStr, 4, 0, 22, height, juce::Justification::centredLeft);

	auto lenStr = juce::String(track::getLengthString(t.lengthInSeconds, false));
	const int lenW = 54;
	g.drawText(t.title, 28, 0, juce::jmax(0, width - 28 - lenW - 4), height,
	           juce::Justification::centredLeft, true);
	g.setColour(juce::Colours::lightgrey);
	g.drawText(lenStr, width - lenW - 4, 0, lenW, height, juce::Justification::centredRight);
}

void DeckQueue::listBoxItemClicked(int row, const juce::MouseEvent& e)
{
	if (row < 0 || row >= (int) queue.size())
		return;

	list.selectRow(row);

	if (e.mods.isPopupMenu())
	{
		const uint64_t entryId = queue[(size_t) row].id;
		juce::Component::SafePointer<DeckQueue> safe(this);

		juce::PopupMenu menu;
		menu.addItem(1, "Load now");
		menu.addItem(2, "Move up", row > 0);
		menu.addItem(3, "Move down", row < (int) queue.size() - 1);
		menu.addItem(4, "Remove");
		menu.addSeparator();
		menu.addItem(5, "Clear queue");
		menu.showMenuAsync(juce::PopupMenu::Options(), [safe, entryId](int result)
		{
			auto* self = safe.getComponent();
			if (self == nullptr)
				return;

			if (result == 5)
			{
				self->clear();
				return;
			}

			const int idx = self->findIndexById(entryId);
			if (idx < 0)
				return;

			switch (result)
			{
			case 1:
				self->loadAndRemoveById(entryId);
				return;
			case 2:
				if (idx > 0)
					std::swap(self->queue[(size_t) idx], self->queue[(size_t) idx - 1]);
				break;
			case 3:
				if (idx + 1 < (int) self->queue.size())
					std::swap(self->queue[(size_t) idx], self->queue[(size_t) idx + 1]);
				break;
			case 4:
				self->queue.erase(self->queue.begin() + idx);
				break;
			default:
				return;
			}
			self->list.updateContent();
			self->list.repaint();
			self->notifyChanged();
		});
	}
}

void DeckQueue::listBoxItemDoubleClicked(int row, const juce::MouseEvent&)
{
	if (row < 0 || row >= (int) queue.size())
		return;
	loadAndRemoveById(queue[(size_t) row].id);
}

juce::var DeckQueue::getDragSourceDescription(const juce::SparseSet<int>& rowsToDescribe)
{
	if (rowsToDescribe.isEmpty())
		return {};
	const int row = rowsToDescribe[0];
	if (row < 0 || row >= (int) queue.size())
		return {};
	return juce::String(kInternalDragPrefix) + juce::String(queue[(size_t) row].id);
}

//==============================================================================

bool DeckQueue::isInterestedInDragSource(const SourceDetails& details)
{
	return details.description.isString();
}

void DeckQueue::itemDragMove(const SourceDetails& details)
{
	const int row = dropRowForY(details.localPosition.y);
	if (row != dragInsertRow)
	{
		dragInsertRow = row;
		repaint();
	}
}

void DeckQueue::itemDragExit(const SourceDetails&)
{
	if (dragInsertRow != -1)
	{
		dragInsertRow = -1;
		repaint();
	}
}

void DeckQueue::itemDropped(const SourceDetails& details)
{
	const int insertIdx = (dragInsertRow >= 0) ? dragInsertRow : dropRowForY(details.localPosition.y);
	dragInsertRow = -1;
	repaint();

	const juce::String desc = details.description.toString();
	if (desc.startsWith(kInternalDragPrefix))
	{
		const uint64_t entryId = static_cast<uint64_t>(
			desc.fromFirstOccurrenceOf(kInternalDragPrefix, false, false).getLargeIntValue());
		const int srcIdx = findIndexById(entryId);
		if (srcIdx < 0)
			return;

		Entry moved = queue[(size_t) srcIdx];
		queue.erase(queue.begin() + srcIdx);
		int destIdx = insertIdx;
		if (srcIdx < destIdx)
			--destIdx;
		destIdx = juce::jlimit(0, (int) queue.size(), destIdx);
		queue.insert(queue.begin() + destIdx, std::move(moved));
		list.updateContent();
		list.selectRow(destIdx);
		list.repaint();
		notifyChanged();
		return;
	}

	if (! resolveDragSource)
		return;
	auto t = resolveDragSource(details.description);
	if (t.title.isNotEmpty() || t.url.toString(false).isNotEmpty())
		insertAt(insertIdx, t);
}
