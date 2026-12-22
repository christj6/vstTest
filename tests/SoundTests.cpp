#include "TestHelpers.h"

#include "Envelope.h"

#include <array>

// Sound tests: the waveforms, the amp envelope and the filter, rendered through the whole plug-in.

namespace testing
{

namespace
{

constexpr int sine = 0, saw = 2, square = 3, sineToSaw = 4;

ProcessorSetUp withWaveform (int waveform)
{
    return [waveform] (juce::AudioProcessor& p) { setParameter (p, "waveform", (float) waveform); };
}

ProcessorSetUp withPosition (int waveform, float percent)
{
    return [waveform, percent] (juce::AudioProcessor& p)
    {
        setParameter (p, "waveform", (float) waveform);
        setParameter (p, "wavetablePosition", percent);
    };
}

void testPositionLeavesSingleFramesAlone()
{
    bool allSame = true;

    for (auto waveform : { sine, saw, square })
        allSame = allSame && render ({ .events = heldNote, .setUp = withWaveform (waveform) })
                                 == render ({ .events = heldNote, .setUp = withPosition (waveform, 80.0f) });

    check (allSame, "Position does nothing to a waveform of one frame");
}

void testSineToSawMorphs()
{
    // A note's level is 0.1 of the table's, so these are a tenth of the tables' own differences.
    const auto toSine = largestDifference (render ({ .events = heldNote, .setUp = withPosition (sineToSaw, 0.0f) }),
                                           render ({ .events = heldNote, .setUp = withWaveform (sine) }));
    const auto toSaw = largestDifference (render ({ .events = heldNote, .setUp = withPosition (sineToSaw, 100.0f) }),
                                          render ({ .events = heldNote, .setUp = withWaveform (saw) }));
    std::printf ("      Sine to Saw: at 0 %% within %.2e of the sine, at 100 %% within %.2e of the saw\n", toSine, toSaw);
    check (toSine < 1.0e-6, "Sine to Saw at Position 0 % plays the sine");
    check (toSaw < 1.0e-3, "Sine to Saw at Position 100 % plays the saw");

    // Midway it's neither, and as loud as the sine.
    const auto midway = render ({ .events = heldNote, .setUp = withPosition (sineToSaw, 50.0f) });
    const auto sineNote = render ({ .events = heldNote, .setUp = withWaveform (sine) });
    const auto sawNote = render ({ .events = heldNote, .setUp = withWaveform (saw) });
    const auto loudness = toDecibels (rmsBetween (midway, 4800, 48000) / rmsBetween (sineNote, 4800, 48000));
    std::printf ("      Sine to Saw at 50 %%: %+.2f dB from the sine\n", loudness);
    check (largestDifference (midway, sineNote) > 0.02 && largestDifference (midway, sawNote) > 0.02,
           "Sine to Saw at Position 50 % is neither the sine nor the saw");
    check (std::abs (loudness) < 0.2, "Sine to Saw at Position 50 % is as loud as the sine");
}

void testWavetablesPlayThroughThePlugIn()
{
    // Every wavetable, at three positions: as loud as the sine, and not all the same sound.
    const auto sineRms = rmsBetween (render ({ .events = heldNote }), 4800, 48000);
    double worst = 0.0;
    bool positionsDiffer = true;

    for (int waveform = sineToSaw; waveform < 12; ++waveform)
    {
        const auto start = render ({ .events = heldNote, .setUp = withPosition (waveform, 0.0f) });
        const auto end = render ({ .events = heldNote, .setUp = withPosition (waveform, 100.0f) });
        const auto middle = render ({ .events = heldNote, .setUp = withPosition (waveform, 37.0f) });

        for (const auto* rendered : { &start, &middle, &end })
            worst = std::max (worst, std::abs (toDecibels (rmsBetween (*rendered, 4800, 48000) / sineRms)));

        positionsDiffer = positionsDiffer && largestDifference (start, end) > 0.01 && largestDifference (start, middle) > 0.01;
    }

    std::printf ("      every wavetable at A4, three positions: at most %.2f dB from the sine\n", worst);
    check (worst < 1.0, "every wavetable plays within 1 dB of the sine's loudness at A4");
    check (positionsDiffer, "every wavetable sounds different at different positions");

    // A wave whose energy is in its higher harmonics loses it on high notes, as they pass Nyquist. How
    // much is reported here, and in DESIGN.md.
    const std::vector<TimedMessage> highNote { { 0, noteOn (96) } };
    const auto highSine = rmsBetween (render ({ .events = highNote }), 4800, 48000);

    for (int waveform = sineToSaw; waveform < 12; ++waveform)
    {
        const auto end = render ({ .events = highNote, .setUp = withPosition (waveform, 100.0f) });
        std::printf ("      waveform %2d at C7, Position 100 %%: %+.1f dB from the sine\n", waveform, toDecibels (rmsBetween (end, 4800, 48000) / highSine));
    }
}

void testPositionGlides()
{
    // Moved from 0 % to 100 % at the start of a block, Position should take 20 ms (960 samples) to get
    // there: halfway at the halfway point, then exactly where a note there all along would be.
    const auto atStart = render ({ .events = heldNote, .setUp = withPosition (sineToSaw, 0.0f) });
    const auto atMiddle = render ({ .events = heldNote, .setUp = withPosition (sineToSaw, 50.0f) });
    const auto atEnd = render ({ .events = heldNote, .setUp = withPosition (sineToSaw, 100.0f) });
    const auto moved = render ({ .events = heldNote,
                                 .setUp = withPosition (sineToSaw, 0.0f),
                                 .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                 {
                                     if (blockStart == changeSample)
                                         setParameter (p, "wavetablePosition", 100.0f);
                                 } });

    constexpr int glideLength = 960;
    const auto halfway = (size_t) (changeSample + glideLength / 2 - 1);
    const auto errorAtHalfway = std::abs (moved[halfway] - atMiddle[halfway]);
    std::printf ("      halfway through the glide: %.2e from a note at 50 %%\n", (double) errorAtHalfway);

    check (std::equal (moved.begin(), moved.begin() + changeSample, atStart.begin()), "before Position moves, the note is unchanged");
    check (errorAtHalfway < 1.0e-3f, "halfway through its 20 ms glide, Position is halfway there");
    check (std::equal (moved.begin() + changeSample + glideLength, moved.end(), atEnd.begin() + changeSample + glideLength),
           "after the glide, the note is exactly at the new position");
}

void testNoteStartsAtPosition()
{
    // Position moves between two notes. The second should start there, not glide from the old value.
    constexpr int secondNote = 20 * 512;
    const std::vector<TimedMessage> twoNotes { { 0, noteOn (69) }, { 4800, noteOff (69) }, { secondNote, noteOn (69) } };
    const auto movedBetween = render ({ .events = twoNotes,
                                        .setUp = withPosition (sineToSaw, 0.0f),
                                        .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                        {
                                            if (blockStart == 10 * 512)
                                                setParameter (p, "wavetablePosition", 100.0f);
                                        } });
    const auto thereAllAlong = render ({ .events = twoNotes, .setUp = withPosition (sineToSaw, 100.0f) });
    check (std::equal (movedBetween.begin() + secondNote, movedBetween.end(), thereAllAlong.begin() + secondNote),
           "a note starts at the current position, without gliding to it");
}

void testPositionDoesntDependOnBlockSize()
{
    // 1 and 64 divide changeSample, so Position moves at the same moment in every render.
    const auto renderInBlocks = [] (int blockSize)
    {
        return render ({ .blockSize = blockSize,
                         .events = heldNote,
                         .setUp = withPosition (sineToSaw, 30.0f),
                         .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                         {
                             if (blockStart == changeSample)
                                 setParameter (p, "wavetablePosition", 90.0f);
                         } });
    };

    const auto in512 = renderInBlocks (512);
    check (renderInBlocks (1) == in512 && renderInBlocks (64) == in512, "Position's glide doesn't depend on the host's block size");
}

void testStolenNoteKeepsItsPosition()
{
    // Sixteen notes, then a seventeenth, which steals a voice. At Position 100 %, Sine to Saw is the saw,
    // so the whole thing should sound like saws, including the stolen note as it fades out.
    std::vector<TimedMessage> events;

    for (int i = 0; i < 16; ++i)
        events.push_back ({ 0, noteOn (40 + i) });

    constexpr int stealSample = 4800;
    events.push_back ({ stealSample, noteOn (70) });

    const auto quieter = [] (juce::AudioProcessor& p) { setParameter (p, "volume", -12.0f); };
    const auto wavetable = render ({ .numSamples = 9600, .events = events,
                                     .setUp = [=] (juce::AudioProcessor& p) { quieter (p); withPosition (sineToSaw, 100.0f) (p); } });
    const auto saws = render ({ .numSamples = 9600, .events = events,
                                .setUp = [=] (juce::AudioProcessor& p) { quieter (p); withWaveform (saw) (p); } });
    const auto difference = largestDifference (wavetable, saws);
    std::printf ("      stolen note at Position 100 %% vs the saw: largest difference %.2e\n", difference);
    check (difference < 1.0e-3, "a stolen note fades out at the position it was at");
}

//==============================================================================
struct PositionEnvelopeSettings
{
    float knob = 0.0f, amount = 0.0f, attack = 0.0f, decay = 0.3f, sustain = 0.0f, release = 0.3f;
};

ProcessorSetUp withPositionEnvelope (const PositionEnvelopeSettings& s, int waveform = sineToSaw)
{
    return [s, waveform] (juce::AudioProcessor& p)
    {
        withPosition (waveform, s.knob) (p);
        setParameter (p, "positionAttack", s.attack);
        setParameter (p, "positionDecay", s.decay);
        setParameter (p, "positionSustain", s.sustain);
        setParameter (p, "positionRelease", s.release);
        setParameter (p, "positionEnvAmount", s.amount);
    };
}

boringsynth::Envelope makeEnvelope (const PositionEnvelopeSettings& s)
{
    boringsynth::Envelope envelope;
    envelope.setSampleRate (testSampleRate);
    envelope.setSettings ({ s.attack, s.decay, s.sustain / 100.0f, s.release });
    envelope.noteOn();
    return envelope;
}

void testPositionEnvelopeSweepsPosition()
{
    // Through its attack and decay to its sustain, up and down from the knob, and in both directions.
    double worst = 0.0;

    for (const PositionEnvelopeSettings s : { PositionEnvelopeSettings { 20.0f, 60.0f, 0.05f, 0.3f, 30.0f, 0.3f },
                                              PositionEnvelopeSettings { 80.0f, -50.0f, 0.0f, 0.2f, 40.0f, 0.3f } })
    {
        const auto output = render ({ .events = heldNote, .setUp = withPositionEnvelope (s) });
        auto envelope = makeEnvelope (s);
        const auto expected = expectedTableNote (48000, [&] (int) { return s.knob / 100.0 + s.amount / 100.0 * envelope.getNextSample(); });
        worst = std::max (worst, largestDifference (output, expected));
    }

    std::printf ("      attack, decay and sustain, up and down: largest difference %.2e from the note worked out by hand\n", worst);
    check (worst < 2.0e-6, "the Position envelope moves Position by its amount, around the knob");
}

void testPositionEnvelopeReleases()
{
    // Let go, the note's Position falls back to the knob over the envelope's release, while the note's
    // level falls over its own, unrelated.
    constexpr int noteOffAt = 24000;
    const PositionEnvelopeSettings s { 10.0f, 80.0f, 0.0f, 0.1f, 75.0f, 0.15f };
    const auto output = render ({ .events = { { 0, noteOn (69) }, { noteOffAt, noteOff (69) } },
                                  .setUp = [s] (juce::AudioProcessor& p)
                                  {
                                      withPositionEnvelope (s) (p);
                                      setParameter (p, "ampRelease", 0.4f);
                                  } });
    auto envelope = makeEnvelope (s);
    boringsynth::Envelope amp;
    amp.setSampleRate (testSampleRate);
    amp.setSettings ({ 0.0f, 0.2f, 1.0f, 0.4f });
    amp.noteOn();

    const auto expected = expectedTableNote (48000,
                                             [&] (int i)
                                             {
                                                 if (i == noteOffAt)
                                                     envelope.noteOff();

                                                 return s.knob / 100.0 + s.amount / 100.0 * envelope.getNextSample();
                                             },
                                             [&] (int i)
                                             {
                                                 if (i == noteOffAt)
                                                     amp.noteOff();

                                                 return amp.getNextSample();
                                             });
    const auto difference = largestDifference (output, expected);
    std::printf ("      released: largest difference %.2e\n", difference);
    check (difference < 2.0e-6, "the Position envelope releases when the key is let go, on its own time");
}

void testPositionEnvelopeWithTheLfo()
{
    constexpr auto rateHz = 3.7;
    const PositionEnvelopeSettings s { 30.0f, 40.0f, 0.1f, 0.2f, 50.0f, 0.3f };
    const auto output = render ({ .events = heldNote,
                                  .setUp = [s] (juce::AudioProcessor& p)
                                  {
                                      withPositionEnvelope (s) (p);
                                      setParameter (p, "lfoRate", (float) rateHz);
                                      setParameter (p, "lfoDepth", 25.0f);
                                      setParameter (p, "lfoDestination", 3.0f);
                                  } });
    auto envelope = makeEnvelope (s);
    const auto expected = expectedTableNote (48000, [&] (int i)
    {
        const auto lfo = std::sin (juce::MathConstants<double>::twoPi * rateHz * i / testSampleRate);
        return juce::jlimit (0.0, 1.0, s.knob / 100.0 + s.amount / 100.0 * envelope.getNextSample() + 0.25 * lfo);
    });
    const auto difference = largestDifference (output, expected);
    std::printf ("      with the LFO: largest difference %.2e\n", difference);
    check (difference < 2.0e-6, "the Position envelope and the LFO add up");
}

void testPositionEnvelopeStopsAtTheEnds()
{
    // Pushed past either end, it should hold there.
    const auto atBottom = render ({ .events = heldNote, .setUp = withPositionEnvelope ({ .knob = 0.0f, .amount = -100.0f, .sustain = 100.0f }) });
    const auto knobAtBottom = render ({ .events = heldNote, .setUp = withPosition (sineToSaw, 0.0f) });
    const auto atTop = render ({ .events = heldNote, .setUp = withPositionEnvelope ({ .knob = 70.0f, .amount = 100.0f, .sustain = 100.0f }) });
    const auto knobAtTop = render ({ .events = heldNote, .setUp = withPosition (sineToSaw, 100.0f) });
    check (atBottom == knobAtBottom && atTop == knobAtTop, "the Position envelope's push stops at the ends of the table");
}

void testPositionEnvelopeDoesNothingUntilAsked()
{
    // At an amount of 0, whatever its shape, and on a waveform of one frame, whatever its amount.
    const auto plain = render ({ .events = heldNote, .setUp = withPosition (sineToSaw, 35.0f) });
    const auto noAmount = render ({ .events = heldNote, .setUp = withPositionEnvelope ({ .knob = 35.0f, .amount = 0.0f, .attack = 0.2f, .sustain = 60.0f }) });
    check (plain == noAmount, "at an amount of 0, the Position envelope does nothing");

    const auto plainSaw = render ({ .events = heldNote, .setUp = withWaveform (saw) });
    const auto movedSaw = render ({ .events = heldNote, .setUp = withPositionEnvelope ({ .amount = 100.0f, .sustain = 50.0f }, saw) });
    check (plainSaw == movedSaw, "the Position envelope does nothing to a waveform of one frame");
}

void testEveryNoteHasItsOwnPositionEnvelope()
{
    // A note starting later should start its own sweep, and leave the first note's alone: the two
    // together are the same as each played alone.
    constexpr int secondAt = 12000;
    const PositionEnvelopeSettings s { .knob = 10.0f, .amount = 80.0f, .decay = 0.4f };
    const auto together = render ({ .events = { { 0, noteOn (69) }, { secondAt, noteOn (76) } }, .setUp = withPositionEnvelope (s) });
    const auto first = render ({ .events = { { 0, noteOn (69) } }, .setUp = withPositionEnvelope (s) });
    const auto second = render ({ .events = { { secondAt, noteOn (76) } }, .setUp = withPositionEnvelope (s) });
    double largest = 0.0;

    for (size_t i = 0; i < together.size(); ++i)
        largest = std::max (largest, (double) std::abs (together[i] - first[i] - second[i]));

    std::printf ("      two notes against each alone: largest difference %.2e\n", largest);
    check (largest < 1.0e-6, "every note has its own Position envelope, starting with the note");

    // A voice used again while its envelope is still releasing, with the note itself long gone (the amp
    // envelope's release is only 5 ms): the new note should start its sweep from the beginning.
    constexpr int firstOff = 12000, againAt = 14000;
    const PositionEnvelopeSettings longRelease { .knob = 10.0f, .amount = 80.0f, .decay = 0.4f, .sustain = 50.0f, .release = 5.0f };
    const auto played = render ({ .events = { { 0, noteOn (69) }, { firstOff, noteOff (69) }, { againAt, noteOn (69) } },
                                  .setUp = withPositionEnvelope (longRelease) });
    const auto fresh = render ({ .events = { { againAt, noteOn (69) } }, .setUp = withPositionEnvelope (longRelease) });
    const auto difference = largestDifference (played, fresh, (size_t) againAt);
    std::printf ("      a note on a voice whose envelope is still releasing: largest difference %.2e\n", difference);
    check (difference == 0.0, "a note starts its Position envelope afresh, even while the voice's last one is still releasing");
}

void testPositionEnvAmountGlides()
{
    // With the envelope held at full, moved from 0 to 100 % at the start of a block, the amount should
    // take 20 ms (960 samples) to get there.
    const PositionEnvelopeSettings none { .amount = 0.0f, .sustain = 100.0f };
    PositionEnvelopeSettings half = none, full = none;
    half.amount = 50.0f;
    full.amount = 100.0f;
    const auto atMiddle = render ({ .events = heldNote, .setUp = withPositionEnvelope (half) });
    const auto atEnd = render ({ .events = heldNote, .setUp = withPositionEnvelope (full) });
    const auto moved = render ({ .events = heldNote,
                                 .setUp = withPositionEnvelope (none),
                                 .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                 {
                                     if (blockStart == changeSample)
                                         setParameter (p, "positionEnvAmount", 100.0f);
                                 } });
    constexpr int glideLength = 960;
    const auto halfway = (size_t) (changeSample + glideLength / 2 - 1);
    check (std::abs (moved[halfway] - atMiddle[halfway]) < 1.0e-3f, "halfway through its 20 ms glide, the amount is halfway there");
    check (std::equal (moved.begin() + changeSample + glideLength, moved.end(), atEnd.begin() + changeSample + glideLength),
           "after the glide, the note is exactly where that amount puts it");
}

void testPositionEnvelopeFollowsItsKnobs()
{
    // Sustain changed during a held note reaches that note, gliding over 20 ms.
    const PositionEnvelopeSettings start { .amount = 100.0f, .decay = 0.05f, .sustain = 20.0f }, end { .amount = 100.0f, .decay = 0.05f, .sustain = 70.0f };
    const auto moved = render ({ .events = heldNote,
                                 .setUp = withPositionEnvelope (start),
                                 .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                 {
                                     if (blockStart == changeSample)
                                         setParameter (p, "positionSustain", 70.0f);
                                 } });
    const auto atEnd = render ({ .events = heldNote, .setUp = withPositionEnvelope (end) });
    const auto difference = largestDifference (moved, atEnd, (size_t) changeSample + 960);
    std::printf ("      sustain moved during a note: largest difference afterwards %.2e\n", difference);
    check (difference < 1.0e-5, "changing the Position envelope's sustain reaches a note already playing");
}

void testPositionEnvelopeDoesntDependOnBlockSize()
{
    const auto renderInBlocks = [] (int blockSize)
    {
        return render ({ .blockSize = blockSize,
                         .events = { { 0, noteOn (69) }, { 30000, noteOff (69) } },
                         .setUp = withPositionEnvelope ({ .knob = 15.0f, .amount = 70.0f, .attack = 0.03f, .decay = 0.2f, .sustain = 40.0f, .release = 0.1f }) });
    };

    const auto in512 = renderInBlocks (512);
    check (renderInBlocks (1) == in512 && renderInBlocks (64) == in512, "the Position envelope doesn't depend on the host's block size");
}

void testStolenNoteKeepsItsEnvelopesPosition()
{
    // Held at full, from the bottom of the knob, the envelope puts Position at 100 %. So the notes should
    // be those of a knob at 100 %, including a stolen note as it fades out.
    std::vector<TimedMessage> events;

    for (int i = 0; i < 16; ++i)
        events.push_back ({ 0, noteOn (40 + i) });

    events.push_back ({ 4800, noteOn (70) });

    const auto quieter = [] (juce::AudioProcessor& p) { setParameter (p, "volume", -12.0f); };
    const auto byEnvelope = render ({ .numSamples = 9600, .events = events,
                                      .setUp = [=] (juce::AudioProcessor& p) { quieter (p); withPositionEnvelope ({ .amount = 100.0f, .sustain = 100.0f }) (p); } });
    const auto byKnob = render ({ .numSamples = 9600, .events = events,
                                  .setUp = [=] (juce::AudioProcessor& p) { quieter (p); withPosition (sineToSaw, 100.0f) (p); } });
    check (byEnvelope == byKnob, "a stolen note fades out at the position its envelope had put it");
}

void testDefaultWaveformIsSine()
{
    const auto byDefault = render ({ .events = heldNote });
    const auto chosenSine = render ({ .events = heldNote, .setUp = withWaveform (sine) });
    check (byDefault == chosenSine, "the default waveform is the sine");
}

void testWaveformsAreEquallyLoud()
{
    const auto sineRms = rmsBetween (render ({ .events = heldNote }), 4800, 48000);
    double worst = 0.0;

    const char* names[] = { "Sine", "Triangle", "Saw", "Square" };

    for (int waveform = 1; waveform < 4; ++waveform)
    {
        const auto rms = rmsBetween (render ({ .events = heldNote, .setUp = withWaveform (waveform) }), 4800, 48000);
        const auto difference = 20.0 * std::log10 (rms / sineRms);
        std::printf ("      %-8s at 440 Hz: %+.2f dB from the sine\n", names[waveform], difference);
        worst = std::max (worst, std::abs (difference));
    }

    check (worst < 0.2, "every waveform plays within 0.2 dB of the sine's loudness");
}

void testWaveformChangeCrossfades()
{
    // Switch a held saw note to square at the start of a block. Over the next 480 samples (10 ms)
    // it should blend from one to the other, then be exactly what a square note would have been.
    const auto sawOnly = render ({ .events = heldNote, .setUp = withWaveform (saw) });
    const auto squareOnly = render ({ .events = heldNote, .setUp = withWaveform (square) });
    const auto switched = render ({ .events = heldNote,
                                    .setUp = withWaveform (saw),
                                    .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                    {
                                        if (blockStart == changeSample)
                                            setParameter (p, "waveform", (float) square);
                                    } });

    constexpr int fadeLength = 480;
    const auto halfway = changeSample + fadeLength / 2 - 1;
    const auto blendAtHalfway = 0.5f * (sawOnly[(size_t) halfway] + squareOnly[(size_t) halfway]);

    check (std::equal (switched.begin(), switched.begin() + changeSample, sawOnly.begin()),
           "before a waveform change, the note is unchanged");
    check (std::abs (switched[(size_t) halfway] - blendAtHalfway) < 1.0e-6f,
           "halfway through the 10 ms crossfade, the note is an even blend of both waveforms");
    check (std::equal (switched.begin() + changeSample + fadeLength - 1, switched.end(),
                       squareOnly.begin() + changeSample + fadeLength - 1),
           "after the crossfade, the note is exactly the new waveform");
}

void testNoteAfterWaveformChangeStartsDirectly()
{
    // A saw note plays and ends, then the waveform changes to square, then a second note starts.
    // The second note should be square from its first sample, with no crossfade from the saw the
    // voice played last. Compare it with the same two notes played as squares all along.
    constexpr int secondNote = 20 * 512;
    const std::vector<TimedMessage> twoNotes { { 0, noteOn (69) }, { 4800, noteOff (69) }, { secondNote, noteOn (69) } };
    const auto changedBetween = render ({ .events = twoNotes,
                                          .setUp = withWaveform (saw),
                                          .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                          {
                                              if (blockStart == 10 * 512)
                                                  setParameter (p, "waveform", (float) square);
                                          } });
    const auto squareAllAlong = render ({ .events = twoNotes, .setUp = withWaveform (square) });
    check (std::equal (changedBetween.begin() + secondNote, changedBetween.end(), squareAllAlong.begin() + secondNote),
           "a note started after a waveform change plays the new waveform at once");
}

ProcessorSetUp withEnvelope (float attack, float decay, float sustainPercent, float release)
{
    return [=] (juce::AudioProcessor& p)
    {
        setParameter (p, "ampAttack", attack);
        setParameter (p, "ampDecay", decay);
        setParameter (p, "ampSustain", sustainPercent);
        setParameter (p, "ampRelease", release);
    };
}

void testAmpAttack()
{
    // A 100 ms attack: quiet for the first 10 ms, at full level (0.1) once it's over.
    const auto output = render ({ .events = heldNote, .setUp = withEnvelope (0.1f, 0.2f, 100.0f, 0.005f) });
    const auto first10ms = peakBetween (output, 0, 480);
    const auto afterAttack = peakBetween (output, 4800, 9600);
    std::printf ("      100 ms attack: peak %.4f in the first 10 ms, %.4f after the attack\n", first10ms, afterAttack);
    check (first10ms < 0.011f && std::abs (afterAttack - 0.1f) < 0.001f, "the amp attack fades a note in over its attack time");
}

void testAmpDecayAndSustain()
{
    // Decay over 100 ms to a sustain of 50 %: the note settles at half its full level.
    const auto output = render ({ .events = heldNote, .setUp = withEnvelope (0.0f, 0.1f, 50.0f, 0.005f) });
    const auto settled = peakBetween (output, 9600, 48000);
    std::printf ("      sustain 50 %%: settles at a peak of %.4f (expected 0.0500)\n", settled);
    check (std::abs (settled - 0.05f) < 0.0005f, "after the decay, a held note plays at the sustain level");
}

void testAmpRelease()
{
    // A 500 ms release: the note keeps sounding for 24000 samples after its key is released.
    const auto output = render ({ .events = { { 0, noteOn (69) }, { 4800, noteOff (69) } },
                                  .setUp = withEnvelope (0.0f, 0.2f, 100.0f, 0.5f) });
    const auto tail = lastNonZeroIndex (output) - 4800;
    std::printf ("      500 ms release: the note sounds for %d samples after note off (expected about 24000)\n", tail);
    check (tail > 23900 && tail <= 24001, "the amp release fades a note out over its release time");
}

void testSustainChangeDuringNote()
{
    // Lowering the sustain to 50 % while a note is held should take effect on that note, gliding
    // to half its level rather than waiting for the next note.
    const auto output = render ({ .events = heldNote,
                                  .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                  {
                                      if (blockStart == changeSample)
                                          setParameter (p, "ampSustain", 50.0f);
                                  } });
    const auto before = peakBetween (output, changeSample - 4800, changeSample);
    const auto after = peakBetween (output, changeSample + 4800, (int) output.size());
    std::printf ("      sustain lowered mid-note: peak %.4f before, %.4f after\n", before, after);
    check (std::abs (before - 0.1f) < 0.001f && std::abs (after - 0.05f) < 0.001f,
           "changing the sustain during a note changes that note's level");
}

void testDefaultEnvelopeKeepsOldSound()
{
    // The defaults should reproduce the plug-in before the envelope existed: full level at once,
    // and the 5 ms (240 sample) fade on release that the other tests check.
    const auto byDefault = render ({ .events = { { 0, noteOn (69) }, { 4800, noteOff (69) } } });
    const auto explicitDefaults = render ({ .events = { { 0, noteOn (69) }, { 4800, noteOff (69) } },
                                            .setUp = withEnvelope (0.0f, 0.2f, 100.0f, 0.005f) });
    check (byDefault == explicitDefaults && std::abs (peakBetween (byDefault, 0, 200) - 0.1f) < 0.001f,
           "the default envelope plays notes at full level at once, with a 5 ms release");
}

//==============================================================================
ProcessorSetUp withFilter (float cutoffHz, float resonancePercent, int waveform = sine)
{
    return [=] (juce::AudioProcessor& p)
    {
        setParameter (p, "waveform", (float) waveform);
        setParameter (p, "filterEnabled", 1.0f);
        setParameter (p, "filterCutoff", cutoffHz);
        setParameter (p, "filterResonance", resonancePercent);
    };
}

// The magnitude of each frequency in `length` samples from `start`, with a Hann window so that
// strong frequencies don't spill into weak ones.
std::vector<double> windowedSpectrum (const std::vector<float>& samples, int start, int length)
{
    std::vector<float> windowed ((size_t) length);

    for (int i = 0; i < length; ++i)
        windowed[(size_t) i] = samples[(size_t) (start + i)]
                             * (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / length));

