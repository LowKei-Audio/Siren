#pragma once
// 1.3.0 preset browser: opens from the preset name in the header.
//
//   Search    filters by name or category as you type.
//   Stars     click a preset's star to make it a favourite; STARRED shows only those.
//   List      every factory preset (with its category) and your user presets. Click one to
//             load it; the browser stays open so you can audition the next. Enter loads the
//             top match, Escape closes.
//
// Favourites are kept in Favourites.txt next to the user presets (PresetManager).

#include "Controls.h"

class SirenProcessor;

namespace siren::ui
{
class PresetBrowser : public juce::Component, private juce::ListBoxModel
{
public:
    explicit PresetBrowser (SirenProcessor& p);
    void paint (juce::Graphics&) override;
    void resized() override;

    /** Called after a preset was loaded (the header updates its name), and for SAVE. */
    std::function<void()> onLoaded, onSave;

    // For tests: the rows on show, and loading one.
    int  getNumShown() const noexcept { return (int) shown.size(); }
    juce::String shownName (int row) const;
    void loadShown (int row);
    void setSearch (const juce::String& text) { search.setText (text, false); rebuild(); }
    void setStarredOnly (bool on) { starred.setToggleState (on, juce::dontSendNotification); rebuild(); }
    void toggleStar (int row);

private:
    struct Entry { juce::String name, category, key; int factory = -1; juce::File file; };
    void rebuild();
    bool isCurrent (const Entry&) const;

    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void returnKeyPressed (int row) override { loadShown (row); }

    SirenProcessor& proc;
    juce::TextEditor search;
    juce::ToggleButton starred { "STARRED" };
    juce::ListBox list { "Presets", this };
    juce::TextButton saveButton { "SAVE..." }, folderButton { "OPEN FOLDER" };
    std::vector<Entry> all, shown;
    juce::StringArray favs;
    static constexpr int kStarW = 30;
};
} // namespace siren::ui
