#include "TestHelpers.h"

// Parameter tests: the parameters exist with the IDs saved projects rely on, and the plug-in's
// state survives a save and reload.

namespace testing
{

namespace
{

std::unique_ptr<juce::AudioProcessor> createProcessor()
{
    return std::unique_ptr<juce::AudioProcessor> (createPluginFilter());
}

// Every parameter added after Volume, the first. testStateFromOlderVersions removes all of these from
// a saved state, as a project saved before they existed wouldn't have them. A new parameter goes at
// the end; testEveryParameterIsCovered fails until it's here.
const char* const laterParameterIds[] { "velocitySensitivity", "pitchBendRange", "waveform",
                                        "ampAttack", "ampDecay", "ampSustain", "ampRelease",
                                        "filterEnabled", "filterCutoff", "filterResonance", "filterType", "filterKeyTracking",
                                        "filterAttack", "filterDecay", "filterSustain", "filterRelease", "filterEnvAmount",
                                        "filterVelocity",
                                        "lfoRate", "lfoDepth", "lfoDestination", "lfoShape",
                                        "modWheelLfoDepth", "lfoRetrigger", "lfoSync", "lfoSyncRate" };

juce::StringArray getParameterIds (juce::AudioProcessor& processor)
{
    juce::StringArray ids;

    for (auto* parameter : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
            ids.add (ranged->getParameterID());

    return ids;
}

void testEveryParameterIsCovered()
{
    // The plug-in's parameters should be exactly Volume and laterParameterIds, so the saved-state
    // tests below cover every one of them.
    auto processor = createProcessor();
    juce::StringArray known { "volume" };

    for (auto* id : laterParameterIds)
        known.add (id);

    const auto actual = getParameterIds (*processor);
    juce::StringArray notKnown, notInPlugin;

    for (const auto& id : actual)
        if (! known.contains (id))
            notKnown.add (id);

    for (const auto& id : known)
        if (! actual.contains (id))
            notInPlugin.add (id);

    if (! notKnown.isEmpty() || ! notInPlugin.isEmpty())
        std::printf ("      missing from laterParameterIds: %s; listed but not in the plug-in: %s\n",
                     notKnown.joinIntoString (", ").toRawUTF8(), notInPlugin.joinIntoString (", ").toRawUTF8());

    check (notKnown.isEmpty() && notInPlugin.isEmpty() && actual.size() == known.size(),
           "every parameter is listed in laterParameterIds (or is Volume), so the saved-state tests cover it");
}

void testVolumeParameter()
{
    auto processor = createProcessor();

    // The ID is spelled out here on purpose, not shared with the plug-in's code: if someone
    // renames it there, this fails, because saved projects would lose their volume setting.
    check (findParameter (*processor, "volume") != nullptr, "parameter ID 'volume' exists");
    check (std::abs (getParameter (*processor, "volume")) < 0.01f, "volume defaults to 0 dB");
}

void testVolumeText()
{
    auto processor = createProcessor();
    auto* volume = findParameter (*processor, "volume");

    if (volume == nullptr)
        return;

    check (volume->getText (volume->convertTo0to1 (-6.0f), 10) == "-6.0", "volume -6 dB displays as '-6.0'");
    check (volume->getText (0.0f, 10) == "-inf", "minimum volume displays as '-inf'");
    check (std::abs (volume->convertFrom0to1 (volume->getValueForText ("-inf")) - (-60.0f)) < 0.01f,
           "typing '-inf' sets the minimum volume");
}

void testVelocitySensitivityParameter()
{
    auto processor = createProcessor();
    auto* sensitivity = findParameter (*processor, "velocitySensitivity");

    // Spelled out on purpose, like 'volume' above.
    check (sensitivity != nullptr, "parameter ID 'velocitySensitivity' exists");

    if (sensitivity == nullptr)
        return;

    check (std::abs (getParameter (*processor, "velocitySensitivity")) < 0.01f, "velocity sensitivity defaults to 0 %");
    check (sensitivity->getText (sensitivity->convertTo0to1 (50.0f), 10) == "50", "50 % sensitivity displays as '50'");
}

void testPitchBendRangeParameter()
{
    auto processor = createProcessor();
    auto* range = findParameter (*processor, "pitchBendRange");

    // Spelled out on purpose, like 'volume' above.
    check (range != nullptr, "parameter ID 'pitchBendRange' exists");

    if (range == nullptr)
        return;

    check (std::abs (getParameter (*processor, "pitchBendRange") - 2.0f) < 0.01f, "pitch bend range defaults to 2 semitones");
    check (range->getText (range->convertTo0to1 (12.0f), 10) == "12", "a 12 semitone range displays as '12'");
    check (std::abs (range->convertFrom0to1 (1.0f) - 24.0f) < 0.01f, "pitch bend range goes up to 24 semitones");
}

void testWaveformParameter()
{
    auto processor = createProcessor();
    auto* waveform = findParameter (*processor, "waveform");

    // Spelled out on purpose, like 'volume' above.
    check (waveform != nullptr, "parameter ID 'waveform' exists");

    if (waveform == nullptr)
        return;

    check (std::abs (getParameter (*processor, "waveform")) < 0.01f, "the waveform defaults to the first choice");

    // A DAW saves the choice by position, so the list must keep this order forever. New waveforms
    // can only be added to the end.
    const juce::StringArray expected { "Sine", "Triangle", "Saw", "Square" };
    bool inOrder = true;

    for (int i = 0; i < expected.size(); ++i)
        inOrder = inOrder && waveform->getText (waveform->convertTo0to1 ((float) i), 20) == expected[i];

    check (inOrder, "the waveform choices are Sine, Triangle, Saw and Square, in their permanent order");

    auto* choice = dynamic_cast<juce::AudioParameterChoice*> (waveform);
    check (choice != nullptr && choice->choices.size() == expected.size(), "there are no other waveforms");
}

void testAmpEnvelopeParameters()
{
    auto processor = createProcessor();

    // Spelled out on purpose, like 'volume' above. "amp" leaves room for a filter envelope.
    bool allExist = true;

    for (auto* id : { "ampAttack", "ampDecay", "ampSustain", "ampRelease" })
        allExist = allExist && findParameter (*processor, id) != nullptr;

    check (allExist, "parameter IDs 'ampAttack', 'ampDecay', 'ampSustain' and 'ampRelease' exist");

    if (! allExist)
        return;

    // The defaults reproduce the plug-in before the envelope: instant, held, 5 ms release.
    check (getParameter (*processor, "ampAttack") == 0.0f
               && std::abs (getParameter (*processor, "ampSustain") - 100.0f) < 0.01f
               && std::abs (getParameter (*processor, "ampRelease") - 0.005f) < 1.0e-6f,
           "the amp envelope defaults to an instant attack, full sustain and a 5 ms release");

    auto* attack = findParameter (*processor, "ampAttack");
    auto* decay = findParameter (*processor, "ampDecay");
    auto* release = findParameter (*processor, "ampRelease");

    check (release->getText (release->getValue(), 20) == "5 ms" && attack->getText (attack->convertTo0to1 (1.5f), 20) == "1.50 s",
           "times show in milliseconds under a second ('5 ms') and seconds above ('1.50 s')");
    check (std::abs (attack->convertFrom0to1 (attack->getValueForText ("250 ms")) - 0.25f) < 0.001f
               && std::abs (attack->convertFrom0to1 (attack->getValueForText ("2 s")) - 2.0f) < 0.001f,
           "typing '250 ms' or '2 s' sets those times");
    check (std::abs (attack->convertFrom0to1 (0.5f) - 0.5f) < 0.01f && std::abs (release->convertFrom0to1 (0.5f) - 0.5f) < 0.01f,
           "the middle of a time knob is half a second, leaving most of its travel to short times");
    check (std::abs (decay->convertFrom0to1 (0.0f) - 0.005f) < 1.0e-6f && std::abs (release->convertFrom0to1 (0.0f) - 0.005f) < 1.0e-6f
               && std::abs (release->convertFrom0to1 (1.0f) - 10.0f) < 0.001f,
           "decay and release go from 5 ms (so they never click) up to 10 s");

    // The DAW is told how long notes keep sounding after their keys are released.
    setParameter (*processor, "ampRelease", 2.0f);
    check (std::abs (processor->getTailLengthSeconds() - 2.0) < 0.001, "the plug-in reports its release time as its tail length");
}

void testTailLengthTracksReleases()
{
    constexpr int release = 8 * 512;
    constexpr int shorten = release + 48 * 512;
    constexpr int later = shorten + 12 * 512;
    constexpr int finished = release + 200 * 512;
    double tailAfterShortening = 0.0, tailLater = 0.0, tailFinished = 0.0;

    const auto output = render ({ .numSamples = finished + 512,
                                  .events = { { 0, noteOn (69) }, { release, noteOff (69) },
                                              { shorten, noteOn (72) }, { shorten + 128, noteOff (72) } },
                                  .setUp = [] (juce::AudioProcessor& p) { setParameter (p, "ampRelease", 2.0f); },
                                  .beforeEachBlock = [&] (juce::AudioProcessor& p, int blockStart)
                                  {
                                      if (blockStart == shorten)
                                      {
                                          setParameter (p, "ampRelease", 0.25f);
                                          tailAfterShortening = p.getTailLengthSeconds();
                                      }
                                      else if (blockStart == later)
                                          tailLater = p.getTailLengthSeconds();
                                      else if (blockStart == finished)
                                          tailFinished = p.getTailLengthSeconds();
                                  } });
    const auto audioEnd = lastNonZeroIndex (output) + 1;
    const auto remainingAtShorten = (audioEnd - shorten) / testSampleRate;
    const auto remainingLater = (audioEnd - later) / testSampleRate;
    check (remainingAtShorten > 1.4 && tailAfterShortening >= remainingAtShorten && tailAfterShortening < remainingAtShorten + 0.02,
           "the host tail still covers a long release when Amp Release is shortened");
    check (tailLater >= remainingLater && tailLater < remainingLater + 0.02,
           "the host tail counts down and follows the longest release across voices");
    check (std::abs (tailFinished - 0.25) < 0.001, "the host tail returns to Amp Release after the voices finish");
}

void testFilterParameters()
{
    auto processor = createProcessor();

    // Spelled out on purpose, like 'volume' above.
    bool allExist = true;

    for (auto* id : { "filterEnabled", "filterCutoff", "filterResonance" })
        allExist = allExist && findParameter (*processor, id) != nullptr;

    check (allExist, "parameter IDs 'filterEnabled', 'filterCutoff' and 'filterResonance' exist");

    if (! allExist)
        return;

    check (getParameter (*processor, "filterEnabled") == 0.0f
               && std::abs (getParameter (*processor, "filterCutoff") - 20000.0f) < 0.5f
               && getParameter (*processor, "filterResonance") == 0.0f,
           "the filter defaults to off, with the cutoff fully open and no resonance");

    auto* cutoff = findParameter (*processor, "filterCutoff");
    check (cutoff->getText (cutoff->convertTo0to1 (440.0f), 20) == "440 Hz" && cutoff->getText (cutoff->convertTo0to1 (1200.0f), 20) == "1.20 kHz",
           "the cutoff shows in Hz under 1 kHz ('440 Hz') and kHz above ('1.20 kHz')");
    check (std::abs (cutoff->convertFrom0to1 (cutoff->getValueForText ("1.2 kHz")) - 1200.0f) < 0.5f
               && std::abs (cutoff->convertFrom0to1 (cutoff->getValueForText ("3k")) - 3000.0f) < 0.5f
               && std::abs (cutoff->convertFrom0to1 (cutoff->getValueForText ("440 Hz")) - 440.0f) < 0.5f,
           "typing '1.2 kHz', '3k' or '440 Hz' sets those cutoffs");
    check (std::abs (cutoff->convertFrom0to1 (0.5f) - 632.46f) < 1.0f && std::abs (cutoff->convertFrom0to1 (0.0f) - 20.0f) < 0.01f,
           "the cutoff knob runs from 20 Hz, with its middle at about 632 Hz (even steps in pitch)");

    // The filter type, spelled out on purpose like the IDs above. A DAW saves the choice by
    // position, so the list must keep this order forever; new types can only go at the end.
    auto* type = findParameter (*processor, "filterType");
    check (type != nullptr, "parameter ID 'filterType' exists");

    if (type == nullptr)
        return;

    const juce::StringArray expected { "Low-pass", "High-pass", "Band-pass" };
    bool inOrder = true;

    for (int i = 0; i < expected.size(); ++i)
        inOrder = inOrder && type->getText (type->convertTo0to1 ((float) i), 20) == expected[i];

    check (getParameter (*processor, "filterType") == 0.0f, "the filter type defaults to the first choice (low-pass)");
    check (inOrder, "the filter types are Low-pass, High-pass and Band-pass, in that order");

    // Key tracking, spelled out on purpose like the IDs above.
    auto* keyTracking = findParameter (*processor, "filterKeyTracking");
    check (keyTracking != nullptr, "parameter ID 'filterKeyTracking' exists");

    if (keyTracking == nullptr)
        return;

    check (getParameter (*processor, "filterKeyTracking") == 0.0f
               && std::abs (keyTracking->convertFrom0to1 (1.0f) - 100.0f) < 0.01f
               && keyTracking->getText (keyTracking->convertTo0to1 (50.0f), 20) == "50",
           "key tracking runs from 0 to 100 %, defaults to 0 % and displays as a number ('50')");
}

void testFilterEnvelopeParameters()
{
    auto processor = createProcessor();

    // Spelled out on purpose, like 'volume' above.
    bool allExist = true;

    for (auto* id : { "filterAttack", "filterDecay", "filterSustain", "filterRelease", "filterEnvAmount" })
        allExist = allExist && findParameter (*processor, id) != nullptr;

    check (allExist, "parameter IDs 'filterAttack', 'filterDecay', 'filterSustain', 'filterRelease' and 'filterEnvAmount' exist");

    if (! allExist)
        return;

    // The amount defaults to no effect; the shape to a pluck, ready for when the amount is turned up.
    check (getParameter (*processor, "filterEnvAmount") == 0.0f
               && getParameter (*processor, "filterAttack") == 0.0f
               && std::abs (getParameter (*processor, "filterDecay") - 0.3f) < 1.0e-5f
               && getParameter (*processor, "filterSustain") == 0.0f
               && std::abs (getParameter (*processor, "filterRelease") - 0.3f) < 1.0e-5f,
           "the filter envelope defaults to no effect (amount 0), shaped as a 300 ms pluck");

    auto* amount = findParameter (*processor, "filterEnvAmount");
    check (amount->getText (amount->convertTo0to1 (2.0f), 20) == "+2.00 oct"
               && amount->getText (amount->convertTo0to1 (-1.5f), 20) == "-1.50 oct"
               && amount->getText (amount->convertTo0to1 (0.0f), 20) == "0.00 oct",
           "the envelope amount displays in octaves ('+2.00 oct', '-1.50 oct', '0.00 oct')");
    check (std::abs (amount->convertFrom0to1 (0.0f) + 8.0f) < 0.001f && std::abs (amount->convertFrom0to1 (1.0f) - 8.0f) < 0.001f,
           "the envelope amount runs from -8 to +8 octaves");
}

void testFilterVelocityParameter()
{
    auto processor = createProcessor();

    // Spelled out on purpose, like 'volume' above.
    auto* velocity = findParameter (*processor, "filterVelocity");
    check (velocity != nullptr, "parameter ID 'filterVelocity' exists");

    if (velocity == nullptr)
        return;

    check (getParameter (*processor, "filterVelocity") == 0.0f, "Filter Velocity defaults to 0 (velocity ignored)");
    check (velocity->convertFrom0to1 (0.0f) == 0.0f && std::abs (velocity->convertFrom0to1 (1.0f) - 8.0f) < 0.001f,
           "Filter Velocity runs from 0 to 8 octaves");
    check (velocity->getText (velocity->convertTo0to1 (2.5f), 20) == "2.50 oct"
               && velocity->getText (velocity->convertTo0to1 (0.0f), 20) == "0.00 oct",
           "Filter Velocity displays in octaves ('2.50 oct', '0.00 oct')");
}

void testLfoParameters()
{
    auto processor = createProcessor();

    // Spelled out on purpose, like 'volume' above.
    auto* rate = findParameter (*processor, "lfoRate");
    auto* depth = findParameter (*processor, "lfoDepth");
    check (rate != nullptr && depth != nullptr, "parameter IDs 'lfoRate' and 'lfoDepth' exist");

    if (rate == nullptr || depth == nullptr)
        return;

    check (std::abs (getParameter (*processor, "lfoRate") - 5.0f) < 1.0e-4f && getParameter (*processor, "lfoDepth") == 0.0f,
           "the LFO defaults to 5 Hz with no depth (no effect)");
    check (std::abs (rate->convertFrom0to1 (0.0f) - 0.05f) < 1.0e-5f && std::abs (rate->convertFrom0to1 (1.0f) - 20.0f) < 1.0e-3f
               && std::abs (rate->convertFrom0to1 (0.5f) - 1.0f) < 0.01f,
           "the LFO rate runs from 0.05 to 20 Hz, with 1 Hz in the middle of the knob");
    check (rate->getText (rate->convertTo0to1 (5.0f), 20) == "5.00 Hz"
               && rate->getText (rate->convertTo0to1 (0.25f), 20) == "0.25 Hz"
               && std::abs (rate->getValueForText ("2.5 Hz") - rate->convertTo0to1 (2.5f)) < 1.0e-5f,
           "the LFO rate displays in hertz ('5.00 Hz', '0.25 Hz') and accepts '2.5 Hz'");
    check (std::abs (depth->convertFrom0to1 (1.0f) - 100.0f) < 0.01f && depth->getText (depth->convertTo0to1 (50.0f), 20) == "50",
           "the LFO depth runs from 0 to 100 % and displays as a number ('50')");

    // Spelled out on purpose, like the IDs above.
    auto* destination = findParameter (*processor, "lfoDestination");
    check (destination != nullptr, "parameter ID 'lfoDestination' exists");

    if (destination == nullptr)
        return;

    const juce::StringArray expected { "Pitch", "Volume", "Filter Cutoff" };
    bool inOrder = true;

    for (int i = 0; i < expected.size(); ++i)
        inOrder = inOrder && destination->getText (destination->convertTo0to1 ((float) i), 20) == expected[i];

    check (getParameter (*processor, "lfoDestination") == 0.0f, "the LFO destination defaults to the first choice (pitch)");
    check (inOrder, "the LFO destinations are Pitch, Volume and Filter Cutoff, in that order");

    // Spelled out on purpose, like the IDs above.
    auto* shape = findParameter (*processor, "lfoShape");
    check (shape != nullptr, "parameter ID 'lfoShape' exists");

    if (shape == nullptr)
        return;

    const juce::StringArray expectedShapes { "Sine", "Triangle", "Saw", "Square" };
    bool shapesInOrder = true;

    for (int i = 0; i < expectedShapes.size(); ++i)
        shapesInOrder = shapesInOrder && shape->getText (shape->convertTo0to1 ((float) i), 20) == expectedShapes[i];

    check (getParameter (*processor, "lfoShape") == 0.0f, "the LFO shape defaults to the first choice (sine)");
    check (shapesInOrder, "the LFO shapes are Sine, Triangle, Saw and Square, in that order");

    // Only those: a waveform added to Waveform mustn't become an LFO shape.
    auto* shapeChoice = dynamic_cast<juce::AudioParameterChoice*> (shape);
    check (shapeChoice != nullptr && shapeChoice->choices.size() == expectedShapes.size(), "there are no other LFO shapes");

    // Spelled out on purpose, like the IDs above.
    auto* modWheel = findParameter (*processor, "modWheelLfoDepth");
    check (modWheel != nullptr, "parameter ID 'modWheelLfoDepth' exists");

    if (modWheel == nullptr)
        return;

    check (getParameter (*processor, "modWheelLfoDepth") == 0.0f
               && std::abs (modWheel->convertFrom0to1 (1.0f) - 100.0f) < 0.01f
               && modWheel->getText (modWheel->convertTo0to1 (25.0f), 20) == "25",
           "Mod Wheel LFO Depth runs from 0 to 100 %, defaults to 0 % (the wheel ignored) and displays as a number ('25')");

    // Spelled out on purpose, like the IDs above.
    check (findParameter (*processor, "lfoRetrigger") != nullptr, "parameter ID 'lfoRetrigger' exists");
    check (getParameter (*processor, "lfoRetrigger") == 0.0f, "LFO Retrigger defaults to off (the LFO runs freely)");

    // Spelled out on purpose, like the IDs above.
    auto* syncRate = findParameter (*processor, "lfoSyncRate");
    check (findParameter (*processor, "lfoSync") != nullptr && syncRate != nullptr, "parameter IDs 'lfoSync' and 'lfoSyncRate' exist");

    if (syncRate == nullptr)
        return;

    const juce::StringArray expectedLengths { "4/1", "2/1", "1/1", "1/2.", "1/2", "1/2T", "1/4.", "1/4",
                                              "1/4T", "1/8.", "1/8", "1/8T", "1/16.", "1/16", "1/16T", "1/32" };
    bool lengthsInOrder = std::abs (syncRate->convertFrom0to1 (1.0f) - (float) (expectedLengths.size() - 1)) < 0.01f;

    for (int i = 0; i < expectedLengths.size(); ++i)
        lengthsInOrder = lengthsInOrder && syncRate->getText (syncRate->convertTo0to1 ((float) i), 20) == expectedLengths[i];

    check (getParameter (*processor, "lfoSync") == 0.0f, "LFO Sync defaults to off (the rate is in Hz)");
    check (getParameter (*processor, "lfoSyncRate") == 7.0f, "LFO Sync Rate defaults to 1/4");
    check (lengthsInOrder, "the LFO sync rates are 4/1 down to 1/32, with dotted and triplet lengths, in that order");
}

void testStateRoundTrip()
{
    auto original = createProcessor();
    setParameter (*original, "volume", -12.0f);
    setParameter (*original, "velocitySensitivity", 75.0f);
    setParameter (*original, "pitchBendRange", 7.0f);
    setParameter (*original, "waveform", 2.0f);
    setParameter (*original, "ampAttack", 0.03f);
    setParameter (*original, "ampDecay", 1.25f);
    setParameter (*original, "ampSustain", 40.0f);
    setParameter (*original, "ampRelease", 3.0f);
    setParameter (*original, "filterEnabled", 1.0f);
    setParameter (*original, "filterCutoff", 750.0f);
    setParameter (*original, "filterResonance", 65.0f);
    setParameter (*original, "filterType", 1.0f);
    setParameter (*original, "filterKeyTracking", 80.0f);
    setParameter (*original, "filterAttack", 0.02f);
    setParameter (*original, "filterDecay", 0.8f);
    setParameter (*original, "filterSustain", 30.0f);
    setParameter (*original, "filterRelease", 1.5f);
    setParameter (*original, "filterEnvAmount", -2.5f);
    setParameter (*original, "filterVelocity", 3.25f);
    setParameter (*original, "lfoRate", 0.7f);
    setParameter (*original, "lfoDepth", 35.0f);
    setParameter (*original, "lfoDestination", 2.0f);
    setParameter (*original, "lfoShape", 3.0f);
    setParameter (*original, "modWheelLfoDepth", 40.0f);
    setParameter (*original, "lfoRetrigger", 1.0f);
    setParameter (*original, "lfoSync", 1.0f);
    setParameter (*original, "lfoSyncRate", 11.0f);

    juce::MemoryBlock state;
    original->getStateInformation (state);

    auto restored = createProcessor();
    restored->setStateInformation (state.getData(), (int) state.getSize());

    const auto restoredVolume = getParameter (*restored, "volume");
    const auto restoredSensitivity = getParameter (*restored, "velocitySensitivity");
    const auto restoredRange = getParameter (*restored, "pitchBendRange");
    std::printf ("      restored volume = %.2f dB (expected -12.00), sensitivity = %.1f %% (expected 75.0), "
                 "bend range = %.0f (expected 7)\n",
                 restoredVolume, restoredSensitivity, restoredRange);
    check (std::abs (restoredVolume - (-12.0f)) < 0.01f, "volume survives saving and reloading");
    check (std::abs (restoredSensitivity - 75.0f) < 0.01f, "velocity sensitivity survives saving and reloading");
    check (std::abs (restoredRange - 7.0f) < 0.01f, "pitch bend range survives saving and reloading");
    check (std::abs (getParameter (*restored, "waveform") - 2.0f) < 0.01f, "the waveform choice (Saw) survives saving and reloading");
    check (std::abs (getParameter (*restored, "ampAttack") - 0.03f) < 0.0001f
               && std::abs (getParameter (*restored, "ampDecay") - 1.25f) < 0.0001f
               && std::abs (getParameter (*restored, "ampSustain") - 40.0f) < 0.01f
               && std::abs (getParameter (*restored, "ampRelease") - 3.0f) < 0.0001f,
           "the amp envelope survives saving and reloading");
    check (getParameter (*restored, "filterEnabled") == 1.0f
               && std::abs (getParameter (*restored, "filterCutoff") - 750.0f) < 0.5f
               && std::abs (getParameter (*restored, "filterResonance") - 65.0f) < 0.01f
               && getParameter (*restored, "filterType") == 1.0f
               && std::abs (getParameter (*restored, "filterKeyTracking") - 80.0f) < 0.01f,
           "the filter settings (including its type, high-pass, and key tracking) survive saving and reloading");
    check (std::abs (getParameter (*restored, "filterAttack") - 0.02f) < 0.0001f
               && std::abs (getParameter (*restored, "filterDecay") - 0.8f) < 0.0001f
               && std::abs (getParameter (*restored, "filterSustain") - 30.0f) < 0.01f
               && std::abs (getParameter (*restored, "filterRelease") - 1.5f) < 0.0001f
               && std::abs (getParameter (*restored, "filterEnvAmount") + 2.5f) < 0.001f,
           "the filter envelope survives saving and reloading");
    check (std::abs (getParameter (*restored, "filterVelocity") - 3.25f) < 0.001f, "Filter Velocity survives saving and reloading");
    check (std::abs (getParameter (*restored, "lfoRate") - 0.7f) < 1.0e-4f && std::abs (getParameter (*restored, "lfoDepth") - 35.0f) < 0.01f,
           "the LFO's rate and depth survive saving and reloading");
    check (getParameter (*restored, "lfoDestination") == 2.0f, "the LFO destination (Filter Cutoff) survives saving and reloading");
    check (getParameter (*restored, "lfoShape") == 3.0f, "the LFO shape (Square) survives saving and reloading");
    check (std::abs (getParameter (*restored, "modWheelLfoDepth") - 40.0f) < 0.01f, "Mod Wheel LFO Depth survives saving and reloading");
    check (getParameter (*restored, "lfoRetrigger") == 1.0f, "LFO Retrigger survives saving and reloading");
    check (getParameter (*restored, "lfoSync") == 1.0f && getParameter (*restored, "lfoSyncRate") == 11.0f,
           "LFO Sync and its rate (1/8T) survive saving and reloading");

    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    check (xml != nullptr && xml->getIntAttribute ("stateVersion") == 2, "saved state has version 2");
}

void testEveryParameterRoundTrips()
{
    // Every parameter, including ones added later, set away from its default, saved and reloaded
    // into a new instance, comes back as it was.
    auto original = createProcessor();

    // Snapped to a value the parameter can hold (a switch's 0.8 is on, 1), so what's saved is what's
    // compared.
    for (auto* parameter : original->getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter))
            ranged->setValueNotifyingHost (ranged->convertTo0to1 (ranged->convertFrom0to1 (ranged->getDefaultValue() < 0.5f ? 0.8f : 0.2f)));

    juce::MemoryBlock state;
    original->getStateInformation (state);

    auto restored = createProcessor();
    restored->setStateInformation (state.getData(), (int) state.getSize());

    const auto originals = original->getParameters();
    const auto restoreds = restored->getParameters();
    juce::StringArray wrong;

    for (int i = 0; i < originals.size(); ++i)
    {
        const auto value = originals[i]->getValue();
        const auto movedFromDefault = std::abs (value - originals[i]->getDefaultValue()) > 0.01f;

        if (! movedFromDefault || std::abs (restoreds[i]->getValue() - value) > 1.0e-5f)
            wrong.add (originals[i]->getName (30));
    }

    if (! wrong.isEmpty())
        std::printf ("      not restored (or not moved from the default): %s\n", wrong.joinIntoString (", ").toRawUTF8());

    check (wrong.isEmpty() && originals.size() == restoreds.size(),
           "every parameter, set away from its default, survives saving and reloading");
}

void testStateFromOlderVersions()
{
    // Build the state a project saved when Volume was the only parameter would hold: a real saved
    // state with the entries for the later parameters removed.
    auto original = createProcessor();
    setParameter (*original, "volume", -12.0f);
    setParameter (*original, "velocitySensitivity", 75.0f);
    setParameter (*original, "pitchBendRange", 7.0f);
    setParameter (*original, "waveform", 2.0f);
    setParameter (*original, "ampAttack", 0.03f);
    setParameter (*original, "ampSustain", 40.0f);
    setParameter (*original, "ampRelease", 3.0f);
    setParameter (*original, "filterEnabled", 1.0f);
    setParameter (*original, "filterCutoff", 750.0f);
    setParameter (*original, "filterType", 2.0f);
    setParameter (*original, "filterKeyTracking", 80.0f);
    setParameter (*original, "filterEnvAmount", 3.0f);
    setParameter (*original, "filterVelocity", 5.0f);
    setParameter (*original, "lfoRate", 0.7f);
    setParameter (*original, "lfoDepth", 35.0f);
    setParameter (*original, "lfoDestination", 1.0f);
    setParameter (*original, "lfoShape", 2.0f);
    setParameter (*original, "modWheelLfoDepth", 60.0f);
    setParameter (*original, "lfoRetrigger", 1.0f);
    setParameter (*original, "lfoSync", 1.0f);
    setParameter (*original, "lfoSyncRate", 3.0f);

    juce::MemoryBlock state;
    original->getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());

