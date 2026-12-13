#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>

namespace boringsynth
{

// The LFO's shapes, in the order the LFO Shape parameter lists them. A DAW saves the choice as its
// position in this list, so the order is permanent: new shapes go at the end. They have the first four
// waveforms' names, but the list is its own, as wavetables can be waveforms and can't be LFO shapes.
inline const juce::StringArray lfoShapeNames { "Sine", "Triangle", "Saw", "Square" };
constexpr int sineLfoShape = 0, triangleLfoShape = 1, sawLfoShape = 2, squareLfoShape = 3;

// The LFO's wave, one sample at a time, in one of its shapes (positions in lfoShapeNames).
//
// Every shape runs from exactly -1 to 1 and starts at 0, rising. The sine and triangle are exact. The
// saw's and square's jumps, which would click on the volume or the filter cutoff, become straight
// ramps lasting a fixed number of samples whatever the rate, like the amp envelope's shortest release.
// Elsewhere the square is flat at exactly 1 and -1, and the saw rises in a straight line from -1 to 1.
//
// Like Oscillator, it holds only the phase; the caller passes how far it moves on each sample.
//
// A change of shape, or a restart, can fade from the wave as it was (the "outgoing" wave, which
// carries on in its old shape from its old phase) to the new one, so nothing jumps. One that comes
// part-way through another fade fades from the value the LFO last gave instead, held steady: the
// blend it was in the middle of can't carry on as a single wave.
class Lfo
{
public:
    // Starts the wave again from the beginning of its cycle at once, with no fade.
    void reset() noexcept
    {
        phase = 0.0;
        fadeRemaining = 0;
        hasLimitedValue = false;
    }

    // Starts the wave again from newPhase (0 up to 2 pi; by default the beginning of its cycle),
    // fading from where it had got to over crossfadeSamples samples.
    void restart (int crossfadeSamples, double newPhase = 0.0) noexcept
    {
        startFade (crossfadeSamples);
        phase = newPhase;
        hasLimitedValue = false;
    }

    // How far through its cycle the wave is, from 0 up to 2 pi.
    double getPhase() const noexcept { return phase; }

    // Switches to another shape. With crossfadeSamples of 0 it switches at once; otherwise it fades
    // from the old shape to the new one over that many samples, so a change doesn't jump.
    void setShape (int newShape, int crossfadeSamples) noexcept
    {
        if (newShape == shape)
            return;

        startFade (crossfadeSamples);
        shape = newShape;
        hasLimitedValue = false;
    }

    // Returns the next value (-1 to 1) and moves the phase on by phaseDelta radians (2 pi times the
    // rate divided by the sample rate). The saw's and square's jumps take jumpSamples samples. LFO
    // rates are far below the sample rate, so wrapping the phase once is always enough.
    //
    // The ramps' width in phase depends on the rate, so a change of rate can land the phase somewhere
    // else on a ramp, or put it on one. The wave therefore never moves faster than a ramp does: two
    // (the whole range) in jumpSamples. At a steady rate nothing moves that fast except the ramps, which
    // it leaves exactly as they are; after a sudden change of rate the wave glides there instead.
    float getNextSample (double phaseDelta, double jumpSamples) noexcept
    {
        const auto jumpWidth = phaseDelta * jumpSamples;
        auto value = limitSlope (getValue (shape, phase, jumpWidth), jumpSamples);

        if (fadeRemaining > 0)
        {
            // Counted in whole samples, so the fade ends on exactly its last sample.
            if (--fadeRemaining > 0)
            {
                const auto progress = (float) (fadeLength - fadeRemaining) / (float) fadeLength;
                const auto outgoingValue = outgoingHeld ? heldValue : getValue (outgoingShape, outgoingPhase, jumpWidth);
                value = outgoingValue + progress * (value - outgoingValue);
            }

            advance (outgoingPhase, phaseDelta);
        }

        advance (phase, phaseDelta);
        lastValue = value;
        return value;
    }