    return harmonicsOf (windowed);
}

void testFilterOffByDefault()
{
    const auto byDefault = render ({ .events = heldNote });
    const auto explicitlyOff = render ({ .events = heldNote, .setUp = [] (juce::AudioProcessor& p) { setParameter (p, "filterEnabled", 0.0f); } });
    check (byDefault == explicitlyOff, "the filter is off by default");
}

// How much the filter (set up by filterSetUp) changes harmonics 2, 9 and 36 of a 110 Hz saw (220 Hz,
// 990 Hz and 3960 Hz), in dB, compared with the same note unfiltered.
std::array<double, 3> harmonicChanges (const ProcessorSetUp& filterSetUp)
{
    const std::vector<TimedMessage> lowNote { { 0, noteOn (45) } };
    const auto unfiltered = render ({ .events = lowNote, .setUp = withWaveform (saw) });
    const auto filtered = render ({ .events = lowNote, .setUp = filterSetUp });

    constexpr int length = 32768;
    const auto before = windowedSpectrum (unfiltered, 9600, length);
    const auto after = windowedSpectrum (filtered, 9600, length);
    auto changeAt = [&] (int harmonic)
    {
        const auto bin = (size_t) juce::roundToInt (harmonic * 110.0 * length / testSampleRate);
        return toDecibels (after[bin] / before[bin]);
    };

    return { changeAt (2), changeAt (9), changeAt (36) };
}

ProcessorSetUp withFilterType (int type, float cutoffHz)
{
    return [=] (juce::AudioProcessor& p)
    {
        withFilter (cutoffHz, 0.0f, saw) (p);
        setParameter (p, "filterType", (float) type);
    };
}

constexpr int lowPass = 0, highPass = 1, bandPass = 2;

void testFilterCutsHighHarmonics()
{
    // Through a 1 kHz low-pass: the 2nd harmonic untouched, the 9th 3 dB down, the 36th about 24 dB down.
    const auto changes = harmonicChanges (withFilter (1000.0f, 0.0f, saw));
    std::printf ("      110 Hz saw, 1 kHz cutoff: harmonic 2 %+.2f dB, 9 %+.2f dB, 36 %+.2f dB (expected about 0, -3, -24)\n",
                 changes[0], changes[1], changes[2]);
    check (std::abs (changes[0]) < 0.1 && std::abs (changes[1] + 3.0) < 0.5 && std::abs (changes[2] + 24.0) < 1.0,
           "the filter keeps harmonics below its cutoff and removes those above it");
}

void testDefaultFilterTypeIsLowPass()
{
    const std::vector<TimedMessage> lowNote { { 0, noteOn (45) } };
    const auto byDefault = render ({ .events = lowNote, .setUp = withFilter (1000.0f, 0.0f, saw) });
    const auto lowPassChosen = render ({ .events = lowNote, .setUp = withFilterType (lowPass, 1000.0f) });
    check (byDefault == lowPassChosen, "the filter type defaults to low-pass");
}

void testHighPassRemovesLowHarmonics()
{
    // Through a 1 kHz high-pass: the 2nd harmonic about 26 dB down, the 9th 3 dB down, the 36th untouched.
    const auto changes = harmonicChanges (withFilterType (highPass, 1000.0f));
    std::printf ("      110 Hz saw, 1 kHz high-pass: harmonic 2 %+.2f dB, 9 %+.2f dB, 36 %+.2f dB (expected about -26.3, -3, 0)\n",
                 changes[0], changes[1], changes[2]);
    check (std::abs (changes[0] + 26.3) < 1.0 && std::abs (changes[1] + 3.0) < 0.5 && std::abs (changes[2]) < 0.1,
           "the high-pass filter removes harmonics below its cutoff and keeps those above it");
}

void testBandPassKeepsTheMiddle()
{
    // Through a 1 kHz band-pass: the 9th harmonic (near the cutoff) 3 dB down, and the 2nd and 36th,
    // a couple of octaves away on either side, about 12-13 dB down.
    const auto changes = harmonicChanges (withFilterType (bandPass, 1000.0f));
    std::printf ("      110 Hz saw, 1 kHz band-pass: harmonic 2 %+.2f dB, 9 %+.2f dB, 36 %+.2f dB (expected about -13.2, -3, -12)\n",
                 changes[0], changes[1], changes[2]);
    check (std::abs (changes[0] + 13.2) < 1.0 && std::abs (changes[1] + 3.0) < 0.5 && std::abs (changes[2] + 12.0) < 1.5,
           "the band-pass filter keeps harmonics near its cutoff and reduces those either side");
}

void testFilterTypeChangeCrossfades()
{
    // A sine at the cutoff (1046.5 Hz, the C two octaves up), switched from low-pass to high-pass
    // mid-note. At the cutoff the two are half a cycle apart, so an instant switch would jump.
    const std::vector<TimedMessage> note { { 0, noteOn (84) } };
    const auto output = render ({ .events = note,
                                  .setUp = withFilter (1046.5f, 0.0f),
                                  .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                  {
                                      if (blockStart == changeSample)
                                          setParameter (p, "filterType", (float) highPass);
                                  } });
    const auto steady = largestStep (std::vector<float> (output.begin() + 4800, output.begin() + changeSample));
    const auto atChange = largestStep (std::vector<float> (output.begin() + changeSample - 10, output.begin() + changeSample + 600));
    std::printf ("      largest step: %.4f before switching low-pass to high-pass, %.4f around the switch\n", steady, atChange);
    check (atChange <= steady * 1.1f, "changing the filter type during a note crossfades instead of jumping");
}

// How much a low-pass filter at cutoffHz, with the given key tracking, turns down a sine note, in dB.
double keyTrackedGain (int note, float cutoffHz, float keyTrackingPercent)
{
    const std::vector<TimedMessage> events { { 0, noteOn (note) } };
    const auto unfiltered = rmsBetween (render ({ .events = events }), 4800, 48000);
    const auto filtered = rmsBetween (render ({ .events = events,
                                                .setUp = [=] (juce::AudioProcessor& p)
                                                {
                                                    withFilter (cutoffHz, 0.0f) (p);
                                                    setParameter (p, "filterKeyTracking", keyTrackingPercent);
                                                } }),
                                      4800, 48000);
    return toDecibels (filtered / unfiltered);
}

// Middle C's frequency: with key tracking, the cutoff is exactly the knob's setting at middle C.
constexpr float middleC = 261.63f;

void testNoKeyTrackingByDefault()
{
    // With the cutoff at middle C and no key tracking, the cutoff stays put: two octaves below,
    // C2 passes untouched; middle C is 3 dB down at the cutoff; two octaves above, C6 is 24 dB down.
    const auto low = keyTrackedGain (36, middleC, 0.0f);
    const auto middle = keyTrackedGain (60, middleC, 0.0f);
    const auto high = keyTrackedGain (84, middleC, 0.0f);
    std::printf ("      no key tracking: C2 %+.2f dB, C4 %+.2f dB, C6 %+.2f dB (expected about 0, -3.01, -24)\n", low, middle, high);
    check (std::abs (low) < 0.1 && std::abs (middle + 3.01) < 0.15 && std::abs (high + 24.0) < 1.0,
           "with no key tracking, the cutoff is the same for every note");
}

void testFullKeyTracking()
{
    // At 100 % the cutoff follows the keyboard exactly, so each note sits right at its own cutoff:
    // all three are 3 dB down.
    const auto low = keyTrackedGain (36, middleC, 100.0f);
    const auto middle = keyTrackedGain (60, middleC, 100.0f);
    const auto high = keyTrackedGain (84, middleC, 100.0f);
    std::printf ("      100 %% key tracking: C2 %+.2f dB, C4 %+.2f dB, C6 %+.2f dB (expected -3.01 for all)\n", low, middle, high);
    check (std::abs (low + 3.01) < 0.15 && std::abs (middle + 3.01) < 0.15 && std::abs (high + 3.01) < 0.15,
           "at 100 % key tracking the cutoff moves an octave for every octave played");
}

void testHalfKeyTracking()
{
    // At 50 %, two octaves up moves the cutoff one octave, to 523 Hz: C6 (1046.5 Hz) is then an
    // octave above its cutoff, about 12.3 dB down.
    const auto high = keyTrackedGain (84, middleC, 50.0f);
    std::printf ("      50 %% key tracking: C6 %+.2f dB (expected about -12.3)\n", high);
    check (std::abs (high + 12.3) < 0.5, "at 50 % key tracking the cutoff moves half an octave for every octave played");
}

void testKeyTrackingStaysInRange()
{
    // Key tracking can't push the cutoff outside 20 Hz to 20 kHz: a high note with the cutoff already
    // fully open plays unfiltered, and a low note with it fully closed stays finite.
    const auto highOpen = keyTrackedGain (108, 20000.0f, 100.0f);
    const auto lowClosed = render ({ .events = { { 0, noteOn (24) } },
                                     .setUp = [] (juce::AudioProcessor& p)
                                     {
                                         withFilter (20.0f, 100.0f) (p);
                                         setParameter (p, "filterKeyTracking", 100.0f);
                                     } });
    bool allFinite = true;

    for (auto s : lowClosed)
        allFinite = allFinite && std::isfinite (s);

    std::printf ("      C8 with the cutoff fully open and 100 %% key tracking: %+.2f dB\n", highOpen);
    check (std::abs (highOpen) < 0.5 && allFinite, "key tracking keeps the cutoff between 20 Hz and 20 kHz");
}

//==============================================================================
// How much a low-pass filter at cutoffHz turns down an A4 sine played at the given MIDI velocity,
// with the given Filter Velocity amount, in dB.
double velocityFilteredGain (int velocity, float cutoffHz, float amountOctaves)
{
    const std::vector<TimedMessage> events { { 0, noteOn (69, velocity) } };
    const auto unfiltered = rmsBetween (render ({ .events = events }), 4800, 48000);
    const auto filtered = rmsBetween (render ({ .events = events,
                                                .setUp = [=] (juce::AudioProcessor& p)
                                                {
                                                    withFilter (cutoffHz, 0.0f) (p);
                                                    setParameter (p, "filterVelocity", amountOctaves);
                                                } }),
                                      4800, 48000);
    return toDecibels (filtered / unfiltered);
}

void testNoFilterVelocityByDefault()
{
    // With the amount at 0, a soft note is filtered exactly like a hard one. (Velocity Sensitivity
    // is 0 %, so their levels match too.)
    const auto withAmount = [] (float amount)
    {
        return [=] (juce::AudioProcessor& p)
        {
            withFilter (440.0f, 50.0f, saw) (p);
            setParameter (p, "filterVelocity", amount);
        };
    };
    const auto soft = render ({ .events = { { 0, noteOn (69, 20) } }, .setUp = withAmount (0.0f) });
    const auto hard = render ({ .events = { { 0, noteOn (69, 127) } }, .setUp = withAmount (0.0f) });
    check (soft == hard, "with Filter Velocity at 0, velocity doesn't change the filter");
}

void testFullVelocityKeepsTheCutoff()
{
    // The hardest note always gets the cutoff the knob sets, however far the amount is turned up:
    // A4 with the cutoff at 440 Hz is 3 dB down.
    const auto gain = velocityFilteredGain (127, 440.0f, 4.0f);
    std::printf ("      velocity 127, 4 octaves of Filter Velocity, cutoff 440 Hz: %+.2f dB (expected -3.01)\n", gain);
    check (std::abs (gain + 3.01) < 0.15, "at full velocity the cutoff is exactly the knob's setting");
}

void testSofterNotesCloseTheFilter()
{
    // With 4 octaves of Filter Velocity, a note at velocity v has its cutoff lowered by
    // 4 × (1 - v / 127) octaves. Setting the knob that far above A4 should put each note's cutoff
    // right on A4: 3 dB down. Two velocities check that the octaves follow velocity in a straight line.
    constexpr float amount = 4.0f;
    double worst = 0.0;

    for (auto velocity : { 64, 32 })
    {
        const auto octavesDown = amount * (1.0f - (float) velocity / 127.0f);
        const auto gain = velocityFilteredGain (velocity, 440.0f * std::exp2 (octavesDown), amount);
        std::printf ("      velocity %d, cutoff knob %.2f octaves above A4: %+.2f dB (expected -3.01)\n", velocity, octavesDown, gain);
        worst = std::max (worst, std::abs (gain + 3.01));
    }

    // And a soft note with the knob on A4 is noticeably darker than a hard one.
    const auto softAtKnob = velocityFilteredGain (32, 440.0f, amount);
    std::printf ("      velocity 32, cutoff knob on A4: %+.2f dB (expected about -36)\n", softAtKnob);
    check (worst < 0.15 && softAtKnob < -30.0, "softer notes lower the cutoff by the Filter Velocity amount times how soft they are");
}

void testExtremeFilterVelocityStaysInRange()
{
    // The softest note, the full 8 octaves and the cutoff already at 20 Hz: the cutoff stays at 20 Hz
    // rather than going below it, and the output stays finite.
    const auto output = render ({ .events = { { 0, noteOn (24, 1) } },
                                  .setUp = [] (juce::AudioProcessor& p)
                                  {
                                      withFilter (20.0f, 100.0f, saw) (p);
                                      setParameter (p, "filterVelocity", 8.0f);
                                  } });
    const auto atMinimum = render ({ .events = { { 0, noteOn (24, 1) } }, .setUp = withFilter (20.0f, 100.0f, saw) });
    check (output == atMinimum, "Filter Velocity keeps the cutoff at or above 20 Hz");
}

//==============================================================================
struct FilterEnvelopeShape
{
    float attack = 0.0f, decay = 0.3f, sustainPercent = 0.0f, release = 0.3f;
};

ProcessorSetUp withFilterEnvelope (float cutoffHz, float amountOctaves, FilterEnvelopeShape shape, int waveform = sine)
{
    return [=] (juce::AudioProcessor& p)
    {
        withFilter (cutoffHz, 0.0f, waveform) (p);
        setParameter (p, "filterEnvAmount", amountOctaves);
        setParameter (p, "filterAttack", shape.attack);
        setParameter (p, "filterDecay", shape.decay);
        setParameter (p, "filterSustain", shape.sustainPercent);
        setParameter (p, "filterRelease", shape.release);
    };
}

// The level of `filtered` against `unfiltered` between two sample positions, in dB.
double gainBetween (const std::vector<float>& filtered, const std::vector<float>& unfiltered, int start, int end)
{
    return toDecibels (rmsBetween (filtered, start, end) / rmsBetween (unfiltered, start, end));
}

void testFilterEnvelopeNoEffectByDefault()
{
    // With the amount at 0, the envelope's shape makes no difference at all.
    const auto plain = render ({ .events = heldNote, .setUp = withFilter (300.0f, 50.0f, saw) });
    const auto reshaped = render ({ .events = heldNote,
                                    .setUp = [] (juce::AudioProcessor& p)
                                    {
                                        withFilterEnvelope (300.0f, 0.0f, { 0.1f, 1.0f, 50.0f, 1.0f }, saw) (p);
                                        setParameter (p, "filterResonance", 50.0f);
                                    } });
    check (plain == reshaped, "with the envelope amount at 0, the filter envelope has no effect");
}

void testFilterEnvelopeAmount()
{
    // With the envelope held at its peak (no attack, full sustain), the amount moves the cutoff by
    // that many octaves. From two octaves below A4 (110 Hz), +2 octaves puts the cutoff right on
    // A4 (440 Hz): 3 dB down. From two octaves above (1760 Hz), -2 octaves does the same.
    const auto unfiltered = render ({ .events = heldNote });
    const FilterEnvelopeShape held { 0.0f, 0.3f, 100.0f, 0.3f };
    const auto up = gainBetween (render ({ .events = heldNote, .setUp = withFilterEnvelope (110.0f, 2.0f, held) }), unfiltered, 4800, 48000);
    const auto down = gainBetween (render ({ .events = heldNote, .setUp = withFilterEnvelope (1760.0f, -2.0f, held) }), unfiltered, 4800, 48000);
    std::printf ("      A4, envelope held open: +2 octaves from 110 Hz %+.2f dB, -2 octaves from 1760 Hz %+.2f dB (expected -3.01 for both)\n",
                 up, down);
    check (std::abs (up + 3.01) < 0.15 && std::abs (down + 3.01) < 0.15, "the envelope amount moves the cutoff by that many octaves, up or down");
}

void testFilterEnvelopeDecays()
{
    // A pluck: no attack, a 100 ms decay to 0 % sustain, +2 octaves from 110 Hz. The note starts bright
    // (the cutoff near A4) and ends dark (the cutoff back at 110 Hz, about 24 dB down for A4).
    const auto unfiltered = render ({ .events = heldNote });
    const auto plucked = render ({ .events = heldNote, .setUp = withFilterEnvelope (110.0f, 2.0f, { 0.0f, 0.1f, 0.0f, 0.3f }) });
    const auto start = gainBetween (plucked, unfiltered, 0, 480);
    const auto end = gainBetween (plucked, unfiltered, 24000, 48000);
    std::printf ("      pluck: %+.2f dB in the first 10 ms, %+.2f dB once it has decayed (expected about -24)\n", start, end);
    check (start > -6.0 && std::abs (end + 24.1) < 1.0, "the filter envelope's decay closes the cutoff over the decay time");
}

void testFilterEnvelopeAttack()
{
    // A 100 ms attack to full sustain, +2 octaves from 110 Hz: dark at first, then open.
    const auto unfiltered = render ({ .events = heldNote });
    const auto swelling = render ({ .events = heldNote, .setUp = withFilterEnvelope (110.0f, 2.0f, { 0.1f, 0.3f, 100.0f, 0.3f }) });
    const auto start = gainBetween (swelling, unfiltered, 0, 480);
    const auto end = gainBetween (swelling, unfiltered, 9600, 48000);
    std::printf ("      100 ms filter attack: %+.2f dB in the first 10 ms, %+.2f dB once open (expected -3.01)\n", start, end);
    check (start < -12.0 && std::abs (end + 3.01) < 0.15, "the filter envelope's attack opens the cutoff over the attack time");
}

void testFilterEnvelopeRelease()
{
    // A long amp release keeps the note sounding after its key is released. With a 50 ms filter
    // release, the cutoff falls from A4 back to 110 Hz during it: about 24 dB down by 100 ms later.
    const std::vector<TimedMessage> events { { 0, noteOn (69) }, { 9600, noteOff (69) } };
    const auto longAmpRelease = [] (juce::AudioProcessor& p) { setParameter (p, "ampRelease", 2.0f); };
    const auto unfiltered = render ({ .events = events, .setUp = longAmpRelease });
    const auto filtered = render ({ .events = events,
                                    .setUp = [=] (juce::AudioProcessor& p)
                                    {
                                        withFilterEnvelope (110.0f, 2.0f, { 0.0f, 0.3f, 100.0f, 0.05f }) (p);
                                        longAmpRelease (p);
                                    } });
    const auto beforeRelease = gainBetween (filtered, unfiltered, 4800, 9600);
    const auto afterRelease = gainBetween (filtered, unfiltered, 9600 + 4800, 9600 + 9600);
    std::printf ("      filter release: %+.2f dB before note off, %+.2f dB after it (expected -3.01, then about -24)\n",
                 beforeRelease, afterRelease);
    check (std::abs (beforeRelease + 3.01) < 0.15 && std::abs (afterRelease + 24.1) < 1.0,
           "after note off, the filter envelope's release closes the cutoff over the release time");
}

void testReleaseAutomationAtNoteOff()
{
    const auto checkRelease = [] (const char* parameter, const ProcessorSetUp& setUp, const char* envelope)
    {
        for (const auto offset : { 0, 1 })
        {
            const auto renderRelease = [&] (bool automate)
            {
                return render ({ .numSamples = changeSample + 12000,
                                 .events = { { 0, noteOn (69) }, { changeSample + offset, noteOff (69) } },
                                 .setUp = [&] (juce::AudioProcessor& p)
                                 {
                                     setUp (p);
                                     setParameter (p, parameter, automate ? 0.005f : 1.0f);
                                 },
                                 .beforeEachBlock = [&] (juce::AudioProcessor& p, int blockStart)
                                 {
                                     if (automate && blockStart == changeSample)
                                         setParameter (p, parameter, 1.0f);
                                 } });
            };
            const auto description = juce::String (envelope) + " release uses the automated time at block sample " + juce::String (offset);
            check (renderRelease (true) == renderRelease (false), description.toRawUTF8());
        }
    };

    checkRelease ("ampRelease", withEnvelope (0.0f, 0.2f, 100.0f, 1.0f), "Amp");
    checkRelease ("positionRelease", [] (juce::AudioProcessor& p)
    {
        withPositionEnvelope ({ .amount = 100.0f, .sustain = 100.0f }) (p);
        setParameter (p, "ampRelease", 2.0f);
    }, "Position");
    checkRelease ("filterRelease", [] (juce::AudioProcessor& p)
    {
        withFilterEnvelope (110.0f, 2.0f, { .sustainPercent = 100.0f }) (p);
        setParameter (p, "ampRelease", 2.0f);
    }, "Filter");
}

void testEachNoteHasItsOwnFilterEnvelope()
{
    // One note is held; half a second later, when its pluck has long decayed, a second note starts.
    // The second note should get its own bright start, exactly as if it were played alone. (With one
    // envelope shared by all notes, "paraphonic", it would start where the first one had got to.)
    const auto setUp = withFilterEnvelope (200.0f, 3.0f, { 0.0f, 0.1f, 0.0f, 0.3f }, saw);
    const auto both = render ({ .events = { { 0, noteOn (57) }, { 24000, noteOn (64) } }, .setUp = setUp });
    const auto firstAlone = render ({ .events = { { 0, noteOn (57) } }, .setUp = setUp });
    const auto secondAlone = render ({ .events = { { 24000, noteOn (64) } }, .setUp = setUp });
    float largestDifference = 0.0f;

    for (size_t i = 24000; i < both.size(); ++i)
        largestDifference = std::max (largestDifference, std::abs ((both[i] - firstAlone[i]) - secondAlone[i]));

    check (largestDifference < 1.0e-6f, "each note gets its own filter envelope, starting when it starts");
}

void testFilterEnvelopeBlockSizeIndependence()
{
    const std::vector<TimedMessage> events { { 3, noteOn (48) }, { 1000, noteOn (60) }, { 3000, noteOff (48) } };
    const auto setUp = withFilterEnvelope (300.0f, 3.0f, { 0.01f, 0.1f, 20.0f, 0.05f }, saw);
    const auto blocksOf1 = render ({ .blockSize = 1, .numSamples = 8000, .events = events, .setUp = setUp });
    const auto blocksOf7 = render ({ .blockSize = 7, .numSamples = 8000, .events = events, .setUp = setUp });
    const auto blocksOf512 = render ({ .numSamples = 8000, .events = events, .setUp = setUp });
    check (blocksOf1 == blocksOf7 && blocksOf7 == blocksOf512, "with the filter envelope, output is identical with block sizes 1, 7 and 512");
}

void testExtremeFilterEnvelopeStaysFinite()
{
    // The largest amounts both ways, the fastest decay and full resonance, on a saw chord.
    bool allFinite = true;
    float quietest = 1.0f;

    for (auto amount : { 8.0f, -8.0f })
    {
        const auto output = render ({ .events = { { 0, noteOn (40) }, { 0, noteOn (52) }, { 9600, noteOn (64) } },
                                      .setUp = [amount] (juce::AudioProcessor& p)
                                      {
                                          withFilterEnvelope (1000.0f, amount, { 0.0f, 0.005f, 0.0f, 0.005f }, saw) (p);
                                          setParameter (p, "filterResonance", 100.0f);
                                      } });

        for (auto s : output)
            allFinite = allFinite && std::isfinite (s);

        quietest = std::min (quietest, peakBetween (output, 24000, 48000));
    }

    check (allFinite && quietest > 0.001f, "the most extreme filter envelope stays stable");
}

void testOpenFilterBarelyChanges()
{
    // Switched on at its default, fully open, the filter should make almost no difference.
    const std::vector<TimedMessage> lowNote { { 0, noteOn (45) } };
    const auto unfiltered = rmsBetween (render ({ .events = lowNote, .setUp = withWaveform (saw) }), 4800, 48000);
    const auto openFilter = rmsBetween (render ({ .events = lowNote, .setUp = withFilter (20000.0f, 0.0f, saw) }), 4800, 48000);
    std::printf ("      saw through the fully open filter: %+.3f dB\n", toDecibels (openFilter / unfiltered));
    check (std::abs (toDecibels (openFilter / unfiltered)) < 0.05, "switching the filter on at its defaults barely changes the sound");
}

void testCutoffChangeGlides()
{
    // A 220 Hz sine with the cutoff dropped from 20 kHz to 100 Hz mid-note. The level should glide
    // down over about 20 ms, not drop at once.
    const std::vector<TimedMessage> note { { 0, noteOn (57) } };
    const auto output = render ({ .events = note,
                                  .setUp = withFilter (20000.0f, 0.0f),
                                  .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                  {
                                      if (blockStart == changeSample)
                                          setParameter (p, "filterCutoff", 100.0f);
                                  } });
    const auto early = peakBetween (output, changeSample + 240, changeSample + 480);
    const auto settled = peakBetween (output, changeSample + 9600, (int) output.size());
    std::printf ("      cutoff dropped mid-note: peak %.4f 5-10 ms later, settling at %.4f (expected about 0.0204)\n", early, settled);
    check (early > 2.0f * settled && std::abs (settled - 0.0204f) < 0.003f, "a cutoff change glides rather than jumping");
}

void testResonanceChangeReachesTheNote()
{
    // A saw with resonance raised mid-note, and nothing else moving: once its 20 ms glide is over, the
    // note should be exactly what it would have been with that resonance all along.
    const std::vector<TimedMessage> note { { 0, noteOn (45) } };
    const auto raised = render ({ .events = note,
                                  .setUp = withFilter (600.0f, 0.0f, saw),
                                  .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                  {
                                      if (blockStart == changeSample)
                                          setParameter (p, "filterResonance", 80.0f);
                                  } });
    const auto before = render ({ .events = note, .setUp = withFilter (600.0f, 0.0f, saw) });
    const auto after = render ({ .events = note, .setUp = withFilter (600.0f, 80.0f, saw) });

    // The filter's state carries the old resonance's ringing for a while, so this compares how loud the
    // end is, rather than each sample.
    const auto end = rmsBetween (raised, 40000, 48000);
    std::printf ("      resonance raised mid-note: end at %.4f, against %.4f before and %.4f all along\n", end,
                 rmsBetween (before, 40000, 48000), rmsBetween (after, 40000, 48000));
    check (std::abs (end - rmsBetween (after, 40000, 48000)) < 1.0e-4 && std::abs (end - rmsBetween (before, 40000, 48000)) > 0.005,
           "a resonance change reaches a note already playing");
}

void testNewSampleRateReachesTheFilter()
{
    // The same filtered note at 48 kHz, then, after the host changes the sample rate, at 44.1 kHz: the
    // second note should be exactly what a plug-in started at 44.1 kHz plays.
    std::unique_ptr<juce::AudioProcessor> processor (createPluginFilter());
    withFilter (900.0f, 60.0f, saw) (*processor);

    const auto playNote = [] (juce::AudioProcessor& p, double sampleRate)
    {
        p.prepareToPlay (sampleRate, 512);
        juce::AudioBuffer<float> buffer (1, 512);
        std::vector<float> output;

        for (int block = 0; block < 20; ++block)
        {
            juce::MidiBuffer midi;

            if (block == 0)
                midi.addEvent (noteOn (45), 0);

            if (block == 15)
                midi.addEvent (noteOff (45), 0);

            buffer.clear();
            p.processBlock (buffer, midi);
            output.insert (output.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 512);
        }

        return output;
    };

    playNote (*processor, 48000.0);
    const auto afterChange = playNote (*processor, 44100.0);

    std::unique_ptr<juce::AudioProcessor> fresh (createPluginFilter());
    withFilter (900.0f, 60.0f, saw) (*fresh);
    check (afterChange == playNote (*fresh, 44100.0), "after a change of sample rate, a note's filter is worked out for the new rate");
}

void testFilterSwitchCrossfades()
{
    // A 2 kHz sine; the filter (at a 200 Hz cutoff) is switched on mid-note, and in another render
    // switched off. Either way the output shouldn't jump.
    const std::vector<TimedMessage> note { { 0, noteOn (96) } };
    auto switchAtChange = [] (float enabled)
    {
        return [enabled] (juce::AudioProcessor& p, int blockStart)
        {
            if (blockStart == changeSample)
                setParameter (p, "filterEnabled", enabled);
        };
    };

    const auto switchedOn = render ({ .events = note,
                                      .setUp = [] (juce::AudioProcessor& p) { setParameter (p, "filterCutoff", 200.0f); },
                                      .beforeEachBlock = switchAtChange (1.0f) });
    const auto switchedOff = render ({ .events = note, .setUp = withFilter (200.0f, 0.0f), .beforeEachBlock = switchAtChange (0.0f) });

    auto stepNear = [] (const std::vector<float>& output)
    {
        return largestStep (std::vector<float> (output.begin() + changeSample - 10, output.begin() + changeSample + 600));
    };

    const auto unfilteredStep = largestStep (std::vector<float> (switchedOn.begin(), switchedOn.begin() + changeSample));
    std::printf ("      largest step: %.4f unfiltered, %.4f switching on, %.4f switching off\n",
                 unfilteredStep, stepNear (switchedOn), stepNear (switchedOff));
    check (stepNear (switchedOn) <= unfilteredStep * 1.1f && stepNear (switchedOff) <= unfilteredStep * 1.1f,
           "switching the filter on or off during a note doesn't jump");
    check (peakBetween (switchedOn, changeSample + 2400, (int) switchedOn.size()) < 0.01f,
           "once switched on, the filter takes effect");
}

void testEachNoteStartsWithCleanFilter()
{
    // A ringing filter (100 Hz, full resonance). The first note ends, and a second starts on the same
    // voice soon after. It should sound exactly as if it were the only note ever played.
    constexpr int secondNoteStart = 3120;
    const auto setUp = withFilter (100.0f, 100.0f, saw);
    const auto twoNotes = render ({ .numSamples = 9600,
                                    .events = { { 0, noteOn (45) }, { 2400, noteOff (45) }, { secondNoteStart, noteOn (57) } },
                                    .setUp = setUp });
    const auto secondAlone = render ({ .numSamples = 9600, .events = { { secondNoteStart, noteOn (57) } }, .setUp = setUp });
    check (std::equal (twoNotes.begin() + secondNoteStart, twoNotes.end(), secondAlone.begin() + secondNoteStart),
           "every note starts with a clean filter, whatever the voice played before");
}

void testFilterBlockSizeIndependence()
{
    const std::vector<TimedMessage> events { { 3, noteOn (48) },
                                             { 700, noteOn (55) },
                                             { 2000, juce::MidiMessage::pitchWheel (1, 13000) },
                                             { 4000, noteOff (48) } };
    const auto setUp = withFilter (800.0f, 50.0f, square);
    const auto blocksOf1 = render ({ .blockSize = 1, .numSamples = 8000, .events = events, .setUp = setUp });
    const auto blocksOf7 = render ({ .blockSize = 7, .numSamples = 8000, .events = events, .setUp = setUp });
    const auto blocksOf512 = render ({ .numSamples = 8000, .events = events, .setUp = setUp });
    check (blocksOf1 == blocksOf7 && blocksOf7 == blocksOf512, "with the filter on, output is identical with block sizes 1, 7 and 512");
}

void testHighResonanceSweepStaysFinite()
{
    // A saw chord at full resonance, the cutoff jumping between 20 Hz and 20 kHz on every block.
    // Nothing should blow up: the output stays finite and keeps sounding.
    const auto output = render ({ .events = { { 0, noteOn (40) }, { 0, noteOn (52) }, { 0, noteOn (64) } },
                                  .setUp = withFilter (1000.0f, 100.0f, saw),
                                  .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                                  {
                                      setParameter (p, "filterCutoff", (blockStart / 512) % 2 == 0 ? 20.0f : 20000.0f);
                                  } });
    bool allFinite = true;

    for (auto s : output)
        allFinite = allFinite && std::isfinite (s);

    check (allFinite && peakBetween (output, 24000, 48000) > 0.01f, "full resonance with a wildly moving cutoff stays stable");
}

} // namespace

