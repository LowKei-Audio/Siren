#pragma once
// Siren visual theme: a harbour at night. Wet concrete, dark sea, the
// foam of breaking waves and the amber harbour light.
//
// Two palettes that follow the OS light/dark setting:
//   Dark  - blue-black concrete, glass panels, sea-foam (echo), sea blue (wash),
//           amber harbour light (routing), ice blue and a violet shimmer.
//   Light - pale concrete panels with dark text (never light grey on light:
//           secondary labels are gray-700 equivalent or darker); the displays
//           (the seawall, the scope, the pads) stay dark, like real screens;
//           accents are deepened for contrast.
//
// Accent names are shared with the rest of the LowKei family code: `teal` is the
// echo foam, `cyan` the wash sea, `fire` the harbour light (routing), `gold` the
// mix tools, `violet` ice blue, `magenta` the pads.
//
// Visual Intensity (a per-user preference, 0..1) scales the drama: spray and
// foam. Calm (low) is the default; the seawall still reacts to the audio and to
// every control at any setting.

#include <juce_gui_basics/juce_gui_basics.h>

namespace siren::ui
{
struct Palette
{
    juce::Colour background, panel, panelEdge, panelHighlight;
    juce::Colour screen, screenGrid, screenText;    // space displays
    juce::Colour text, textDim, title;               // on panels
    juce::Colour fire, cyan, magenta, gold, violet, red, teal;
    juce::Colour knobBody, knobEdge, knobTrack;
    bool dark = true;
};

// A JUCE DeletedAtShutdown singleton (not a function-local static): it owns a
// PropertiesFile (Timer + ChangeBroadcaster) that must be destroyed while JUCE is
// still alive, not by static destructors when the host unloads the plug-in.
class Theme : private juce::DeletedAtShutdown
{
public:
    static Theme& get();
    ~Theme() override;
    JUCE_DECLARE_SINGLETON_SINGLETHREADED_MINIMAL (Theme)

    const Palette& pal() const noexcept { return dark ? darkPal : lightPal; }
    bool isDark() const noexcept        { return dark; }
    void setDark (bool d) noexcept      { dark = d; }

    float intensity() const noexcept    { return visualIntensity; }
    void  setIntensity (float v);       // persisted per user
    void  loadSettings();

    // Fonts.
    static juce::Font titleFont (float h)  { return juce::Font (juce::FontOptions (h, juce::Font::bold)).withExtraKerningFactor (0.10f); }
    static juce::Font labelFont (float h)  { return juce::Font (juce::FontOptions (h, juce::Font::bold)).withExtraKerningFactor (0.04f); }
    static juce::Font valueFont (float h)  { return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), h, juce::Font::bold)); }

    // Drawing helpers shared by every component.
    void drawPanel (juce::Graphics&, juce::Rectangle<float> r, const juce::String& title, juce::Colour accent) const;
    void drawScreen (juce::Graphics&, juce::Rectangle<float> r) const;
    /** The Siren logo mark: a sea wall with a wave breaking on it. */
    static void drawLogoMark (juce::Graphics&, juce::Rectangle<float> r, juce::Colour stone, juce::Colour water);

private:
    Theme();
    Palette darkPal, lightPal;
    bool dark = true;
    float visualIntensity = 0.25f;
    std::unique_ptr<juce::PropertiesFile> settings;
};

inline const Palette& pal() { return Theme::get().pal(); }
} // namespace siren::ui
