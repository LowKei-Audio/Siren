#include "PresetBrowser.h"
#include "PluginProcessor.h"

namespace siren::ui
{
PresetBrowser::PresetBrowser (SirenProcessor& p) : proc (p)
{
    const auto& pl = pal();
    search.setTextToShowWhenEmpty ("Search presets", pl.textDim);
    search.setFont (juce::Font (juce::FontOptions (15.0f)));
    search.setColour (juce::TextEditor::backgroundColourId, pl.screen);
    search.setColour (juce::TextEditor::textColourId, pl.text);
    search.setColour (juce::TextEditor::outlineColourId, pl.panelEdge);
    search.setColour (juce::TextEditor::focusedOutlineColourId, pl.cyan);
    search.setTitle ("Search presets");
    search.onTextChange = [this] { rebuild(); };
    search.onReturnKey = [this] { if (! shown.empty()) loadShown (0); };
    search.onEscapeKey = [this] { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); };
    starred.setColour (juce::ToggleButton::tickColourId, pl.gold);
    starred.setColour (juce::ToggleButton::textColourId, pl.text);
    starred.setTooltip ("Show only the presets you starred");
    starred.onClick = [this] { rebuild(); };
    list.setRowHeight (26);
    list.setColour (juce::ListBox::backgroundColourId, pl.panel);
    list.setTitle ("Presets");
    saveButton.setTooltip ("Save the current sound as a user preset");
    folderButton.setTooltip ("Open the folder with your user presets");
    saveButton.onClick = [this]
    {
        auto save = onSave;
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        if (save) save();
    };
    folderButton.onClick = [this]
    {
        auto dir = proc.getPresets().userPresetDirectory();
        dir.createDirectory();
        dir.startAsProcess();
    };
    for (auto* c : std::initializer_list<juce::Component*> { &search, &starred, &list, &saveButton, &folderButton }) addAndMakeVisible (c);

    auto& presets = proc.getPresets();
    const auto& fp = factoryPresets();
    for (int i = 0; i < (int) fp.size(); ++i)
        all.push_back ({ fp[(size_t) i].name, fp[(size_t) i].category.isEmpty() ? juce::String ("Init") : fp[(size_t) i].category,
                         PresetManager::factoryKey (i), i, {} });
    for (const auto& f : presets.userPresets())
        all.push_back ({ f.getFileNameWithoutExtension(), "User", PresetManager::userKey (f), -1, f });
    setSize (380, 440);
    rebuild();
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PresetBrowser> (this)]
                                     { if (safe != nullptr) safe->search.grabKeyboardFocus(); });
}

void PresetBrowser::rebuild()
{
    favs = proc.getPresets().favourites();
    const auto q = search.getText().trim();
    shown.clear();
    for (const auto& e : all)
    {
        if (starred.getToggleState() && ! favs.contains (e.key)) continue;
        if (q.isNotEmpty() && ! e.name.containsIgnoreCase (q) && ! e.category.containsIgnoreCase (q)) continue;
        shown.push_back (e);
    }
    list.updateContent();
    list.repaint();
}

bool PresetBrowser::isCurrent (const Entry& e) const
{
    const int cur = proc.getPresets().currentFactoryIndex();
    return e.factory >= 0 ? e.factory == cur : (cur < 0 && e.name == proc.getPresets().currentPresetName());
}

juce::String PresetBrowser::shownName (int row) const
{
    return juce::isPositiveAndBelow (row, (int) shown.size()) ? shown[(size_t) row].name : juce::String();
}

void PresetBrowser::loadShown (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
    const auto& e = shown[(size_t) row];
    if (e.factory >= 0) proc.setCurrentProgram (e.factory);
    else proc.loadUserPreset (e.file);
    list.repaint();
    if (onLoaded) onLoaded();
}

void PresetBrowser::toggleStar (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
    const auto key = shown[(size_t) row].key;
    proc.getPresets().setFavourite (key, ! favs.contains (key));
    rebuild();
}

void PresetBrowser::paint (juce::Graphics& g)
{
    g.fillAll (pal().panel);
}

void PresetBrowser::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto top = r.removeFromTop (30);
    starred.setBounds (top.removeFromRight (100));
    top.removeFromRight (8);
    search.setBounds (top);
    r.removeFromTop (8);
    auto bottom = r.removeFromBottom (30);
    saveButton.setBounds (bottom.removeFromLeft (90));
    bottom.removeFromLeft (8);
    folderButton.setBounds (bottom.removeFromLeft (120));
    r.removeFromBottom (8);
    list.setBounds (r);
}

void PresetBrowser::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
    const auto& pl = pal();
    const auto& e = shown[(size_t) row];
    const bool cur = isCurrent (e);
    if (cur) { g.setColour (pl.cyan.withAlpha (0.22f)); g.fillRect (0, 0, w, h); }
    // The star: filled gold when it is a favourite.
    const bool fav = favs.contains (e.key);
    juce::Path star;
    star.addStar ({ kStarW * 0.5f, h * 0.5f }, 5, 4.0f, 9.0f, 0.0f);
    if (fav) { g.setColour (pl.gold); g.fillPath (star); }
    else { g.setColour (pl.textDim); g.strokePath (star, juce::PathStrokeType (1.2f)); }
    g.setColour (pl.text);
    g.setFont (juce::Font (juce::FontOptions (15.0f, cur ? juce::Font::bold : juce::Font::plain)));
    g.drawText (e.name, kStarW + 4, 0, w - kStarW - 110, h, juce::Justification::centredLeft, true);
    g.setColour (pl.textDim);
    g.setFont (Theme::labelFont (11.0f));
    g.drawText (e.category.toUpperCase(), w - 104, 0, 96, h, juce::Justification::centredRight, true);
}

void PresetBrowser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (e.x < kStarW) toggleStar (row);
    else loadShown (row);
}
} // namespace siren::ui
