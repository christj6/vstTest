#pragma once

#include "BandLimitedWaveTable.h"

namespace boringsynth
{

// A waveform as a stack of frames: each frame is one cycle of a different shape, band-limited on its
// own (a BandLimitedWaveTable), so a sound can move from one to the next. A waveform that never
// changes, such as a plain saw, has just one.
//
// Like the tables it's made of, it's built once, never on the audio thread, and shared by every voice.
// Each frame's levels take about 90 KB (11 levels of 2048 samples), so the frames add up.
class MultiFrameWaveTable
{
public:
    // A frame for each of cycles, at least one, each exactly WaveTable::size samples (see sampleCycle).
    explicit MultiFrameWaveTable (const std::vector<std::vector<float>>& cycles);

    int getNumFrames() const noexcept { return (int) frames.size(); }

    // Whether every frame is zero at phase 0, at every level. Notes start there, so if not, a note
    // starting at full level would click.
    bool startsAtZero() const noexcept { return everyFrameStartsAtZero; }

    const BandLimitedWaveTable& getFrame (int frame) const noexcept { return frames[(size_t) frame]; }

    // The waveform's value at a phase from 0 up to 2 pi, from one band-limited level (see
    // BandLimitedWaveTable::getLevelFor), at a position from 0 (the first frame) to 1 (the last).
    // Between two frames it blends them, sample by sample. Exactly on a frame it reads only that frame,
    // so a single frame gives exactly its own values.
    float getSample (float position, int level, double phase) const noexcept
    {
        const auto lastFrame = getNumFrames() - 1;

        // A glide's rounding can leave position a hair past 1, which mustn't reach past the last frame.
        const auto place = std::min (position * (float) lastFrame, (float) lastFrame);
        const auto frame = (int) place;
        const auto fraction = place - (float) frame;
        const auto sample = frames[(size_t) frame].getLevel (level).getSample (phase);

        if (fraction <= 0.0f)
            return sample;

        return sample + fraction * (frames[(size_t) frame + 1].getLevel (level).getSample (phase) - sample);
    }

    // The same, blending two neighbouring levels (see BandLimitedWaveTable::getLevelBlendFor).
    float getSample (float position, BandLimitedWaveTable::LevelBlend blend, double phase) const noexcept
    {
        const auto sample = getSample (position, blend.level, phase);

        if (blend.darkerAmount <= 0.0f)
            return sample;

        return sample + blend.darkerAmount * (getSample (position, blend.level + 1, phase) - sample);
    }

private:
    std::vector<BandLimitedWaveTable> frames;
    bool everyFrameStartsAtZero = true;
};

} // namespace boringsynth