    // A shape's value at a phase from 0 up to 2 pi, with its jumps (if it has any) spread over
    // jumpWidth radians, centred on where the jump would be. jumpWidth must be below pi.
    static float getValue (int shape, double phase, double jumpWidth) noexcept
    {
        constexpr auto pi = juce::MathConstants<double>::pi;

        // From -pi up to pi, so the saw's and square's falling jumps are at either end and their
        // rising ones (the square's) in the middle.
        const auto x = phase < pi ? phase : phase - 2.0 * pi;
        const auto halfJump = 0.5 * jumpWidth;
        const auto distanceFromEnd = pi - std::abs (x);
        const auto sign = x < 0.0 ? -1.0 : 1.0;

        switch (shape)
        {
            case triangleLfoShape:
                return (float) (std::abs (x) <= 0.5 * pi ? x / (0.5 * pi) : sign * (2.0 - std::abs (x) / (0.5 * pi)));

            case sawLfoShape:
                // Rises from -1 to 1 over the whole cycle except the jump, then falls back.
                if (distanceFromEnd < halfJump)
                    return (float) (sign * distanceFromEnd / halfJump);

                return (float) (x / (pi - halfJump));

            case squareLfoShape:
                // Rises through 0 at phase 0 and falls through it at pi, each over jumpWidth.
                if (distanceFromEnd < halfJump)
                    return (float) (sign * distanceFromEnd / halfJump);

                if (std::abs (x) < halfJump)
                    return (float) (x / halfJump);

                return (float) sign;

            default:
                return (float) std::sin (phase);
        }
    }

private:
    int shape = sineLfoShape;
    double phase = 0.0;

    // What's being faded out, while fadeRemaining is above 0: a wave carrying on in its old shape
    // from its old phase, or, if outgoingHeld, a value held steady.
    int outgoingShape = sineLfoShape;
    double outgoingPhase = 0.0;
    bool outgoingHeld = false;
    float heldValue = 0.0f;
    int fadeLength = 1;    // samples the current crossfade lasts; never 0, as the fade divides by it
    int fadeRemaining = 0; // samples of it still to go

    float lastValue = 0.0f; // the value getNextSample last returned

    // The current wave's last value after limitSlope, unless it has just started, restarted or changed
    // shape, when the crossfade (if any) takes care of the jump instead.
    float limitedValue = 0.0f;
    bool hasLimitedValue = false;

    float limitSlope (float value, double jumpSamples) noexcept
    {
        if (hasLimitedValue && jumpSamples > 0.0)
        {
            // A little more than a ramp's slope, so rounding never touches the ramps themselves.
            const auto maxStep = (float) (2.0 * 1.001 / jumpSamples);
            value = std::clamp (value, limitedValue - maxStep, limitedValue + maxStep);
        }

        limitedValue = value;
        hasLimitedValue = true;
        return value;
    }

    // Begins fading out the wave as it is now. If a fade began on this same sample, it keeps fading
    // from that fade's outgoing wave, starting over: so a chord, whose notes each restart the LFO on
    // the same sample, fades once from where the LFO was. If a fade is part-way through, it fades from
    // the value the LFO last gave, held, rather than jumping back to that fade's start.
    void startFade (int crossfadeSamples) noexcept
    {
        if (crossfadeSamples <= 0)
        {
            fadeRemaining = 0;
            return;
        }

        if (fadeRemaining <= 0)
        {
            outgoingShape = shape;
            outgoingPhase = phase;
            outgoingHeld = false;
        }
        else if (fadeRemaining < fadeLength)
        {
            heldValue = lastValue;
            outgoingHeld = true;
        }

        fadeLength = crossfadeSamples;
        fadeRemaining = crossfadeSamples;
    }

    static void advance (double& wavePhase, double phaseDelta) noexcept
    {
        wavePhase += phaseDelta;

        if (wavePhase >= juce::MathConstants<double>::twoPi)
            wavePhase -= juce::MathConstants<double>::twoPi;
    }
};

} // namespace boringsynth