    if (xml == nullptr)
    {
        check (false, "saved state is readable XML");
        return;
    }

    for (auto* id : laterParameterIds)
        if (auto* entry = xml->getChildByAttribute ("id", id))
            xml->removeChildElement (entry, true);

    juce::MemoryBlock oldState;
    juce::AudioProcessor::copyXmlToBinary (*xml, oldState);

    auto loaded = createProcessor();
    loaded->setStateInformation (oldState.getData(), (int) oldState.getSize());

    check (std::abs (getParameter (*loaded, "volume") - (-12.0f)) < 0.01f,
           "an older project keeps its volume");
    check (std::abs (getParameter (*loaded, "velocitySensitivity")) < 0.01f,
           "an older project loads with velocity sensitivity at 0 % (velocity ignored, as before)");
    check (std::abs (getParameter (*loaded, "pitchBendRange") - 2.0f) < 0.01f,
           "an older project loads with the default pitch bend range of 2 semitones");
    check (std::abs (getParameter (*loaded, "waveform")) < 0.01f,
           "an older project loads with the sine, its only waveform back then");
    check (getParameter (*loaded, "ampAttack") == 0.0f
               && std::abs (getParameter (*loaded, "ampSustain") - 100.0f) < 0.01f
               && std::abs (getParameter (*loaded, "ampRelease") - 0.005f) < 1.0e-6f,
           "an older project loads with the envelope that reproduces its old sound");
    check (getParameter (*loaded, "filterEnabled") == 0.0f && std::abs (getParameter (*loaded, "filterCutoff") - 20000.0f) < 0.5f,
           "an older project loads with the filter off");
    check (getParameter (*loaded, "filterType") == 0.0f, "an older project loads with the low-pass filter type, its only type back then");
    check (getParameter (*loaded, "filterKeyTracking") == 0.0f, "an older project loads with no key tracking");
    check (getParameter (*loaded, "filterEnvAmount") == 0.0f, "an older project loads with the filter envelope having no effect");
    check (getParameter (*loaded, "filterVelocity") == 0.0f, "an older project loads with velocity not affecting the filter");
    check (std::abs (getParameter (*loaded, "lfoRate") - 5.0f) < 1.0e-4f && getParameter (*loaded, "lfoDepth") == 0.0f,
           "an older project loads with the LFO at 5 Hz and no depth (no effect)");
    check (getParameter (*loaded, "lfoDestination") == 0.0f, "an older project loads with the LFO on the pitch, its only destination back then");
    check (getParameter (*loaded, "lfoShape") == 0.0f, "an older project loads with the sine LFO, its only shape back then");
    check (getParameter (*loaded, "modWheelLfoDepth") == 0.0f, "an older project loads with the mod wheel ignored, as it was");
    check (getParameter (*loaded, "lfoRetrigger") == 0.0f, "an older project loads with the LFO running freely, as it did");
    check (getParameter (*loaded, "lfoSync") == 0.0f, "an older project loads with the LFO's rate in Hz, as it was");
}

// A project as version 1, the last with wavetables, saved it: on a waveform and an LFO destination by
// their positions in its menus, with its wavetable settings and an imported table.
juce::MemoryBlock makeWavetableProject (int waveform, int lfoDestination)
{
    auto processor = createProcessor();
    setParameter (*processor, "volume", -12.0f);
    setParameter (*processor, "lfoDepth", 35.0f);
    setParameter (*processor, "modWheelLfoDepth", 60.0f);

    juce::MemoryBlock state;
    processor->getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    xml->setAttribute ("stateVersion", 1);
    xml->getChildByAttribute ("id", "waveform")->setAttribute ("value", (double) waveform);
    xml->getChildByAttribute ("id", "lfoDestination")->setAttribute ("value", (double) lfoDestination);

    for (auto* id : { "wavetablePosition", "positionAttack", "positionDecay", "positionSustain", "positionRelease", "positionEnvAmount" })
    {
        auto* parameter = xml->createNewChildElement ("PARAM");
        parameter->setAttribute ("id", id);
        parameter->setAttribute ("value", 0.5);
    }

    auto* table = xml->createNewChildElement ("ImportedWavetable");
    table->setAttribute ("name", "table.wav");
    table->setAttribute ("frames", 1);
    table->setAttribute ("data", "AAAA");

    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    return state;
}

void testProjectsWithWavetables()
{
    // Every waveform version 1 had, by position: the basic four stay, and each wavetable becomes the
    // nearest of them. Spelled out on purpose: 0 is Sine, 1 Triangle, 2 Saw and 3 Square.
    const int expected[] { 0, 1, 2, 3,
                           2,   // Sine to Saw
                           3,   // Pulse Width
                           2,   // Hard Sync
                           2,   // FM Sweep
                           3,   // FM Hollow
                           3,   // Wavefold
                           2,   // Formant
                           0,   // Harmonics
                           0 }; // Imported
    bool waveformsRight = true, restKept = true;

    for (int waveform = 0; waveform < (int) std::size (expected); ++waveform)
    {
        const auto project = makeWavetableProject (waveform, 1);
        auto loaded = createProcessor();
        loaded->setStateInformation (project.getData(), (int) project.getSize());
        waveformsRight = waveformsRight && getParameter (*loaded, "waveform") == (float) expected[waveform];
        restKept = restKept && std::abs (getParameter (*loaded, "volume") + 12.0f) < 0.01f && getParameter (*loaded, "lfoDestination") == 1.0f
                && std::abs (getParameter (*loaded, "lfoDepth") - 35.0f) < 0.01f && std::abs (getParameter (*loaded, "modWheelLfoDepth") - 60.0f) < 0.01f;
    }

    check (waveformsRight, "a project on a wavetable loads on the nearest basic waveform");
    check (restKept, "and keeps its other settings");

    // The LFO on Position (3) has nothing left to move, so it mustn't start moving something else.
    const auto project = makeWavetableProject (4, 3);
    auto loaded = createProcessor();
    loaded->setStateInformation (project.getData(), (int) project.getSize());
    check (getParameter (*loaded, "lfoDestination") == 0.0f && getParameter (*loaded, "lfoDepth") == 0.0f
               && getParameter (*loaded, "modWheelLfoDepth") == 0.0f,
           "a project with the LFO on Position loads with the LFO having no effect");

    // Saved again, it's a project like any other.
    juce::MemoryBlock saved;
    loaded->getStateInformation (saved);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), (int) saved.getSize());
    check (xml != nullptr && xml->getIntAttribute ("stateVersion") == 2 && xml->getChildByName ("ImportedWavetable") == nullptr
               && xml->getChildByAttribute ("id", "wavetablePosition") == nullptr && xml->getChildByAttribute ("id", "positionEnvAmount") == nullptr,
           "saving it again leaves the wavetable settings out");
}