void testFilterBypassIndependentOfBlockSize()
{
    // A4 through a 440 Hz low-pass at full resonance. The filter is switched off at sample 2,048 and on
    // again at 2,560, just after its 10 ms fade-out ends at 2,528. Whatever the block size, and even with
    // an ignored controller splitting the block where the fade ends, it should restart clean.
    const auto bypassed = [] (int blockSize, bool withController)
    {
        std::vector<TimedMessage> events { { 0, noteOn (69) } };

        if (withController)
            events.push_back ({ 2528, controller (7, 100) });

        return render ({ .blockSize = blockSize,
                         .numSamples = 9600,
                         .events = events,
                         .setUp = [] (juce::AudioProcessor& p)
                         {
                             setParameter (p, "filterEnabled", 1.0f);
                             setParameter (p, "filterCutoff", 440.0f);
                             setParameter (p, "filterResonance", 100.0f);
                         },
                         .beforeEachBlock = [] (juce::AudioProcessor& p, int blockStart)
                         {
                             if (blockStart == 2048)
                                 setParameter (p, "filterEnabled", 0.0f);
                             else if (blockStart == 2560)
                                 setParameter (p, "filterEnabled", 1.0f);
                         } });
    };

    const auto small = bypassed (32, false), large = bypassed (512, false), split = bypassed (512, true);
    std::printf ("      32- vs 512-sample blocks: largest difference %.2e; with a controller at 2,528: %.2e\n",
                 largestDifference (small, large), largestDifference (split, large));
    check (small == large && split == large, "switching the filter back on just after its fade-out sounds the same at any block size");
}

