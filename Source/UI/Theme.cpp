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
    d.background     = juce::Colour (0xff070b0f);   // wet concrete, near black
    d.panel          = juce::Colour (0xff0f171b);
    d.panelEdge      = juce::Colour (0xff24343c);
    d.panelHighlight = juce::Colour (0xff17232a);
    d.screen         = juce::Colour (0xff03080b);   // night sea
    d.screenGrid     = juce::Colour (0xff0f1e24);
    d.screenText     = juce::Colour (0xff9feee4);
    d.text           = juce::Colour (0xffe6f1f2);
    d.textDim        = juce::Colour (0xffa3b8be);
    d.title          = juce::Colour (0xffdcecee);
    d.fire           = juce::Colour (0xffffb45c);   // harbour light
    d.cyan           = juce::Colour (0xff5ab8ff);   // wash: sea blue
    d.magenta        = juce::Colour (0xffc68bff);   // shimmer violet
    d.gold           = juce::Colour (0xffe8c66a);
    d.violet         = juce::Colour (0xff8fb0ff);   // ice blue
    d.red            = juce::Colour (0xffff5f56);
    d.teal           = juce::Colour (0xff4fe3c4);   // echo: sea foam
    d.knobBody       = juce::Colour (0xff1a262c);
    d.knobEdge       = juce::Colour (0xff35484f);
    d.knobTrack      = juce::Colour (0xff0a1216);

    auto& l = lightPal;
    l.dark = false;
    l.background     = juce::Colour (0xffd9e0e2);   // pale concrete
    l.panel          = juce::Colour (0xfff3f6f6);
    l.panelEdge      = juce::Colour (0xffa1b0b5);
    l.panelHighlight = juce::Colour (0xffffffff);
    l.screen         = juce::Colour (0xff050b0e);   // displays stay dark, like real screens
    l.screenGrid     = juce::Colour (0xff122329);
    l.screenText     = juce::Colour (0xff9feee4);
    l.text           = juce::Colour (0xff0f1a1e);   // dark text on light panels
    l.textDim        = juce::Colour (0xff33464d);   // gray-700 equivalent minimum for secondary labels
    l.title          = juce::Colour (0xff0b1519);
    l.fire           = juce::Colour (0xffa35a00);
    l.cyan           = juce::Colour (0xff0a5aa0);
    l.magenta        = juce::Colour (0xff7d2fb0);
    l.gold           = juce::Colour (0xff8a6a00);
    l.violet         = juce::Colour (0xff2f52b5);
    l.red            = juce::Colour (0xffb92218);
    l.teal           = juce::Colour (0xff00756a);
    l.knobBody       = juce::Colour (0xffe1e8e9);
    l.knobEdge       = juce::Colour (0xff86979c);
    l.knobTrack      = juce::Colour (0xffc2cdd0);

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

void Theme::drawLogoMark (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour stone, juce::Colour water)
{
    // A sea wall on the right, a wave rolling in from the left and curling against it.
    const float w = r.getWidth(), h = r.getHeight();
    const float stroke = juce::jmax (1.5f, w * 0.09f);
    const auto wall = juce::Rectangle<float> (r.getRight() - w * 0.26f, r.getY() + h * 0.18f, w * 0.20f, h * 0.70f);
    g.setColour (stone);
    g.fillRoundedRectangle (wall, stroke * 0.3f);

    juce::Path wave;
    const float base = r.getY() + h * 0.80f;
    wave.startNewSubPath (r.getX() + w * 0.04f, base);
    wave.cubicTo (r.getX() + w * 0.30f, base, r.getX() + w * 0.36f, r.getY() + h * 0.30f, r.getX() + w * 0.60f, r.getY() + h * 0.26f);
    wave.cubicTo (r.getX() + w * 0.70f, r.getY() + h * 0.25f, r.getX() + w * 0.72f, r.getY() + h * 0.42f, r.getX() + w * 0.60f, r.getY() + h * 0.44f);
    g.setColour (water);
    g.strokePath (wave, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.fillRoundedRectangle (r.getX(), base + stroke * 0.4f, w * 0.72f, stroke * 0.9f, stroke * 0.45f);
}
} // namespace siren::ui