void testSwitchesRestoredExactly()
{
    // A host (pluginval, here) can set an on/off parameter to an in-between value, such as 0.22,
    // which counts as off. Restoring a state with it off must then report exactly 0, not leave 0.22
    // because it already counted as off. And likewise 0.78 must come back as exactly 1.
    auto saved = createProcessor();
    setParameter (*saved, "lfoSync", 1.0f);
    juce::MemoryBlock state;
    saved->getStateInformation (state);

    auto restored = createProcessor();
    findParameter (*restored, "filterEnabled")->setValueNotifyingHost (0.22f);
    findParameter (*restored, "lfoRetrigger")->setValueNotifyingHost (0.22f);
    findParameter (*restored, "lfoSync")->setValueNotifyingHost (0.78f);
    restored->setStateInformation (state.getData(), (int) state.getSize());

    const auto filter = findParameter (*restored, "filterEnabled")->getValue();
    const auto retrigger = findParameter (*restored, "lfoRetrigger")->getValue();
    const auto sync = findParameter (*restored, "lfoSync")->getValue();
    std::printf ("      after restoring: Filter %.2f, LFO Retrigger %.2f, LFO Sync %.2f (expected 0, 0, 1)\n", filter, retrigger, sync);
    check (filter == 0.0f && retrigger == 0.0f && sync == 1.0f, "restoring a state sets on/off parameters to exactly on or off");
}

