#include "Theme.h"

namespace siren::ui
{
JUCE_IMPLEMENT_SINGLETON (Theme)

Theme& Theme::get()
{
    return *getInstance();
}

Theme::~Theme()
{
    if (settings != nullptr)
        settings->saveIfNeeded();
    settings.reset();
    clearSingletonInstance();
}

Theme::Theme()
{
    auto& d = darkPal;
    d.dark = true;
    d.background     = juce::Colour (0xff08070f);   // night, near black
    d.panel          = juce::Colour (0xff12111f);
    d.panelEdge      = juce::Colour (0xff2c2a48);
    d.panelHighlight = juce::Colour (0xff1b1930);
    d.screen         = juce::Colour (0xff070815);   // night sea
    d.screenGrid     = juce::Colour (0xff1a1830);
    d.screenText     = juce::Colour (0xffeae6ff);
    d.text           = juce::Colour (0xffeeecfa);
    d.textDim        = juce::Colour (0xffb3afd0);
    d.title          = juce::Colour (0xffe6e2fa);
    d.fire           = juce::Colour (0xffffb45c);   // stack: amber
    d.cyan           = juce::Colour (0xff9fc2ff);   // doubles: pearl blue
    d.magenta        = juce::Colour (0xffc59bff);   // the Siren: violet
    d.gold           = juce::Colour (0xffe8c66a);
    d.violet         = juce::Colour (0xffa99cff);   // the beat: lilac
    d.red            = juce::Colour (0xffff5f56);
    d.teal           = juce::Colour (0xff59f0d2);   // harmony: sea teal
    d.knobBody       = juce::Colour (0xff1d1b30);
    d.knobEdge       = juce::Colour (0xff3c3a5c);
    d.knobTrack      = juce::Colour (0xff0c0b17);

    auto& l = lightPal;
    l.dark = false;
    l.background     = juce::Colour (0xffdcdbe8);   // pale mist
    l.panel          = juce::Colour (0xfff5f4fa);
    l.panelEdge      = juce::Colour (0xffa6a3bd);
    l.panelHighlight = juce::Colour (0xffffffff);
    l.screen         = juce::Colour (0xff080815);   // displays stay dark, like real screens
    l.screenGrid     = juce::Colour (0xff1c1a33);
    l.screenText     = juce::Colour (0xffeae6ff);
    l.text           = juce::Colour (0xff12101e);   // dark text on light panels
    l.textDim        = juce::Colour (0xff3a3850);   // gray-700 equivalent minimum for secondary labels
    l.title          = juce::Colour (0xff0e0c1a);
    l.fire           = juce::Colour (0xffa35a00);
    l.cyan           = juce::Colour (0xff2a55a8);
    l.magenta        = juce::Colour (0xff6d34b8);
    l.gold           = juce::Colour (0xff8a6a00);
    l.violet         = juce::Colour (0xff4a3fb0);
    l.red            = juce::Colour (0xffb92218);
    l.teal           = juce::Colour (0xff00786b);
    l.knobBody       = juce::Colour (0xffe4e3ee);
    l.knobEdge       = juce::Colour (0xff8b88a3);
    l.knobTrack      = juce::Colour (0xffc7c5d6);

    dark = juce::Desktop::getInstance().isDarkModeActive();
    loadSettings();
}

void Theme::loadSettings()
{
    juce::PropertiesFile::Options o;
    o.applicationName     = "Siren";
    o.filenameSuffix      = ".settings";
    o.folderName          = "LowKei Audio";
    o.osxLibrarySubFolder = "Application Support";
    o.millisecondsBeforeSaving = -1;   // saved explicitly: no timer left running at unload
    settings = std::make_unique<juce::PropertiesFile> (o);
    visualIntensity = (float) settings->getDoubleValue ("visualIntensity", 0.25);
}

void Theme::setIntensity (float v)
{
    visualIntensity = juce::jlimit (0.0f, 1.0f, v);
    if (settings != nullptr)
    {
        settings->setValue ("visualIntensity", (double) visualIntensity);
        settings->saveIfNeeded();
    }
}

void Theme::drawPanel (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, juce::Colour accent) const
{
    const auto& p = pal();

    // Glass plate with a faint top light.
    g.setGradientFill (juce::ColourGradient (p.panelHighlight, r.getX(), r.getY(), p.panel, r.getX(), r.getY() + 70.0f, false));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (p.panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);

    if (title.isNotEmpty())
    {
        // Accent dot + title, left aligned.
        auto bar = r.withHeight (26.0f).reduced (12.0f, 0.0f).translated (0.0f, 3.0f);
        g.setColour (accent);
        g.fillEllipse (bar.getX(), bar.getCentreY() - 3.5f, 7.0f, 7.0f);
        if (p.dark)
        {
            g.setColour (accent.withAlpha (0.3f));
            g.fillEllipse (bar.getX() - 3.0f, bar.getCentreY() - 6.5f, 13.0f, 13.0f);
        }
        g.setColour (p.title);
        g.setFont (titleFont (12.5f));
        g.drawText (title.toUpperCase(), bar.withTrimmedLeft (14.0f), juce::Justification::centredLeft);
    }
}

void Theme::drawScreen (juce::Graphics& g, juce::Rectangle<float> r) const
{
    const auto& p = pal();
    g.setColour (p.screen);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.5f);
    g.setColour (p.panelEdge.withAlpha (p.dark ? 0.8f : 1.0f));
    g.drawRoundedRectangle (r.expanded (1.0f), 7.0f, 1.0f);
}

void Theme::drawLogoMark (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour moon, juce::Colour water)
{
    // A moon over three waves: one voice becoming a stack.
    const float w = r.getWidth(), h = r.getHeight();
    const float stroke = juce::jmax (1.2f, w * 0.075f);
    g.setColour (moon);
    g.fillEllipse (juce::Rectangle<float> (w * 0.30f, w * 0.30f).withCentre ({ r.getX() + w * 0.70f, r.getY() + h * 0.22f }));
    for (int k = 0; k < 3; ++k)
    {
        juce::Path wave;
        const float base = r.getY() + h * (0.50f + 0.17f * (float) k);
        wave.startNewSubPath (r.getX() + w * 0.04f, base);
        wave.cubicTo (r.getX() + w * 0.26f, base - h * 0.14f, r.getX() + w * 0.42f, base + h * 0.10f, r.getX() + w * 0.62f, base - h * 0.04f);
        wave.cubicTo (r.getX() + w * 0.76f, base - h * 0.12f, r.getX() + w * 0.88f, base + h * 0.02f, r.getX() + w * 0.96f, base - h * 0.03f);
        g.setColour (water.withAlpha (1.0f - 0.28f * (float) k));
        g.strokePath (wave, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}
} // namespace siren::ui
