#pragma once
// The Siren Song display: a dark sea at night where every voice is a light.
//
//   - Height is pitch: faint lines mark every note around the singer, C's are named.
//   - The lead is the moon, at the sung pitch; its trail drifts to the left.
//   - Each harmony is a sea-teal light at the pitch it really sings, nudged left or
//     right by its pan and sized by its level, with its own trail and note name.
//   - The doubles shimmer as two pearls beside the moon (Spread sets how far).
//   - The Siren voice is a violet wisp above, and the Veil is the mist around it.
//
// Everything comes from the engine's telemetry, so the picture is exactly what Siren
// is singing. Click a harmony light to mute or unmute that voice.

#include "Controls.h"
#include "Telemetry.h"

namespace siren::ui
{
class SirenSongView : public juce::Component, public juce::SettableTooltipClient
{
public:
    SirenSongView (ParamContext& ctx, const Telemetry& tm);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    /** Which harmony light is at `p` (-1 = none). Public for tests. */
    int voiceAt (juce::Point<float> p) const;

private:
    float yOf (float midi) const;
    juce::Point<float> lightPos (int voice) const;
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (8.0f, 10.0f); }
    float nowX() const { const auto r = plot(); return r.getX() + r.getWidth() * 0.66f; }

    ParamContext& ctx;
    const Telemetry& tm;
    float centre = 62.0f;   // pitch at the middle of the view (follows the singer slowly)
};
} // namespace siren::ui