void testRestoreDoesntNotifyHostOfTidying()
{
    // Setting an in-between on/off value to exactly on or off changes nothing the host would count as a
    // change, so the host isn't told: some hosts mark the project as edited, or record automation.
    struct Counter  : public juce::AudioProcessorListener
    {
        int changes = 0;
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++changes; }
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    };

    auto saved = createProcessor();
    juce::MemoryBlock state;
    saved->getStateInformation (state);

    auto restored = createProcessor();
    findParameter (*restored, "filterEnabled")->setValueNotifyingHost (0.22f);
    Counter counter;
    restored->addListener (&counter);
    restored->setStateInformation (state.getData(), (int) state.getSize());
    restored->removeListener (&counter);
    std::printf ("      restoring a state the switches already match: %d parameter notifications\n", counter.changes);
    check (counter.changes == 0 && findParameter (*restored, "filterEnabled")->getValue() == 0.0f,
           "restoring a state tidies on/off values without telling the host they changed");
}

void testTypedValuesParseStrictly()
{
    auto processor = createProcessor();
    auto* release = findParameter (*processor, "ampRelease");
    auto* volume = findParameter (*processor, "volume");
    auto* cutoff = findParameter (*processor, "filterCutoff");
    auto* resonance = findParameter (*processor, "filterResonance");
    auto* bend = findParameter (*processor, "pitchBendRange");
    const auto seconds = [&] (const char* text) { return release->convertFrom0to1 (release->getValueForText (text)); };

    // A number on its own is milliseconds, as times under a second show.
    check (std::abs (seconds ("250") - 0.25f) < 0.001f && std::abs (seconds ("250 ms") - 0.25f) < 0.001f
               && std::abs (seconds ("0.25 s") - 0.25f) < 0.001f && std::abs (seconds ("0.25s") - 0.25f) < 0.001f,
           "'250', '250 ms' and '0.25 s' all give a quarter-second release");

    // Text that isn't a value leaves the parameter where it was.
    setParameter (*processor, "ampRelease", 0.5f);
    setParameter (*processor, "volume", -12.0f);
    setParameter (*processor, "filterCutoff", 1000.0f);
    setParameter (*processor, "filterResonance", 40.0f);
    setParameter (*processor, "pitchBendRange", 7.0f);
    auto unchanged = true;

    for (const char* typo : { "", "abc", "0,5 s", "5 mss", "-", ".", "1 2", "twelve" })
        unchanged = unchanged && release->getValueForText (typo) == release->getValue() && volume->getValueForText (typo) == volume->getValue()
                 && cutoff->getValueForText (typo) == cutoff->getValue() && resonance->getValueForText (typo) == resonance->getValue()
                 && bend->getValueForText (typo) == bend->getValue();

    check (unchanged, "a typo leaves the value as it was instead of setting Volume to 0 dB or Release to 5 ms");

    const auto tooLarge = juce::String::repeatedString ("9", 40);
    const auto unknownUnit = juce::String::fromUTF8 ("250 \xc2\xb5s");
    check (release->getValueForText (unknownUnit) == release->getValue()
               && volume->getValueForText (tooLarge) == volume->getValue()
               && cutoff->getValueForText (juce::String::repeatedString ("9", 36) + " kHz") == cutoff->getValue(),
           "an unknown Unicode unit or an overflowing number leaves the setting alone");
    check (bend->getValueForText ("4294967296") == 1.0f,
           "a large finite bend range is clamped before rounding to semitones");

    check (std::abs (volume->convertFrom0to1 (volume->getValueForText ("-6 dB")) + 6.0f) < 0.01f
               && std::abs (volume->convertFrom0to1 (volume->getValueForText ("-6")) + 6.0f) < 0.01f
               && std::abs (resonance->convertFrom0to1 (resonance->getValueForText ("25 %")) - 25.0f) < 0.01f
               && std::abs (bend->convertFrom0to1 (bend->getValueForText ("12")) - 12.0f) < 0.01f,
           "volume, percentages and semitones accept a number with or without their unit");
}

