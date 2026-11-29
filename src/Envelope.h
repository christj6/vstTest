#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace boringsynth
{

// An ADSR envelope: how a note's level changes over time. It rises from 0 to full level over the
// attack time, falls to the sustain level over the decay time, holds there while the key is down,
// and falls to 0 over the release time once the key is let go. Every stage is a straight line.
//
// It differs from juce::ADSR in three ways, each to avoid a click:
//  - Changing the sustain level while a note holds glides to the new level instead of jumping.
//  - The release always starts from the level the note is actually at, and always takes the release
//    time. (juce::ADSR recalculates it from the sustain level whenever its settings are updated,
//    which cuts a note off instantly when the sustain level is 0.)
//  - Settings can be updated on every block without disturbing a note in progress.
class Envelope
{
public:
    struct Settings
    {
        float attackSeconds = 0.0f;
        float decaySeconds = 0.0f;
        float sustainLevel = 1.0f; // 0 to 1
        float releaseSeconds = 0.0f;
    };

    // How long a change of sustain level takes to glide through the whole range.
    static constexpr double sustainGlideSeconds = 0.02;

    void setSampleRate (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        sustainGlideStep = (float) (1.0 / (sustainGlideSeconds * sampleRate));
        updateSteps();
    }

    // Takes effect from the next sample; call it as often as the settings might change.
    void setSettings (const Settings& newSettings) noexcept
    {
        settings = newSettings;
        updateSteps();
    }

    // Starts the attack from silence. With an attack time of 0 the note starts at full level.
    void noteOn() noexcept
    {
        if (settings.attackSeconds > 0.0f)
        {
            level = 0.0f;
            stage = Stage::attack;
        }
        else
        {
            level = 1.0f;
            beginDecay();
        }
    }

    // Starts the release from wherever the level is now. The release lasts releaseSeconds from
    // here. Later note-offs and release time changes leave it running at the same slope. A new
    // attack or decay time changes that stage's slope from its current level.
    void noteOff() noexcept
    {
        if (stage == Stage::idle || stage == Stage::release)
            return;

        if (settings.releaseSeconds <= 0.0f || level <= 0.0f)
        {
            level = 0.0f;
            stage = Stage::idle;
            return;
        }

        releaseStep = (float) (level / (settings.releaseSeconds * sampleRate));
        stage = Stage::release;
    }

    // Returns the level for this sample (0 to 1), then moves on to the next one.
    float getNextSample() noexcept
    {
        const auto current = level;

        switch (stage)
        {
            case Stage::idle:
                break;

            case Stage::attack:
                level += attackStep;

                if (level >= 1.0f)
                {
                    level = 1.0f;
                    beginDecay();
                }

                break;

            case Stage::decay:
            {
                const auto nextLevel = decayStartLevel - decayStep * ++decaySamples;
                level = (float) nextLevel;

                if (nextLevel <= settings.sustainLevel)
                {
                    level = settings.sustainLevel;
                    stage = Stage::sustain;
                }

                break;
            }

            case Stage::sustain:
                // Glide towards the sustain level, in case it has changed.
                if (level < settings.sustainLevel)
                    level = std::min (level + sustainGlideStep, settings.sustainLevel);
                else if (level > settings.sustainLevel)
                    level = std::max (level - sustainGlideStep, settings.sustainLevel);

                break;

            case Stage::release:
                level -= releaseStep;

                if (level <= 0.0f)
                {
                    level = 0.0f;
                    stage = Stage::idle;
                }

                break;
        }

        return current;
    }

    // False once the release has finished (or before the first note).
    bool isActive() const noexcept { return stage != Stage::idle; }

    // The level the next sample will have, without moving on.
    float getLevel() const noexcept { return level; }

    double getRemainingReleaseSeconds() const noexcept
    {
        if (stage != Stage::release)
            return 0.0;

        // Bound the remaining samples using the largest rounding error a float subtraction can
        // make at this level. The spacing between floats only shrinks as the level falls.
        const auto rounding = 0.5 * ((double) level - std::nextafter (level, 0.0f));
        const auto minimumStep = releaseStep - rounding;
        return minimumStep > 0.0 ? std::ceil (level / minimumStep) / sampleRate
                                 : std::numeric_limits<double>::infinity();
    }

private:
    enum class Stage { idle, attack, decay, sustain, release };

    void beginDecay() noexcept
    {
        stage = Stage::decay;
        decayStartLevel = 1.0;
        decaySamples = 0;
    }

    void updateSteps() noexcept
    {
        if (sampleRate <= 0.0)
            return;

        // An attack or decay time of 0 takes a single sample.
        attackStep = settings.attackSeconds > 0.0f ? (float) (1.0 / (settings.attackSeconds * sampleRate)) : 1.0f;
        const auto newDecayStep = settings.decaySeconds > 0.0f ? (1.0 - settings.sustainLevel) / (settings.decaySeconds * sampleRate) : 1.0;

        if (stage == Stage::decay)
        {
            // A sustain level above the current decay level is reached by the sustain glide.
            if (level <= settings.sustainLevel)
                stage = Stage::sustain;
            else if (newDecayStep != decayStep)
            {
                // Start counting at the current level when the slope changes.
                decayStartLevel -= decayStep * decaySamples;
                decaySamples = 0;
            }
        }

        decayStep = newDecayStep;
    }

    Settings settings;
    double sampleRate = 0.0;
    float attackStep = 1.0f;

    // Count samples along the decay so a step smaller than the spacing between floats accumulates.
    double decayStep = 1.0;
    double decayStartLevel = 1.0;
    int decaySamples = 0;

    float releaseStep = 0.0f;
    float sustainGlideStep = 1.0f;
    float level = 0.0f;
    Stage stage = Stage::idle;
};

} // namespace boringsynth
