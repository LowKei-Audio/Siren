#include "SirenSongView.h"
#include "Params/ParameterIDs.h"

namespace siren::ui
{
namespace
{
    const juce::Colour kSkyTop { 0xff0a0a1c }, kSkyLow { 0xff07131f }, kLine { 0xff1b2340 }, kLabel { 0xff9fa4d8 };
    const juce::Colour kMoon { 0xfffff2cf }, kHarm { 0xff59f0d2 }, kPearl { 0xffd8e6ff }, kSiren { 0xffc59bff };
    constexpr float kSpan = 30.0f;   // semitones shown top to bottom

    juce::String noteLabel (int midi)
    {
        if (midi < 0) return {};
        return juce::String (noteName (midi)) + juce::String (midi / 12 - 1);
    }

    void glow (juce::Graphics& g, juce::Point<float> c, float radius, juce::Colour col, float alpha)
    {
        if (alpha <= 0.002f || radius <= 0.5f) return;
        juce::ColourGradient grad (col.withAlpha (alpha), c.x, c.y, col.withAlpha (0.0f), c.x + radius, c.y, true);
        g.setGradientFill (grad);
        g.fillEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c));
    }
}

SirenSongView::SirenSongView (ParamContext& c, const Telemetry& t) : ctx (c), tm (t)
{
    setTitle ("Siren Song");
    setTooltip ("Every voice Siren sings, at its real pitch. Click a harmony light to mute or unmute it.");
}

float SirenSongView::yOf (float midi) const
{
    const auto r = plot();
    return r.getCentreY() - (midi - centre) / kSpan * r.getHeight();
}

juce::Point<float> SirenSongView::lightPos (int v) const
{
    const float x = nowX() + 46.0f * juce::jlimit (-1.0f, 1.0f, tm.harmPan[(size_t) v]);
    return { x, yOf (tm.harmPitch[(size_t) v]) };
}

int SirenSongView::voiceAt (juce::Point<float> p) const
{
    for (int v = 0; v < kNumHarmonies; ++v)
    {
        if (tm.harmNote[(size_t) v] < 0 && tm.harmLevel[(size_t) v] < 0.02f) continue;
        if (lightPos (v).getDistanceFrom (p) < 16.0f) return v;
    }
    return -1;
}