void testReadoutsTypeBackIn()
{
    // Typing a knob's own readout back in, with or without the unit the window adds, keeps its value
    // (to the readout's precision). Every unit a readout shows must be one the typed text accepts.
    auto processor = createProcessor();
    juce::StringArray invalidReadouts;

    for (auto* parameter : processor->getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter);

        if (ranged == nullptr || dynamic_cast<juce::AudioParameterBool*> (parameter) != nullptr
            || dynamic_cast<juce::AudioParameterChoice*> (parameter) != nullptr)
            continue;

        for (auto proportion : { 0.0f, 0.1f, 0.37f, 0.5f, 0.9f, 1.0f })
        {
            const auto text = ranged->getText (proportion, 20);
            const auto label = ranged->getLabel();
            const auto expected = ranged->getValueForText (text);

            for (const auto& typed : { text, text + " " + label, text + label })
            {
                if (typed != text && label.isEmpty())
                    continue;

                const auto parsed = ranged->getValueForText (typed);

                if (std::abs (parsed - expected) > 1.0e-6f || ranged->getText (parsed, 20) != text)
                    invalidReadouts.add (ranged->getParameterID() + " '" + typed + "'");
            }
        }
    }

    if (! invalidReadouts.isEmpty())
        std::printf ("      readouts that don't type back in: %s\n", invalidReadouts.joinIntoString (", ").toRawUTF8());

    check (invalidReadouts.isEmpty(), "every knob's readout can be typed back in, with or without its unit");
}

