#pragma once
// Siren visual theme: the sea at night under a moon. Deep indigo panels,
// sea-teal harmonies, pearl doubles, the violet Siren and the amber stack.
//
// Two palettes that follow the OS light/dark setting:
//   Dark  - indigo-black panels, sea-teal (harmony), pearl blue (double), violet
//           (Siren), amber (stack), gold (global), lilac (the beat).
//   Light - pale mist panels with dark text (never light grey on light: secondary
//           labels are gray-700 equivalent or darker); the displays (the Siren Song,
//           the chord ribbon, the Chord Map) stay dark, like real screens; accents are
//           deepened for contrast.
//
// Accent names are shared with the rest of the LowKei family code: `teal` is the
// harmony, `cyan` the doubles, `magenta` the Siren, `fire` the stack, `gold` the
// global tools, `violet` the beat and the chords.
//
// Visual Intensity (a per-user preference, 0..1) scales the drama of the display.
// Calm (low) is the default.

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
    /** The Siren logo mark: a moon over three waves (one voice becoming a stack). */
    static void drawLogoMark (juce::Graphics&, juce::Rectangle<float> r, juce::Colour moon, juce::Colour water);

private:
    Theme();
    Palette darkPal, lightPal;
    bool dark = true;
    float visualIntensity = 0.25f;
    std::unique_ptr<juce::PropertiesFile> settings;
};

inline const Palette& pal() { return Theme::get().pal(); }
} // namespace siren::ui
