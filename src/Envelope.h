#pragma once

#include <algorithm>
#include <cmath>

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
            beginAttack (0.0);
        }
        else
        {
            level = 1.0f;
            beginDecay();
        }
    }

    // Starts the release from wherever the level is now. The release lasts releaseSeconds from
    // here, counted in samples. Later note-offs and release time changes leave it running at the same
    // slope. A new attack or decay time changes that stage's slope from its current level.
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

        releaseStartLevel = level;
        releaseLengthSamples = toSamples (settings.releaseSeconds);
        releaseSamples = 0;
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
            {
                // Counted in samples, like the decay, so long attacks take their time at any sample rate.
                const auto nextLevel = attackStartLevel + attackStep * ++attackSamples;
                level = (float) nextLevel;

                if (nextLevel >= 1.0 - endTolerance)
                {
                    level = 1.0f;
                    beginDecay();
                }

                break;
            }

            case Stage::decay:
            {
                const auto nextLevel = decayStartLevel - decayStep * ++decaySamples;
                level = (float) nextLevel;

                if (nextLevel <= settings.sustainLevel + endTolerance * decayStep)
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
                // Falls along a straight line from where the release started, reaching 0 after exactly
                // the release time (to the nearest sample).
                ++releaseSamples;
                level = (float) (releaseStartLevel * (1.0 - releaseSamples / releaseLengthSamples));

                if (releaseSamples >= releaseLengthSamples)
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

    // How long the release still has to run, or 0 outside the release.
    double getRemainingReleaseSeconds() const noexcept
    {
        if (stage != Stage::release)
            return 0.0;

        return std::max (0.0, releaseLengthSamples - releaseSamples) / sampleRate;
    }

private:
    enum class Stage { idle, attack, decay, sustain, release };

    // Rounding in a count of samples is far smaller than this, and a level this close to its target is
    // inaudibly different from it.
    static constexpr double endTolerance = 1.0e-9;

    // How long an attack still under way takes to finish if Attack is turned down to 0: as long as the
    // shortest release, so the level doesn't jump to full in one sample. A note that starts with an
    // attack of 0 still starts at full level.
    static constexpr double attackCutShortSeconds = 0.005;

    // A time as a whole number of samples, at least one, so a stage ends on the sample its time says
    // rather than one late because a parameter's value is a hair over a round number.
    double toSamples (double seconds) const noexcept
    {
        return std::max (1.0, std::round (seconds * sampleRate));
    }

    void beginAttack (double fromLevel) noexcept
    {
        stage = Stage::attack;
        attackStartLevel = fromLevel;
        attackSamples = 0;
        attackStep = getAttackStep();
    }

    void beginDecay() noexcept
    {
        stage = Stage::decay;
        decayStartLevel = 1.0;
        decaySamples = 0;
    }

    // How far the attack rises on each sample: the full range over the attack time.
    double getAttackStep() const noexcept
    {
        return 1.0 / toSamples (settings.attackSeconds > 0.0f ? (double) settings.attackSeconds : attackCutShortSeconds);
    }

    void updateSteps() noexcept
    {
        if (sampleRate <= 0.0)
            return;

        if (stage == Stage::attack)
        {
            // Start counting at the current level when the slope changes.
            const auto newAttackStep = getAttackStep();

            if (newAttackStep != attackStep)
                beginAttack (attackStartLevel + attackStep * attackSamples);
        }

        // A decay time of 0 takes a single sample.
        const auto newDecayStep = (1.0 - settings.sustainLevel) / toSamples (settings.decaySeconds);

        if (stage == Stage::decay)
        {
            // A sustain level above the current decay level is reached by the sustain glide.
            const auto current = decayStartLevel - decayStep * decaySamples;

            if (current <= settings.sustainLevel)
                stage = Stage::sustain;
            else if (newDecayStep != decayStep)
            {
                // Start counting at the current level when the slope changes.
                decayStartLevel = current;
                decaySamples = 0;
            }
        }

        decayStep = newDecayStep;
    }

    Settings settings;
    double sampleRate = 0.0;

    // Each stage counts its samples from where it started, so a step smaller than the spacing between
    // floats still adds up and every stage takes its time at any sample rate.
    double attackStep = 1.0;
    double attackStartLevel = 0.0;
    int attackSamples = 0;

    double decayStep = 1.0;
    double decayStartLevel = 1.0;
    int decaySamples = 0;

    double releaseStartLevel = 0.0;
    double releaseLengthSamples = 1.0;
    int releaseSamples = 0;
    float sustainGlideStep = 1.0f;
    float level = 0.0f;
    Stage stage = Stage::idle;
};

} // namespace boringsynth