void testOldAndInvalidState()
{
    // A project saved before the plug-in had parameters holds an empty state.
    auto processor = createProcessor();
    setParameter (*processor, "volume", -12.0f);
    processor->setStateInformation (nullptr, 0);
    check (std::abs (getParameter (*processor, "volume") - (-12.0f)) < 0.01f,
           "empty state (projects from before parameters) is ignored");

    const char garbage[] = "definitely not a saved state";
    processor->setStateInformation (garbage, (int) sizeof (garbage));
    check (std::abs (getParameter (*processor, "volume") - (-12.0f)) < 0.01f, "garbage state is ignored");

    juce::MemoryBlock wrongTag;
    juce::AudioProcessor::copyXmlToBinary (juce::XmlElement ("SomethingElse"), wrongTag);
    processor->setStateInformation (wrongTag.getData(), (int) wrongTag.getSize());
    check (std::abs (getParameter (*processor, "volume") - (-12.0f)) < 0.01f,
           "state from something other than this plug-in is ignored");
}

} // namespace

void runParameterTests()
{
    testEveryParameterIsCovered();
    testVolumeParameter();
    testVolumeText();
    testVelocitySensitivityParameter();
    testPitchBendRangeParameter();
    testWaveformParameter();
    testAmpEnvelopeParameters();
    testTailLengthTracksReleases();
    testFilterParameters();
    testFilterEnvelopeParameters();
    testFilterVelocityParameter();
    testLfoParameters();
    testStateRoundTrip();
    testEveryParameterRoundTrips();
    testStateFromOlderVersions();
    testProjectsWithWavetables();
    testSwitchesRestoredExactly();
    testRestoreDoesntNotifyHostOfTidying();
    testTypedValuesParseStrictly();
    testReadoutsTypeBackIn();
    testOldAndInvalidState();
}

} // namespace testing