void SirenSongView::mouseMove (const juce::MouseEvent& e)
{
    const int v = voiceAt (e.position);
    setMouseCursor (v >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void SirenSongView::mouseDown (const juce::MouseEvent& e)
{
    const int v = voiceAt (e.position);
    if (v < 0) return;
    if (e.mods.isPopupMenu()) { paramMenu (ctx, pid::mute (v), this); return; }
    if (auto* p = ctx.param (pid::mute (v)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getValue() >= 0.5f ? 0.0f : 1.0f);
        p->endChangeGesture();
    }
}

void SirenSongView::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (kSkyTop, 0.0f, bounds.getY(), kSkyLow, 0.0f, bounds.getBottom(), false));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.5f);

    // The view follows the singer slowly (and stays put while nobody sings).
    if (tm.voiced > 0.3f)
    {
        float lo = tm.pitch, hi = tm.pitch;
        for (int v = 0; v < kNumHarmonies; ++v)
            if (tm.harmNote[(size_t) v] >= 0) { lo = std::min (lo, tm.harmPitch[(size_t) v]); hi = std::max (hi, tm.harmPitch[(size_t) v]); }
        if (tm.sirenLevel > 0.01f) hi = std::max (hi, std::min (tm.sirenPitch, tm.pitch + 13.0f));
        const float want = 0.5f * (lo + hi);
        centre += (want - centre) * std::min (1.0f, 2.0f * tm.dt);
    }

    const auto r = plot();
    g.saveState();
    g.reduceClipRegion (bounds.reduced (2.0f).toNearestInt());

    // Note lines; C's named.
    for (int m = (int) std::floor (centre - kSpan * 0.5f); m <= (int) std::ceil (centre + kSpan * 0.5f); ++m)
    {
        const float y = yOf ((float) m);
        const bool isC = pc (m) == 0;
        g.setColour (kLine.withAlpha (isC ? 1.0f : 0.45f));
        g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
        if (isC)
        {
            g.setColour (kLabel.withAlpha (0.8f));
            g.setFont (Theme::labelFont (10.0f));
            g.drawText (noteLabel (m), juce::Rectangle<float> (r.getX() + 2.0f, y - 12.0f, 40.0f, 11.0f), juce::Justification::left);
        }
    }

    // The Veil: mist across the top, the louder the space the thicker.
    const float mist = juce::jlimit (0.0f, 1.0f, tm.veil * 6.0f + tm.sirenLevel * 0.15f * tm.voiced);
    if (mist > 0.01f)
    {
        juce::ColourGradient fog (kSiren.withAlpha (0.28f * mist), r.getCentreX(), r.getY(), kSiren.withAlpha (0.0f), r.getCentreX(), r.getY() + r.getHeight() * 0.55f, false);
        g.setGradientFill (fog);
        g.fillRect (bounds);
    }

    // Trails: where each voice has been over the last three seconds.
    const float x1 = nowX();
    const float step = (x1 - r.getX()) / (float) (Telemetry::kTrail - 1);
    auto trail = [&] (const std::array<float, Telemetry::kTrail>& t, juce::Colour col, float width)
    {
        juce::Path path;
        bool drawing = false;
        for (int i = 0; i < Telemetry::kTrail; ++i)
        {
            const float v = t[(size_t) i];
            if (v < 0.0f) { drawing = false; continue; }
            const juce::Point<float> pt (r.getX() + step * (float) i, yOf (v));
            if (! drawing) path.startNewSubPath (pt); else path.lineTo (pt);
            drawing = true;
        }
        g.setColour (col);
        g.strokePath (path, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    for (int v = 0; v < kNumHarmonies; ++v) trail (tm.harmTrail[(size_t) v], kHarm.withAlpha (0.35f), 2.0f);
    trail (tm.leadTrail, kMoon.withAlpha (0.5f), 2.5f);

    // "Now" line.
    g.setColour (kLabel.withAlpha (0.15f));
    g.drawVerticalLine ((int) x1, r.getY(), r.getBottom());

    const float on = juce::jlimit (0.0f, 1.0f, tm.voiced);
    const float breathe = 0.5f + 0.5f * (float) std::sin (tm.time * 1.7);

    // The Siren voice: a violet wisp above the moon.
    if (tm.sirenLevel > 0.01f)
    {
        const juce::Point<float> sp (x1 + 10.0f * (float) std::sin (tm.time * 0.8), yOf (tm.sirenPitch));
        const float a = on * juce::jmin (1.0f, tm.sirenLevel * 1.6f);
        glow (g, sp, 34.0f, kSiren, 0.35f * a + 0.06f * breathe * tm.sirenLevel);
        juce::Path wisp;
        wisp.startNewSubPath (sp.x - 24.0f, sp.y + 6.0f);
        wisp.cubicTo (sp.x - 10.0f, sp.y - 8.0f, sp.x + 8.0f, sp.y + 8.0f, sp.x + 26.0f, sp.y - 6.0f);
        g.setColour (kSiren.withAlpha (0.25f + 0.6f * a));
        g.strokePath (wisp, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // The lead: the moon.
    const juce::Point<float> moon (x1, yOf (tm.pitch));
    glow (g, moon, 40.0f, kMoon, 0.30f * on + 0.04f);
    g.setColour (kMoon.withAlpha (0.25f + 0.75f * on));
    g.fillEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre (moon));
    if (on > 0.3f && tm.leadNote >= 0)
    {
        g.setColour (kMoon.withAlpha (on));
        g.setFont (Theme::labelFont (11.0f));
        g.drawText (noteLabel (tm.leadNote), juce::Rectangle<float> (moon.x - 26.0f, moon.y - 30.0f, 52.0f, 16.0f), juce::Justification::centred);
    }

    // The doubles: two pearls beside the moon.
    if (tm.doubleLevel > 0.01f)
    {
        const float d = 14.0f + 26.0f * tm.doubleSpread;
        const float a = on * juce::jmin (1.0f, tm.doubleLevel * 1.4f);
        for (float side : { -1.0f, 1.0f })
        {
            const juce::Point<float> pp (moon.x + side * d, moon.y + side * 2.0f * (float) std::sin (tm.time * 5.0 + side));
            glow (g, pp, 14.0f, kPearl, 0.4f * a);
            g.setColour (kPearl.withAlpha (0.15f + 0.7f * a));
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (pp));
        }
    }

    // The harmonies.
    for (int v = 0; v < kNumHarmonies; ++v)
    {
        const bool singing = tm.harmNote[(size_t) v] >= 0;
        const float level = tm.harmLevel[(size_t) v];
        if (! singing && level < 0.02f) continue;
        const auto pos = lightPos (v);
        const float a = on * juce::jlimit (0.0f, 1.0f, level * 1.3f);
        const float size = 8.0f + 10.0f * juce::jlimit (0.0f, 1.0f, level);
        glow (g, pos, size * 2.4f, kHarm, 0.45f * a);
        g.setColour (kHarm.withAlpha (0.2f + 0.8f * a));
        g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (pos));
        g.setColour (kSkyTop);
        g.setFont (Theme::labelFont (9.5f));
        g.drawText (juce::String (v + 1), juce::Rectangle<float> (size, size).withCentre (pos), juce::Justification::centred);
        if (a > 0.2f && singing)
        {
            g.setColour (kHarm.withAlpha (a));
            g.setFont (Theme::labelFont (10.5f));
            g.drawText (noteLabel (tm.harmNote[(size_t) v]), juce::Rectangle<float> (pos.x + size * 0.5f + 4.0f, pos.y - 8.0f, 44.0f, 16.0f),
                        juce::Justification::centredLeft);
        }
    }

    // A sound change in progress: the sea goes still.
    if (tm.swap > 0.01f)
    {
        g.setColour (kSkyTop.withAlpha (0.5f * tm.swap));
        g.fillRect (bounds);
    }

    if (tm.voiced < 0.05f && tm.inDb < -70.0f)
    {
        g.setColour (kLabel.withAlpha (0.75f));
        g.setFont (Theme::labelFont (12.0f));
        g.drawText ("Sing, rap or play a vocal: every voice Siren adds lights up here", r.withTrimmedTop (r.getHeight() * 0.75f),
                    juce::Justification::centred);
    }
    g.restoreState();
}
} // namespace siren::ui