void runSoundTests()
{
    testDefaultWaveformIsSine();
    testWaveformsAreEquallyLoud();
    testWaveformChangeCrossfades();
    testNoteAfterWaveformChangeStartsDirectly();
    testPositionLeavesSingleFramesAlone();
    testSineToSawMorphs();
    testWavetablesPlayThroughThePlugIn();
    testPositionGlides();
    testNoteStartsAtPosition();
    testPositionDoesntDependOnBlockSize();
    testStolenNoteKeepsItsPosition();
    testPositionEnvelopeSweepsPosition();
    testPositionEnvelopeReleases();
    testPositionEnvelopeWithTheLfo();
    testPositionEnvelopeStopsAtTheEnds();
    testPositionEnvelopeDoesNothingUntilAsked();
    testEveryNoteHasItsOwnPositionEnvelope();
    testPositionEnvAmountGlides();
    testPositionEnvelopeFollowsItsKnobs();
    testPositionEnvelopeDoesntDependOnBlockSize();
    testStolenNoteKeepsItsEnvelopesPosition();
    testAmpAttack();
    testAmpDecayAndSustain();
    testAmpRelease();
    testSustainChangeDuringNote();
    testDefaultEnvelopeKeepsOldSound();
    testFilterOffByDefault();
    testFilterCutsHighHarmonics();
    testOpenFilterBarelyChanges();
    testCutoffChangeGlides();
    testResonanceChangeReachesTheNote();
    testNewSampleRateReachesTheFilter();
    testFilterSwitchCrossfades();
    testEachNoteStartsWithCleanFilter();
    testFilterBlockSizeIndependence();
    testHighResonanceSweepStaysFinite();
    testDefaultFilterTypeIsLowPass();
    testHighPassRemovesLowHarmonics();
    testBandPassKeepsTheMiddle();
    testFilterTypeChangeCrossfades();
    testNoKeyTrackingByDefault();
    testFullKeyTracking();
    testHalfKeyTracking();
    testKeyTrackingStaysInRange();
    testNoFilterVelocityByDefault();
    testFullVelocityKeepsTheCutoff();
    testSofterNotesCloseTheFilter();
    testExtremeFilterVelocityStaysInRange();
    testFilterEnvelopeNoEffectByDefault();
    testFilterEnvelopeAmount();
    testFilterEnvelopeDecays();
    testFilterEnvelopeAttack();
    testFilterEnvelopeRelease();
    testReleaseAutomationAtNoteOff();
    testEachNoteHasItsOwnFilterEnvelope();
    testFilterEnvelopeBlockSizeIndependence();
    testExtremeFilterEnvelopeStaysFinite();
    testFilterBypassIndependentOfBlockSize();
}

} // namespace testing
