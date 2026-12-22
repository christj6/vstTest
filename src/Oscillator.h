#pragma once

#include "MultiFrameWaveTable.h"

#include <array>

namespace boringsynth
{

// Produces a waveform one sample at a time by reading a MultiFrameWaveTable. It holds only the wave's
// phase; the caller decides the pitch and where to read in the table's frames on every sample, which
// is how pitch bends and Position glide. Each sample blends the two table levels that suit that pitch
// (see BandLimitedWaveTable::getLevelBlendFor), so none of the waveform's harmonics go past the Nyquist
// frequency and its brightness follows the pitch smoothly. That's the aliasing that matters; reading
// between a table's points along straight lines leaves faint errors of its own (about -118 dB for a
// sine), and whatever comes after, such as the output's clipping, can add more.
class Oscillator
{
public:
    // How many waveforms one change of waveform can still be fading from. Only changes faster than one
    // every crossfade can fill them all.
    static constexpr int maxFadingTables = 4;

    // Tables must outlive the oscillator. They're shared, so the oscillator never changes them.
    explicit Oscillator (const MultiFrameWaveTable& waveTable) : table (&waveTable) {}

    // Switches to another waveform. With crossfadeSamples of 0 it switches at once, which is right
    // when a note starts, and ends any fade still under way, even to the same table: the tables it was
    // fading from mustn't be read again. Otherwise it fades from what it's playing now to the new
    // waveform over that many samples, reading them at the same phase. A change part-way through a fade
    // keeps the largest contributions to the blend, up to maxFadingTables.
    void setTable (const MultiFrameWaveTable& newTable, int crossfadeSamples) noexcept
    {
        if (crossfadeSamples <= 0)
        {
            table = &newTable;
            numFading = 0;
            fadeRemaining = 0;
            return;
        }

        if (&newTable == table)
            return;

        // What's heard now becomes the blend being faded from: the tables already fading, scaled by how
        // far the fade has gone, plus the current table for the rest.
        const auto progress = numFading > 0 ? (float) (fadeLength - fadeRemaining) / (float) fadeLength : 1.0f;

        for (int i = 0; i < numFading; ++i)
            fading[(size_t) i].weight *= 1.0f - progress;

        addFading (*table, progress);
        table = &newTable;
        fadeLength = crossfadeSamples;
        fadeRemaining = crossfadeSamples;
    }

    // Whether the oscillator may read this table: the one it plays or one it's fading from.
    bool isReading (const MultiFrameWaveTable& candidate) const noexcept
    {
        if (&candidate == table)
            return true;

        for (int i = 0; i < numFading; ++i)
            if (fading[(size_t) i].table == &candidate)
                return true;

        return false;
    }

    // Starts the wave again from the beginning of its cycle.
    void reset() noexcept { phase = 0.0; }

    // Returns the next sample (-1 to 1) and moves the phase on by phaseDelta radians, which is
    // 2 pi times the frequency divided by the sample rate. position is where to read in the table's
    // frames, from 0 (the first) to 1 (the last).
    //
    // At or above the Nyquist frequency (half the sample rate, a phaseDelta of pi) the wave would
    // alias, so it's silent there instead. The phase holds still, so the wave carries on smoothly
    // if the pitch comes back down, and it never moves by more than pi per sample, so wrapping it
    // once is always enough. A waveform crossfade keeps counting down while silent, so it ends on
    // time either way.
    float getNextSample (double phaseDelta, float position = 0.0f) noexcept
    {
        // Counted in whole samples, so the fade ends on exactly its last sample.
        const auto isFading = numFading > 0 && --fadeRemaining > 0;

        if (numFading > 0 && ! isFading)
            numFading = 0;

        if (phaseDelta >= juce::MathConstants<double>::pi)
            return 0.0f;

        // Finding the levels takes a search, and a held note's pitch rarely changes.
        if (phaseDelta != levelPhaseDelta)
        {
            levels = BandLimitedWaveTable::getLevelBlendFor (phaseDelta);
            levelPhaseDelta = phaseDelta;
        }

        auto sample = table->getSample (position, levels, phase);

        if (isFading)
        {
            const auto progress = (float) (fadeLength - fadeRemaining) / (float) fadeLength;
            auto previousSample = 0.0f;

            for (int i = 0; i < numFading; ++i)
                previousSample += fading[(size_t) i].weight * fading[(size_t) i].table->getSample (position, levels, phase);

            sample = previousSample + progress * (sample - previousSample);
        }

        phase += phaseDelta;

        if (phase >= juce::MathConstants<double>::twoPi)
            phase -= juce::MathConstants<double>::twoPi;

        return sample;
    }

private:
    struct FadingTable
    {
        const MultiFrameWaveTable* table = nullptr;
        float weight = 0.0f; // its share of the blend being faded from; the shares add up to 1
    };

    // Adds a table to the blend being faded from. With every slot taken, the smallest share is dropped
    // and the rest scaled up to make up for it.
    void addFading (const MultiFrameWaveTable& fadingTable, float weight) noexcept
    {
        if (weight <= 0.0f)
            return;

        for (int i = 0; i < numFading; ++i)
        {
            if (fading[(size_t) i].table == &fadingTable)
            {
                fading[(size_t) i].weight += weight;
                return;
            }
        }

        if (numFading < maxFadingTables)
        {
            fading[(size_t) numFading++] = { &fadingTable, weight };
            return;
        }

        // The table that just started playing may itself have the smallest share.
        auto* smallest = &fading.front();

        for (auto& entry : fading)
            if (entry.weight < smallest->weight)
                smallest = &entry;

        if (weight > smallest->weight)
            *smallest = { &fadingTable, weight };

        auto total = 0.0f;

        for (const auto& entry : fading)
            total += entry.weight;

        for (auto& entry : fading)
            entry.weight /= total;
    }

    const MultiFrameWaveTable* table;
    std::array<FadingTable, maxFadingTables> fading {}; // the waveforms being faded out, if any
    int numFading = 0;
    int fadeLength = 1;    // samples the current crossfade lasts
    int fadeRemaining = 0; // samples of it still to go
    double phase = 0.0;
    BandLimitedWaveTable::LevelBlend levels;   // the band-limited levels for the pitch below
    double levelPhaseDelta = 0.0; // 0 finds level 0, so it's right before the first search too
};

} // namespace boringsynth
