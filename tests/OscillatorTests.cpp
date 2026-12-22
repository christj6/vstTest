#include "TestHelpers.h"

#include "BoringSynthProcessor.h"
#include "Oscillator.h"
#include "Waveforms.h"

#include <juce_dsp/juce_dsp.h>

// Oscillator tests: the wave tables and the oscillator on their own, compared with std::sin and
// checked for aliasing.

namespace testing
{

namespace
{

// Accuracy limit for a sine read from the table. The theoretical worst case for linear
// interpolation with 2048 samples is about 1.2e-6; this leaves room for float rounding.
constexpr double maxSineError = 2.0e-6;

float sine (double phase) { return (float) std::sin (phase); }

// A sawtooth rising from -1 to 1 over each cycle, with every harmonic. Only used here, to test
// the band-limiting on a waveform that needs it.
float sawtooth (double phase) { return (float) (phase / juce::MathConstants<double>::pi - 1.0); }

const boringsynth::WaveTable& plainSineTable()
{
    static const boringsynth::WaveTable table { boringsynth::sampleCycle (sine) };
    return table;
}

// A table of one frame, of a shape.
boringsynth::MultiFrameWaveTable oneFrameOf (float (*shape) (double))
{
    return boringsynth::MultiFrameWaveTable (std::vector<std::vector<float>> { boringsynth::sampleCycle (shape) });
}

const boringsynth::MultiFrameWaveTable& sineTable()
{
    static const auto table = oneFrameOf (sine);
    return table;
}

const boringsynth::MultiFrameWaveTable& sawtoothTable()
{
    static const auto table = oneFrameOf (sawtooth);
    return table;
}

const boringsynth::BandLimitedWaveTable& bandLimitedSine() { return sineTable().getFrame (0); }
const boringsynth::BandLimitedWaveTable& bandLimitedSawtooth() { return sawtoothTable().getFrame (0); }

// The samples a table holds, read back at their exact positions.
std::vector<float> samplesOf (const boringsynth::WaveTable& table)
{
    std::vector<float> samples ((size_t) boringsynth::WaveTable::size);

    for (int i = 0; i < boringsynth::WaveTable::size; ++i)
        samples[(size_t) i] = table.getSample (juce::MathConstants<double>::twoPi * i / boringsynth::WaveTable::size);

    return samples;
}

//==============================================================================
void testTableMatchesSine()
{
    // Read the table at a million phases spread over the whole cycle, landing between samples
    // in every possible position.
    double largestError = 0.0;

    for (int i = 0; i < 1000000; ++i)
    {
        const auto phase = std::fmod (i * 0.6180339887498949, 1.0) * juce::MathConstants<double>::twoPi;
        largestError = std::max (largestError, std::abs ((double) plainSineTable().getSample (phase) - std::sin (phase)));
    }

    std::printf ("      table vs std::sin: largest error %.2e (%.1f dB)\n", largestError, toDecibels (largestError));
    check (largestError < maxSineError, "the sine table matches std::sin to within 2e-6");
}

void testTableEdges()
{
    check (plainSineTable().getSample (0.0) == 0.0f, "the sine table is exactly 0 at phase 0");
    check (std::abs (plainSineTable().getSample (juce::MathConstants<double>::halfPi) - 1.0f) < 1.0e-6f,
           "the sine table peaks at 1 a quarter of the way through the cycle");

    // The largest phase below 2 pi can round to the very end of the table.
    const auto justUnderTwoPi = std::nextafter (juce::MathConstants<double>::twoPi, 0.0);
    const auto sample = plainSineTable().getSample (justUnderTwoPi);
    check (std::isfinite (sample) && std::abs (sample) < 1.0e-6f, "reading at the very end of the cycle stays inside the table");
}

void testBandLimitedSineLevels()
{
    // A sine has only one harmonic, so band-limiting should leave every level a sine.
    double largestError = 0.0;

    for (int level = 0; level < boringsynth::BandLimitedWaveTable::numLevels; ++level)
    {
        for (int i = 0; i < 100000; ++i)
        {
            const auto phase = std::fmod (i * 0.6180339887498949, 1.0) * juce::MathConstants<double>::twoPi;
            largestError = std::max (largestError,
                                     std::abs ((double) bandLimitedSine().getLevel (level).getSample (phase) - std::sin (phase)));
        }
    }

    std::printf ("      band-limited sine, all %d levels vs std::sin: largest error %.2e (%.1f dB)\n",
                 boringsynth::BandLimitedWaveTable::numLevels, largestError, toDecibels (largestError));
    check (largestError < maxSineError, "every level of the band-limited sine is still a sine");
}

void testBandLimitedHarmonics()
{
    // Each level of a sawtooth should keep its harmonics up to the level's limit, unchanged, and
    // have none above it.
    std::vector<float> original ((size_t) boringsynth::WaveTable::size);

    for (int i = 0; i < boringsynth::WaveTable::size; ++i)
        original[(size_t) i] = sawtooth (juce::MathConstants<double>::twoPi * i / boringsynth::WaveTable::size);

    const auto originalHarmonics = harmonicsOf (original);
    double largestAboveLimit = 0.0, largestChangeBelow = 0.0;

    for (int level = 0; level < boringsynth::BandLimitedWaveTable::numLevels; ++level)
    {
        const auto limit = boringsynth::BandLimitedWaveTable::getHarmonicLimit (level);
        const auto harmonics = harmonicsOf (samplesOf (bandLimitedSawtooth().getLevel (level)));

        for (size_t k = 1; k < harmonics.size(); ++k)
        {
            if ((int) k <= limit)
                largestChangeBelow = std::max (largestChangeBelow, std::abs (harmonics[k] - originalHarmonics[k]));
            else
                largestAboveLimit = std::max (largestAboveLimit, harmonics[k]);
        }
    }

    std::printf ("      sawtooth levels: largest harmonic above a level's limit %.2e (%.1f dB), "
                 "largest change to one below it %.2e\n",
                 largestAboveLimit, toDecibels (largestAboveLimit), largestChangeBelow);
    check (largestAboveLimit < 1.0e-5, "no level keeps a harmonic above its limit");
    check (largestChangeBelow < 1.0e-5, "every level keeps the harmonics below its limit unchanged");
}

void testLevelSelection()
{
    // Across the whole audible range, at two sample rates, the chosen level should have every
    // harmonic below Nyquist, and the next richer level should not.
    const auto& table = bandLimitedSawtooth();
    int wrongChoices = 0, checked = 0;

    for (auto rate : { 44100.0, 48000.0 })
    {
        for (auto frequency = 20.0; frequency < rate / 2.0; frequency *= 1.01)
        {
            const auto phaseDelta = juce::MathConstants<double>::twoPi * frequency / rate;
            const auto& chosen = table.getTableFor (phaseDelta);
            int level = 0;

            while (&table.getLevel (level) != &chosen)
                ++level;

            const auto fits = [phaseDelta] (int limit) { return limit * phaseDelta < juce::MathConstants<double>::pi; };
            const auto richerWouldAlias = level == 0 || ! fits (boringsynth::BandLimitedWaveTable::getHarmonicLimit (level - 1));

            if (! fits (boringsynth::BandLimitedWaveTable::getHarmonicLimit (level)) || ! richerWouldAlias)
                ++wrongChoices;

            ++checked;
        }
    }

    std::printf ("      checked the level chosen at %d pitches: %d wrong\n", checked, wrongChoices);
    check (wrongChoices == 0, "each pitch reads the richest level that doesn't alias");
}

// For the aliasing tests: a note at about 5 kHz (48 kHz sample rate), whose harmonics below Nyquist
// are at 5, 10, 15 and 20 kHz. Without band-limiting, its higher harmonics fold back to unrelated
// frequencies.
//
// The pitch is chosen so exactly 427 cycles fit in 4096 samples: every real harmonic then lands on
// a multiple of FFT bin 427, and anything elsewhere in the spectrum is aliasing (or noise).
constexpr int aliasTestLength = 4096;
constexpr int aliasTestCycles = 427;
const double aliasTestPhaseDelta = juce::MathConstants<double>::twoPi * aliasTestCycles / aliasTestLength;

// The loudest frequency in `output` that isn't a harmonic of the note, in dB relative to the note.
double loudestAlias (const std::vector<float>& output)
{
    const auto harmonics = harmonicsOf (output);
    double loudest = 0.0;

    for (size_t k = 1; k < harmonics.size(); ++k)
        if (k % aliasTestCycles != 0)
            loudest = std::max (loudest, harmonics[k]);

    return toDecibels (loudest / harmonics[aliasTestCycles]);
}

// The same, in dB below full scale: for a wave with little or no fundamental left at that pitch.
double loudestAliasLevel (const std::vector<float>& output)
{
    const auto harmonics = harmonicsOf (output);
    double loudest = 0.0;

    for (size_t k = 1; k < harmonics.size(); ++k)
        if (k % aliasTestCycles != 0)
            loudest = std::max (loudest, harmonics[k]);

    return toDecibels (loudest);
}

// The aliasing test note played by an oscillator.
std::vector<float> playAliasTestNote (const boringsynth::MultiFrameWaveTable& table)
{
    boringsynth::Oscillator oscillator (table);
    std::vector<float> output (aliasTestLength);

    for (auto& sample : output)
        sample = oscillator.getNextSample (aliasTestPhaseDelta);

    return output;
}

void testNoAliasing()
{
    // The same note read from level 0, which keeps every harmonic, for comparison.
    std::vector<float> unlimited (aliasTestLength);
    double phase = 0.0;

    for (auto& sample : unlimited)
    {
        sample = bandLimitedSawtooth().getLevel (0).getSample (phase);
        phase = std::fmod (phase + aliasTestPhaseDelta, juce::MathConstants<double>::twoPi);
    }

    const auto bandLimitedAlias = loudestAlias (playAliasTestNote (sawtoothTable()));
    const auto unlimitedAlias = loudestAlias (unlimited);
    std::printf ("      5 kHz sawtooth: loudest alias %.1f dB below the fundamental band-limited, "
                 "%.1f dB without band-limiting\n", -bandLimitedAlias, -unlimitedAlias);
    check (bandLimitedAlias < -80.0, "a high sawtooth note has no audible aliasing");
    check (unlimitedAlias > -40.0, "(the same note without band-limiting does alias, so the check above means something)");
}

void testOscillatorMatchesSine()
{
    // Run the oscillator at a range of pitches and follow the same phase by hand with std::sin.
    double largestError = 0.0;

    for (auto frequency : { 20.0, 440.0, 5000.0, 15000.0, 23000.0 })
    {
        boringsynth::Oscillator oscillator (sineTable());
        const auto phaseDelta = juce::MathConstants<double>::twoPi * frequency / 48000.0;
        double referencePhase = 0.0;

        for (int i = 0; i < 48000; ++i)
        {
            largestError = std::max (largestError, std::abs ((double) oscillator.getNextSample (phaseDelta) - std::sin (referencePhase)));
            referencePhase += phaseDelta;

            if (referencePhase >= juce::MathConstants<double>::twoPi)
                referencePhase -= juce::MathConstants<double>::twoPi;
        }
    }

    std::printf ("      oscillator vs std::sin, 20 Hz to 23 kHz: largest error %.2e (%.1f dB)\n",
                 largestError, toDecibels (largestError));
    check (largestError < maxSineError, "the oscillator matches std::sin to within 2e-6 at every pitch");
}

void testOscillatorFollowsPitchChanges()
{
    // Played low first, then at the high test note, it should move to the level that suits that: if it
    // stayed on the low note's richer level, the high note would alias.
    boringsynth::Oscillator oscillator (sawtoothTable());

    for (int i = 0; i < 100; ++i)
        oscillator.getNextSample (0.01);

    std::vector<float> output (aliasTestLength);

    for (auto& sample : output)
        sample = oscillator.getNextSample (aliasTestPhaseDelta);

    const auto alias = loudestAlias (output);
    std::printf ("      low note, then 5 kHz on the same oscillator: loudest alias %.1f dB below the fundamental\n", -alias);
    check (alias < -80.0, "the oscillator reads the level for the pitch it's given now, not an earlier one");
}

void testOscillatorAtNyquist()
{
    // At or above Nyquist the oscillator is silent and its phase holds still, so afterwards it
    // carries on exactly where it would have.
    boringsynth::Oscillator steady (sineTable());
    boringsynth::Oscillator interrupted (sineTable());

    for (int i = 0; i < 3; ++i)
    {
        steady.getNextSample (0.1);
        interrupted.getNextSample (0.1);
    }

    const auto atNyquist = interrupted.getNextSample (juce::MathConstants<double>::pi);
    const auto aboveNyquist = interrupted.getNextSample (4.0);
    check (atNyquist == 0.0f && aboveNyquist == 0.0f, "the oscillator is silent at and above Nyquist");
    check (steady.getNextSample (0.1) == interrupted.getNextSample (0.1), "its phase holds still while it's silent");
}

//==============================================================================
const boringsynth::WaveformTables& waveformTables()
{
    static const boringsynth::WaveformTables tables;
    return tables;
}

const char* waveformName (int waveform)
{
    return boringsynth::waveformNames[waveform].toRawUTF8();
}

void testWaveformLoudness()
{
    // Every waveform is scaled to the sine's RMS, 1 / sqrt (2).
    const auto sineRms = 1.0 / std::sqrt (2.0);
    double worstDifference = 0.0;

    for (int waveform = 0; waveform < boringsynth::waveformNames.size(); ++waveform)
    {
        const auto rms = rmsOf (samplesOf (waveformTables().get (waveform).getFrame (0).getLevel (0)));
        std::printf ("      %-8s RMS %.4f (%+.2f dB from the sine)\n", waveformName (waveform), rms, toDecibels (rms / sineRms));
        worstDifference = std::max (worstDifference, std::abs (toDecibels (rms / sineRms)));
    }

    check (worstDifference < 0.1, "every waveform is within 0.1 dB of the sine's loudness (RMS)");
}

void testWaveformsStartAtZero()
{
    // Notes start at phase 0, so a waveform that isn't zero there would click at every note on.
    double largest = 0.0;

    for (int waveform = 0; waveform < boringsynth::waveformNames.size(); ++waveform)
        for (int level = 0; level < boringsynth::BandLimitedWaveTable::numLevels; ++level)
            largest = std::max (largest, (double) std::abs (waveformTables().get (waveform).getFrame (0).getLevel (level).getSample (0.0)));

    std::printf ("      largest value at phase 0, any waveform and level: %.2e\n", largest);
    check (largest < 1.0e-5, "every waveform starts at zero, so notes start without a click");
}

void testWaveformShapes()
{
    // Each waveform's richest level should match its ideal shape, except right next to a jump,
    // where band-limiting necessarily rounds the corner and rings a little.
    double worst = 0.0;

    for (int waveform = 0; waveform < boringsynth::firstWavetable; ++waveform)
    {
        double largestError = 0.0;

        for (int i = 0; i < 10000; ++i)
        {
            const auto phase = juce::MathConstants<double>::twoPi * i / 10000.0;
            const auto cyclePosition = i / 10000.0;
            const auto nearJump = (waveform == 2 && std::abs (cyclePosition - 0.5) < 0.02)
                               || (waveform == 3 && (cyclePosition < 0.02 || std::abs (cyclePosition - 0.5) < 0.02 || cyclePosition > 0.98));

            if (nearJump)
                continue;

            const auto ideal = boringsynth::waveformGain (waveform) * boringsynth::waveformShape (waveform, phase);
            largestError = std::max (largestError, (double) std::abs (waveformTables().get (waveform).getFrame (0).getLevel (0).getSample (phase) - ideal));
        }

        std::printf ("      %-8s largest difference from its ideal shape %.4f\n", waveformName (waveform), largestError);
        worst = std::max (worst, largestError);
    }

    check (worst < 0.02, "every waveform has the shape its name says (away from jumps)");
}

void testWaveformsDontAlias()
{
    double worst = -1000.0;

    for (int waveform = 0; waveform < boringsynth::waveformNames.size(); ++waveform)
    {
        const auto alias = loudestAlias (playAliasTestNote (waveformTables().get (waveform)));
        std::printf ("      %-8s at 5 kHz: loudest alias %.1f dB below the fundamental\n", waveformName (waveform), -alias);
        worst = std::max (worst, alias);
    }

    check (worst < -80.0, "no waveform has audible aliasing at a high note");
}

void testCrossfadeBetweenTables()
{
    // While switching tables, the output should blend from the old waveform to the new one, reading
    // both at the same phase, then be exactly the new waveform.
    const auto& saw = waveformTables().get (2);
    const auto& square = waveformTables().get (3);
    boringsynth::Oscillator fading (saw), sawOnly (saw), squareOnly (square);
    constexpr int fadeLength = 100;

    for (int i = 0; i < 50; ++i)
    {
        fading.getNextSample (0.05);
        sawOnly.getNextSample (0.05);
        squareOnly.getNextSample (0.05);
    }

    fading.setTable (square, fadeLength);
    double largestBlendError = 0.0;
    bool exactAfterFade = true;

    for (int i = 1; i <= 2 * fadeLength; ++i)
    {
        const auto out = fading.getNextSample (0.05);
        const auto from = sawOnly.getNextSample (0.05);
        const auto to = squareOnly.getNextSample (0.05);

        if (i < fadeLength)
            largestBlendError = std::max (largestBlendError, (double) std::abs (out - (from + (float) i / fadeLength * (to - from))));
        else
            exactAfterFade = exactAfterFade && out == to;
    }

    check (largestBlendError < 1.0e-6, "switching waveform blends the two over the crossfade");
    check (exactAfterFade, "after the crossfade the output is exactly the new waveform");

    // Switching at once, even to the table it's already fading to, ends the fade there and then: the
    // table it was fading from may be gone, as when a note ends part-way through and a new one starts.
    boringsynth::Oscillator interrupted (saw), squareAlone (square);
    interrupted.setTable (square, fadeLength);
    interrupted.getNextSample (0.05);
    squareAlone.getNextSample (0.05);
    interrupted.setTable (square, 0);
    bool exactAtOnce = true;

    for (int i = 0; i < fadeLength; ++i)
        exactAtOnce = exactAtOnce && interrupted.getNextSample (0.05) == squareAlone.getNextSample (0.05);

    check (exactAtOnce, "switching at once ends a fade still under way, even to the same table");
}

//==============================================================================
// Three frames different enough that one read in place of another can't pass: a sine, a sawtooth, and
// a sine two octaves up.
float threeFrameShape (int frame, double phase)
{
    return frame == 0 ? sine (phase) : frame == 1 ? sawtooth (phase) : sine (4.0 * phase);
}

const boringsynth::MultiFrameWaveTable& threeFrameTable()
{
    static const boringsynth::MultiFrameWaveTable table (std::vector<std::vector<float>> {
        boringsynth::sampleCycle ([] (double phase) { return threeFrameShape (0, phase); }),
        boringsynth::sampleCycle ([] (double phase) { return threeFrameShape (1, phase); }),
        boringsynth::sampleCycle ([] (double phase) { return threeFrameShape (2, phase); }) });
    return table;
}

// Whether every level of two band-limited tables holds exactly the same samples.
bool sameLevels (const boringsynth::BandLimitedWaveTable& a, const boringsynth::BandLimitedWaveTable& b)
{
    for (int level = 0; level < boringsynth::BandLimitedWaveTable::numLevels; ++level)
        if (samplesOf (a.getLevel (level)) != samplesOf (b.getLevel (level)))
            return false;

    return true;
}

void testFramesAreBandLimitedSeparately()
{
    check (threeFrameTable().getNumFrames() == 3, "a table of three frames has three frames");

    // Each frame should be exactly what its shape gives band-limited on its own, at every level.
    bool allSame = true;

    for (int frame = 0; frame < 3; ++frame)
    {
        const boringsynth::BandLimitedWaveTable alone { boringsynth::sampleCycle ([frame] (double phase) { return threeFrameShape (frame, phase); }) };
        allSame = allSame && sameLevels (threeFrameTable().getFrame (frame), alone);
    }

    check (allSame, "every frame holds its own shape, band-limited on its own");
    check (! sameLevels (threeFrameTable().getFrame (0), threeFrameTable().getFrame (1))
               && ! sameLevels (threeFrameTable().getFrame (0), threeFrameTable().getFrame (2)),
           "(the frames do differ, so the check above means something)");
}

void testSingleFrameTable()
{
    const boringsynth::BandLimitedWaveTable alone { boringsynth::sampleCycle (sawtooth) };
    check (sawtoothTable().getNumFrames() == 1, "a table made from one shape has one frame");
    check (sameLevels (sawtoothTable().getFrame (0), alone), "its frame is that shape, band-limited");
}

void testWaveformsAreSingleFrames()
{
    bool allSingle = true;

    for (int waveform = 0; waveform < boringsynth::firstWavetable; ++waveform)
        allSingle = allSingle && waveformTables().get (waveform).getNumFrames() == 1;

    check (allSingle, "every waveform before the wavetables is a table of one frame");
}

void testBlendingFrames()
{
    // With three frames: exactly a frame at 0, 0.5 and 1, and an even blend of two midway between. At a
    // low pitch's level and a high one's, and both frames should read the same.
    double largestOnFrame = 0.0, largestBetween = 0.0;
    const auto& table = threeFrameTable();

    for (auto phaseDelta : { 0.01, 1.0 })
    {
        const auto level = boringsynth::BandLimitedWaveTable::getLevelFor (phaseDelta);

        for (int i = 0; i < 1000; ++i)
        {
            const auto phase = juce::MathConstants<double>::twoPi * i / 1000.0;
            const auto frame = [&] (int number) { return table.getFrame (number).getLevel (level).getSample (phase); };

            for (auto [position, number] : { std::pair { 0.0f, 0 }, std::pair { 0.5f, 1 }, std::pair { 1.0f, 2 } })
                largestOnFrame = std::max (largestOnFrame, (double) std::abs (table.getSample (position, level, phase) - frame (number)));

            largestBetween = std::max (largestBetween, (double) std::abs (table.getSample (0.25f, level, phase) - 0.5f * (frame (0) + frame (1))));
            largestBetween = std::max (largestBetween, (double) std::abs (table.getSample (0.75f, level, phase) - 0.5f * (frame (1) + frame (2))));
        }
    }

    std::printf ("      three frames: largest difference %.2e on a frame, %.2e midway between two\n", largestOnFrame, largestBetween);
    check (largestOnFrame == 0.0, "exactly on a frame, a table reads exactly that frame");
    check (largestBetween < 1.0e-6, "midway between two frames, a table reads an even blend of them");

    // A glide's rounding can leave a position a hair past the end.
    const auto pastTheEnd = std::nextafter (1.0f, 2.0f);
    check (table.getSample (pastTheEnd, 0, 1.0) == table.getSample (1.0f, 0, 1.0), "a position just past the end reads the last frame");

    // Position does nothing to a table of one frame.
    bool sameAtEveryPosition = true;

    for (auto position : { 0.0f, 0.3f, 1.0f })
        for (int i = 0; i < 1000; ++i)
            sameAtEveryPosition = sameAtEveryPosition
                               && sawtoothTable().getSample (position, 0, juce::MathConstants<double>::twoPi * i / 1000.0)
                                      == bandLimitedSawtooth().getLevel (0).getSample (juce::MathConstants<double>::twoPi * i / 1000.0);

    check (sameAtEveryPosition, "a table of one frame reads exactly that frame at every position");
}

void testOscillatorReadsAtPosition()
{
    // The oscillator should read the table at the position it's given, following the phase, including
    // the table it's fading from.
    boringsynth::Oscillator oscillator (threeFrameTable());
    double phase = 0.0, largestDifference = 0.0;

    for (int i = 0; i < 4096; ++i)
    {
        const auto expected = threeFrameTable().getSample (0.3f, boringsynth::BandLimitedWaveTable::getLevelBlendFor (0.05), phase);
        largestDifference = std::max (largestDifference, (double) std::abs (oscillator.getNextSample (0.05, 0.3f) - expected));
        phase = std::fmod (phase + 0.05, juce::MathConstants<double>::twoPi);
    }

    check (largestDifference == 0.0, "the oscillator reads a table at the position it's given");

    boringsynth::Oscillator fading (threeFrameTable()), fromOnly (threeFrameTable()), toOnly (sawtoothTable());
    fading.setTable (sawtoothTable(), 100);
    double largestBlendError = 0.0;

    for (int i = 1; i < 100; ++i)
    {
        const auto out = fading.getNextSample (0.05, 0.8f);
        const auto from = fromOnly.getNextSample (0.05, 0.8f);
        const auto to = toOnly.getNextSample (0.05, 0.8f);
        largestBlendError = std::max (largestBlendError, (double) std::abs (out - (from + (float) i / 100.0f * (to - from))));
    }

    check (largestBlendError < 1.0e-6, "a crossfade from a table reads it at the position too");
}

void testSineToSawFrames()
{
    const auto& table = waveformTables().get (boringsynth::sineToSawWaveform);
    const auto lastFrame = table.getNumFrames() - 1;
    check (table.getNumFrames() == 8, "Sine to Saw has eight frames");

    // Its first frame is a sine and its last the saw.
    double firstError = 0.0, lastError = 0.0;

    for (int i = 0; i < 10000; ++i)
    {
        const auto phase = juce::MathConstants<double>::twoPi * i / 10000.0;
        firstError = std::max (firstError, std::abs ((double) table.getFrame (0).getLevel (0).getSample (phase) - std::sin (phase)));

        if (std::abs (i / 10000.0 - 0.5) >= 0.02) // away from the saw's jump
            lastError = std::max (lastError, (double) std::abs (table.getFrame (lastFrame).getLevel (0).getSample (phase)
                                                                - waveformTables().get (boringsynth::sawWaveform).getFrame (0).getLevel (0).getSample (phase)));
    }

    std::printf ("      Sine to Saw: first frame vs std::sin %.2e, last frame vs Saw %.2e\n", firstError, lastError);
    check (firstError < maxSineError, "Sine to Saw's first frame is a sine");
    check (lastError < 1.0e-3, "Sine to Saw's last frame is the saw");

    // Every frame, and every blend, is as loud as the sine.
    const auto sineRms = 1.0 / std::sqrt (2.0);
    double worst = 0.0;

    for (int step = 0; step <= 28; ++step)
    {
        std::vector<float> samples ((size_t) boringsynth::WaveTable::size);

        for (int i = 0; i < boringsynth::WaveTable::size; ++i)
            samples[(size_t) i] = table.getSample ((float) step / 28.0f, 0, juce::MathConstants<double>::twoPi * i / boringsynth::WaveTable::size);

        worst = std::max (worst, std::abs (toDecibels (rmsOf (samples) / sineRms)));
    }

    std::printf ("      Sine to Saw across Position: at most %.3f dB from the sine's loudness\n", worst);
    check (worst < 0.1, "Sine to Saw stays within 0.1 dB of the sine's loudness at every position");

    // Every frame starts at zero, at every level, so notes start without a click.
    double largestAtStart = 0.0;

    for (int frame = 0; frame <= lastFrame; ++frame)
        for (int level = 0; level < boringsynth::BandLimitedWaveTable::numLevels; ++level)
            largestAtStart = std::max (largestAtStart, (double) std::abs (table.getFrame (frame).getLevel (level).getSample (0.0)));

    std::printf ("      Sine to Saw's largest value at phase 0, any frame and level: %.2e\n", largestAtStart);
    check (largestAtStart < 1.0e-5, "every frame of Sine to Saw starts at zero");
}

void testSineToSawDoesntAlias()
{
    double worst = -1000.0;

    for (int step = 0; step <= 10; ++step)
    {
        boringsynth::Oscillator oscillator (waveformTables().get (boringsynth::sineToSawWaveform));
        std::vector<float> output (aliasTestLength);

        for (auto& sample : output)
            sample = oscillator.getNextSample (aliasTestPhaseDelta, (float) step / 10.0f);

        worst = std::max (worst, loudestAlias (output));
    }

    std::printf ("      Sine to Saw at 5 kHz, across Position: loudest alias %.1f dB below the fundamental\n", -worst);
    check (worst < -80.0, "Sine to Saw has no audible aliasing at a high note, at any position");
}

//==============================================================================
// One cycle of a table at a position and level.
std::vector<float> cycleAt (const boringsynth::MultiFrameWaveTable& table, float position, int level)
{
    std::vector<float> samples ((size_t) boringsynth::WaveTable::size);

    for (int i = 0; i < boringsynth::WaveTable::size; ++i)
        samples[(size_t) i] = table.getSample (position, level, juce::MathConstants<double>::twoPi * i / boringsynth::WaveTable::size);

    return samples;
}

void testWavetableLibrary()
{
    const auto sineRms = 1.0 / std::sqrt (2.0);
    bool allHaveFrames = true, framesDiffer = true;
    int totalFrames = 0;
    double worstLoudness = 0.0, worstStart = 0.0, worstAlias = -1000.0, worstPeak = 0.0;

    // Past the end of the tables, asking for a waveform gives the sine.
    const auto lastHasATable = &waveformTables().get (boringsynth::importedWaveform - 1) != &waveformTables().get (boringsynth::sineWaveform);

    for (int waveform = boringsynth::firstWavetable; waveform < boringsynth::importedWaveform; ++waveform)
    {
        const auto& table = waveformTables().get (waveform);
        const auto numFrames = table.getNumFrames();
        totalFrames += numFrames;
        allHaveFrames = allHaveFrames && numFrames > 1 && numFrames <= 64;

        // Between frames as well as on them, 8 steps to each gap.
        const auto numSteps = (numFrames - 1) * 8;
        double loudness = 0.0, peak = 0.0, alias = -1000.0;

        for (int step = 0; step <= numSteps; ++step)
        {
            const auto position = (float) step / (float) numSteps;
            const auto cycle = cycleAt (table, position, 0);
            loudness = std::max (loudness, std::abs (toDecibels (rmsOf (cycle) / sineRms)));

            for (auto sample : cycle)
                peak = std::max (peak, (double) std::abs (sample));
        }

        for (int step = 0; step <= 8; ++step)
        {
            boringsynth::Oscillator oscillator (table);
            std::vector<float> output (aliasTestLength);

            for (auto& sample : output)
                sample = oscillator.getNextSample (aliasTestPhaseDelta, (float) step / 8.0f);

            alias = std::max (alias, loudestAliasLevel (output));
        }

        double atStart = 0.0;

        for (int frame = 0; frame < numFrames; ++frame)
            for (int level = 0; level < boringsynth::BandLimitedWaveTable::numLevels; ++level)
                atStart = std::max (atStart, (double) std::abs (table.getFrame (frame).getLevel (level).getSample (0.0)));

        framesDiffer = framesDiffer && samplesOf (table.getFrame (0).getLevel (0)) != samplesOf (table.getFrame (numFrames - 1).getLevel (0));

        std::printf ("      %-13s %2d frames: loudness within %.2f dB, peak %.2f, at phase 0 %.1e, alias %.1f dB\n",
                     waveformName (waveform), numFrames, loudness, peak, atStart, -alias);

        worstLoudness = std::max (worstLoudness, loudness);
        worstPeak = std::max (worstPeak, peak);
        worstStart = std::max (worstStart, atStart);
        worstAlias = std::max (worstAlias, alias);
    }

    std::printf ("      %d frames in all, about %.1f MB\n", totalFrames, totalFrames * 11 * 2049 * 4 / 1.0e6);

    const auto start = juce::Time::getMillisecondCounterHiRes();
    boringsynth::WaveformTables built;
    std::printf ("      building every table: %.0f ms\n", juce::Time::getMillisecondCounterHiRes() - start);

    check (lastHasATable, "there's a table for every waveform name");
    check (allHaveFrames, "every wavetable has several frames, 64 at most");
    check (framesDiffer, "every wavetable's first and last frames differ");
    check (worstLoudness < 0.5, "every wavetable stays within 0.5 dB of the sine's loudness at every position");
    check (worstPeak < 3.0, "no wavetable's peak is more than 3 times the sine's");
    check (worstStart < 1.0e-5, "every frame of every wavetable starts at zero, at every level");
    check (worstAlias < -80.0, "no wavetable has audible aliasing at a high note, at any position");
}

void testWavetablesAreWhatTheirNamesSay()
{
    // Each table's harmonics at its first and last frames (index 1 is the fundamental), so a table
    // can't end up under the wrong name, each compared to its strongest.
    const auto harmonicsAt = [] (int waveform, float position)
    {
        auto harmonics = harmonicsOf (cycleAt (waveformTables().get (waveform), position, 0));
        harmonics[0] = 0.0;
        const auto strongest = *std::max_element (harmonics.begin(), harmonics.end());

        for (auto& harmonic : harmonics)
            harmonic /= strongest;

        return harmonics;
    };

    const auto strongestHarmonic = [] (const std::vector<double>& harmonics)
    {
        return (int) std::distance (harmonics.begin(), std::max_element (harmonics.begin(), harmonics.end()));
    };

    const auto largestEven = [] (const std::vector<double>& harmonics)
    {
        double largest = 0.0;

        for (size_t k = 2; k < 64; k += 2)
            largest = std::max (largest, harmonics[k]);

        return largest;
    };

    using namespace boringsynth;

    const auto pulseStart = harmonicsAt (pulseWidthWaveform, 0.0f), pulseEnd = harmonicsAt (pulseWidthWaveform, 1.0f);
    check (largestEven (pulseStart) < 1.0e-3 && std::abs (pulseStart[3] - 1.0 / 3.0) < 0.01 && largestEven (pulseEnd) > 0.1,
           "Pulse Width starts as a square, with no even harmonics, and gains them as it narrows");

    const auto syncStart = harmonicsAt (hardSyncWaveform, 0.0f), syncEnd = harmonicsAt (hardSyncWaveform, 1.0f);
    check (syncStart[2] < 1.0e-3 && syncStart[3] < 1.0e-3 && strongestHarmonic (syncEnd) == 8,
           "Hard Sync starts as a sine, and ends strongest at harmonic 8");

    const auto sweepStart = harmonicsAt (fmSweepWaveform, 0.0f), sweepEnd = harmonicsAt (fmSweepWaveform, 1.0f);
    check (sweepStart[2] < 1.0e-3 && sweepStart[3] < 1.0e-3 && largestEven (sweepEnd) > 0.1,
           "FM Sweep starts as a sine, and gains even harmonics too");

    const auto hollowStart = harmonicsAt (fmHollowWaveform, 0.0f), hollowEnd = harmonicsAt (fmHollowWaveform, 1.0f);
    check (hollowStart[3] < 1.0e-3 && largestEven (hollowEnd) < 1.0e-3 && hollowEnd[5] > 0.1,
           "FM Hollow starts as a sine, and gains only odd harmonics");

    const auto foldStart = harmonicsAt (wavefoldWaveform, 0.0f), foldEnd = harmonicsAt (wavefoldWaveform, 1.0f);
    check (foldStart[3] < 0.01 && largestEven (foldEnd) < 1.0e-3 && strongestHarmonic (foldEnd) > 3,
           "Wavefold starts as nearly a sine, and ends with odd harmonics stronger than the fundamental");

    const auto formantStart = harmonicsAt (formantWaveform, 0.0f), formantEnd = harmonicsAt (formantWaveform, 1.0f);
    check (strongestHarmonic (formantStart) == 1 && strongestHarmonic (formantEnd) >= 10 && strongestHarmonic (formantEnd) <= 14,
           "Formant's hump of harmonics slides from the fundamental to around harmonic 12");

    const auto harmonicsStart = harmonicsAt (harmonicsWaveform, 0.0f), harmonicsEnd = harmonicsAt (harmonicsWaveform, 1.0f);
    check (strongestHarmonic (harmonicsStart) == 1 && harmonicsStart[2] < 1.0e-3 && strongestHarmonic (harmonicsEnd) == 8 && harmonicsEnd[7] < 1.0e-3,
           "Harmonics goes from the fundamental alone to harmonic 8 alone");
}

void testEveryCopySharesTheTables()
{
    std::unique_ptr<juce::AudioProcessor> first (createPluginFilter()), second (createPluginFilter());
    auto* a = dynamic_cast<boringsynth::BoringSynthProcessor*> (first.get());
    auto* b = dynamic_cast<boringsynth::BoringSynthProcessor*> (second.get());
    check (a != nullptr && b != nullptr && &a->getWaveformTables() == &b->getWaveformTables(),
           "every copy of the plug-in reads the same tables");
}

void testOscillatorReadsFirstFrame()
{
    // By default the oscillator reads a table's first frame, the same as that frame's shape alone. At a
    // low pitch and a high one, as each reads a different level.
    double largestDifference = 0.0;

    for (auto phaseDelta : { 0.01, 1.0 })
    {
        boringsynth::Oscillator several (threeFrameTable());
        boringsynth::Oscillator first (sineTable());

        for (int i = 0; i < 4096; ++i)
            largestDifference = std::max (largestDifference, (double) std::abs (several.getNextSample (phaseDelta) - first.getNextSample (phaseDelta)));
    }

    std::printf ("      three-frame table vs its first frame alone: largest difference %.2e\n", largestDifference);
    check (largestDifference == 0.0, "the oscillator plays a table's first frame");

    // And a crossfade away from it fades out that frame.
    boringsynth::Oscillator several (threeFrameTable());
    boringsynth::Oscillator first (sineTable());
    several.setTable (sawtoothTable(), 100);
    first.setTable (sawtoothTable(), 100);
    double largestFadeDifference = 0.0;

    for (int i = 0; i < 200; ++i)
        largestFadeDifference = std::max (largestFadeDifference, (double) std::abs (several.getNextSample (0.05) - first.getNextSample (0.05)));

    check (largestFadeDifference == 0.0, "a crossfade away from a table fades out its first frame");
}

} // namespace

void testSecondChangeDuringCrossfade()
{
    // Sine to triangle, then back to sine 100 samples into the 480-sample fade, as fast automation might.
    // The second fade should start from the blend being heard, so nothing jumps: the largest step stays
    // close to a plain sine's.
    const auto& sine = waveformTables().get (boringsynth::sineWaveform);
    const auto& triangle = waveformTables().get (boringsynth::triangleWaveform);
    constexpr double phaseDelta = 0.01;
    constexpr int fadeLength = 480;
    boringsynth::Oscillator changing (sine), sineOnly (sine), triangleOnly (triangle);
    float previous = changing.getNextSample (phaseDelta), largestStep = 0.0f, plainLargestStep = 0.0f, previousSine = sineOnly.getNextSample (phaseDelta);
    triangleOnly.getNextSample (phaseDelta);
    double largestBlendError = 0.0;
    changing.setTable (triangle, fadeLength);

    for (int i = 1; i < 2000; ++i)
    {
        if (i == 101)
            changing.setTable (sine, fadeLength);

        const auto out = changing.getNextSample (phaseDelta);
        const auto sineValue = sineOnly.getNextSample (phaseDelta);
        const auto triangleValue = triangleOnly.getNextSample (phaseDelta);
        largestStep = std::max (largestStep, std::abs (out - previous));
        plainLargestStep = std::max (plainLargestStep, std::abs (sineValue - previousSine));
        previous = out;
        previousSine = sineValue;

        // From sample 101 on: the blend at 100/480 of the way to triangle, fading back to sine.
        if (i > 101 && i < 101 + fadeLength)
        {
            const auto heldBlend = sineValue + (100.0f / fadeLength) * (triangleValue - sineValue);
            const auto progress = (float) (i - 100) / fadeLength;
            largestBlendError = std::max (largestBlendError, (double) std::abs (out - (heldBlend + progress * (sineValue - heldBlend))));
        }
    }

    std::printf ("      two changes 100 samples apart: largest step %.5f (a plain sine's %.5f), blend error %.2e\n", largestStep,
                 plainLargestStep, largestBlendError);
    check (largestStep < 1.2f * plainLargestStep, "changing waveform again during a crossfade doesn't jump");
    check (largestBlendError < 1.0e-6, "a second change fades from the blend being heard");

    // Repeated changes between the same two tables combine their contributions.
    boringsynth::Oscillator busy (sine);
    previous = busy.getNextSample (phaseDelta);
    largestStep = 0.0f;

    for (int i = 1; i < 2000; ++i)
    {
        if (i % 20 == 0 && i <= 120)
            busy.setTable (waveformTables().get ((i / 20) % 2), fadeLength);

        const auto out = busy.getNextSample (phaseDelta);
        largestStep = std::max (largestStep, std::abs (out - previous));
        previous = out;
    }

    std::printf ("      six changes 20 samples apart: largest step %.5f\n", largestStep);
    check (largestStep < 1.2f * plainLargestStep, "a burst of waveform changes stays smooth");
}

void testFullCrossfadeDropsSmallestShare()
{
    const auto& tables = waveformTables();
    constexpr int fadeLength = 480;
    boringsynth::Oscillator changing (tables.get (0));
    const auto fadeTo = [&] (int waveform, int samples)
    {
        changing.setTable (tables.get (waveform), fadeLength);

        for (int i = 0; i < samples; ++i)
            changing.getNextSample (0.01);
    };

    // Halfway to the second table, a third of the way to the third, then a quarter of the way to
    // the fourth: all four now contribute equally. Give the fifth table just one sample, holding
    // phase still so we can compare the next fade with one that skipped the fifth table entirely.
    fadeTo (1, 240);
    fadeTo (2, 160);
    fadeTo (3, 120);
    auto expected = changing;
    changing.setTable (tables.get (4), fadeLength);
    changing.getNextSample (0.0);
    changing.setTable (tables.get (5), fadeLength);
    expected.setTable (tables.get (5), fadeLength);

    check (! changing.isReading (tables.get (4)), "a full crossfade drops the newest table when it has the smallest share");

    float largestError = 0.0f;

    for (int i = 0; i < fadeLength; ++i)
        largestError = std::max (largestError, std::abs (changing.getNextSample (0.01) - expected.getNextSample (0.01)));

    check (largestError < 1.0e-6f, "the four retained tables are scaled back to their original blend");

    // This time the fourth table is the one that played for only a sample.
    changing.setTable (tables.get (0), 0);
    fadeTo (1, 240);
    fadeTo (2, 160);
    fadeTo (3, 1);
    fadeTo (4, 120);
    changing.setTable (tables.get (5), fadeLength);
    check (! changing.isReading (tables.get (3)) && changing.isReading (tables.get (4)),
           "a full crossfade keeps the newest table when an older one has a smaller share");
}

void testCrossfadeEndsAboveNyquist()
{
    // A waveform change made while the pitch is bent past Nyquist (silent) still ends on time, so when
    // the pitch comes back down the oscillator plays only the new table.
    const auto& saw = waveformTables().get (boringsynth::sawWaveform);
    const auto& square = waveformTables().get (boringsynth::squareWaveform);
    boringsynth::Oscillator fading (saw), squareOnly (square);
    fading.setTable (square, 100);

    for (int i = 0; i < 200; ++i)
    {
        fading.getNextSample (4.0);
        squareOnly.getNextSample (4.0);
    }

    bool same = true;

    for (int i = 0; i < 500; ++i)
        same = same && fading.getNextSample (0.05) == squareOnly.getNextSample (0.05);

    check (same, "a crossfade keeps counting while the oscillator is silent above Nyquist");
}

void testBrightnessFollowsPitchSmoothly()
{
    // Just either side of each pitch where the level changes, the sawtooth should sound almost the same:
    // the next darker level is blended in as the pitch rises, rather than switched in at once.
    double largestJump = 0.0;
    bool bothFit = true;

    // The last level's limit, the fundamental alone, is at Nyquist itself, where the oscillator goes silent.
    for (int level = 1; level < boringsynth::BandLimitedWaveTable::numLevels - 1; ++level)
    {
        const auto harmonics = (double) boringsynth::BandLimitedWaveTable::getHarmonicLimit (level);
        const auto below = juce::MathConstants<double>::pi / (harmonics * 1.0001);
        const auto above = juce::MathConstants<double>::pi / (harmonics * 0.9999);
        const auto blendBelow = boringsynth::BandLimitedWaveTable::getLevelBlendFor (below);
        const auto blendAbove = boringsynth::BandLimitedWaveTable::getLevelBlendFor (above);

        for (auto [delta, blend] : { std::pair { below, blendBelow }, std::pair { above, blendAbove } })
        {
            const auto darker = std::min (blend.level + 1, boringsynth::BandLimitedWaveTable::numLevels - 1);
            bothFit = bothFit && boringsynth::BandLimitedWaveTable::getHarmonicLimit (blend.level) * delta < juce::MathConstants<double>::pi
                   && boringsynth::BandLimitedWaveTable::getHarmonicLimit (darker) * delta < juce::MathConstants<double>::pi;
        }

        for (int i = 0; i < 2048; ++i)
        {
            const auto phase = juce::MathConstants<double>::twoPi * i / 2048.0;
            largestJump = std::max (largestJump, (double) std::abs (sawtoothTable().getSample (0.0f, blendBelow, phase)
                                                                    - sawtoothTable().getSample (0.0f, blendAbove, phase)));
        }
    }

    std::printf ("      across every level change: largest difference %.2e\n", largestJump);
    check (largestJump < 1.0e-3, "a saw's brightness changes smoothly as its pitch crosses from one level to the next");
    check (bothFit, "both blended levels keep every harmonic below Nyquist");
}

void runOscillatorTests()
{
    testTableMatchesSine();
    testTableEdges();
    testBandLimitedSineLevels();
    testBandLimitedHarmonics();
    testLevelSelection();
    testNoAliasing();
    testOscillatorMatchesSine();
    testOscillatorFollowsPitchChanges();
    testOscillatorAtNyquist();
    testWaveformLoudness();
    testWaveformsStartAtZero();
    testWaveformShapes();
    testWaveformsDontAlias();
    testCrossfadeBetweenTables();
    testFramesAreBandLimitedSeparately();
    testSingleFrameTable();
    testWaveformsAreSingleFrames();
    testBlendingFrames();
    testOscillatorReadsAtPosition();
    testSineToSawFrames();
    testSineToSawDoesntAlias();
    testWavetableLibrary();
    testWavetablesAreWhatTheirNamesSay();
    testEveryCopySharesTheTables();
    testOscillatorReadsFirstFrame();
    testSecondChangeDuringCrossfade();
    testFullCrossfadeDropsSmallestShare();
    testCrossfadeEndsAboveNyquist();
    testBrightnessFollowsPitchSmoothly();
}

} // namespace testing
