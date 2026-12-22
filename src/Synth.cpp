#include "Synth.h"

#include "Parameters.h"
#include "SynthVoice.h"

#include <algorithm>

namespace boringsynth
{

namespace
{

// How long the LFO's depth takes to follow its knob, so turning it doesn't make the pitch jump.
constexpr double lfoDepthSmoothingSeconds = 0.02;

// How long a change of LFO destination takes to fade the LFO out of the old one and into the new.
constexpr double lfoDestinationSwitchSeconds = 0.01;

// How long a change of LFO shape takes to fade from the old shape to the new one.
constexpr double lfoShapeCrossfadeSeconds = 0.01;

// MIDI controller numbers.
constexpr int modWheelController = 1;
constexpr int resetAllControllers = 121;
constexpr int pitchWheelCentre = 8192;

// Tolerance in LFO cycles for matching the song position. Ordinary playback stays within this
// tolerance, regardless of block size.
constexpr double lfoSyncTolerance = 1.0e-4;

// How far the LFO moves the pitch, in semitones either way, for a depth from 0 to 1. Squared, so
// most of the knob goes to the small depths vibrato uses: 20 % is about half a semitone, and 100 %
// is the full octave. At a depth of 0 it's exactly 0.
float lfoPitchSemitones (float depth) noexcept
{
    return maxLfoPitchSemitones * depth * depth;
}

// The LFO's effect on a note's level, for a depth from 0 to 1 and the LFO's value from -1 to 1:
// full level at the LFO's peak, down to 1 - depth at its trough. Never more than 1, so the LFO can't
// push the output past full scale. At a depth of 0 it's exactly 1.
float lfoGain (float depth, float lfoValue) noexcept
{
    return 1.0f - depth * (1.0f - lfoValue) * 0.5f;
}

} // namespace

Synth::Synth (const LfoParameters& lfoParameters)
    : parameters (lfoParameters)
{
}

void Synth::setCurrentPlaybackSampleRate (double newRate)
{
    Synthesiser::setCurrentPlaybackSampleRate (newRate);

    // The LFO starts again from the beginning of its cycle, in its current shape and at the current
    // depth rather than fading or gliding to them.
    lfo.reset();
    previousCappedSongBlock.reset();
    lfo.setShape (getCurrentShape(), 0);
    lfoDepth.reset (newRate, lfoDepthSmoothingSeconds);
    lfoDepth.setCurrentAndTargetValue (getLfoDepthTarget());

    const auto destination = getCurrentDestination();

    for (int i = 0; i < (int) destinationAmounts.size(); ++i)
    {
        destinationAmounts[(size_t) i].reset (newRate, lfoDestinationSwitchSeconds);
        destinationAmounts[(size_t) i].setCurrentAndTargetValue (i == destination ? 1.0f : 0.0f);
    }
}

void Synth::renderVoices (juce::AudioBuffer<float>& outputAudio, int startSample, int numSamples)
{
    const auto currentSampleRate = getSampleRate();
    const auto lfoPhaseDelta = currentSampleRate > 0.0 ? juce::MathConstants<double>::twoPi * getLfoRateHz() / currentSampleRate : 0.0;
    const auto lfoJumpSamples = lfoJumpSeconds * currentSampleRate;
    // Picks up moves of the depth knob and the mod wheel; either way the depth glides.
    lfoDepth.setTargetValue (getLfoDepthTarget());

    // A change of shape fades from the old one to the new one.
    lfo.setShape (getCurrentShape(), juce::roundToInt (lfoShapeCrossfadeSeconds * currentSampleRate));

    // A change of destination crossfades from the old one to the new one.
    const auto destination = getCurrentDestination();

    for (int i = 0; i < (int) destinationAmounts.size(); ++i)
        destinationAmounts[(size_t) i].setTargetValue (i == destination ? 1.0f : 0.0f);

    // The LFO moves on one sample at a time, in order, so the voices hear the same LFO whatever
    // size of block the host sends.
    while (numSamples > 0)
    {
        const auto numThisTime = std::min (numSamples, Modulation::maxSamples);
        modulation.startSample = startSample;

        for (int i = 0; i < numThisTime; ++i)
        {
            const auto depth = lfoDepth.getNextValue();
            const auto lfoValue = lfo.getNextSample (lfoPhaseDelta, lfoJumpSamples);
            const auto pitchDepth = depth * destinationAmounts[(size_t) pitchDestination].getNextValue();
            const auto volumeDepth = depth * destinationAmounts[(size_t) volumeDestination].getNextValue();
            const auto cutoffDepth = depth * destinationAmounts[(size_t) cutoffDestination].getNextValue();
            const auto positionDepth = depth * destinationAmounts[(size_t) positionDestination].getNextValue();

            modulation.pitchRatios[(size_t) i] = std::exp2 (lfoPitchSemitones (pitchDepth) * lfoValue / 12.0f);
            modulation.gains[(size_t) i] = lfoGain (volumeDepth, lfoValue);
            modulation.cutoffOctaves[(size_t) i] = maxLfoCutoffOctaves * cutoffDepth * lfoValue;
            modulation.positionOffsets[(size_t) i] = positionDepth * lfoValue;
        }

        Synthesiser::renderVoices (outputAudio, startSample, numThisTime);
        startSample += numThisTime;
        numSamples -= numThisTime;
    }
}

void Synth::noteOn (int midiChannel, int midiNoteNumber, float velocity)
{
    // With retrigger on, every note starts the LFO from the beginning of its cycle. If other notes are
    // sounding, it fades from where it had got to over the same 5 ms as the saw's and square's jumps,
    // so they don't jump. After silence there's nothing to fade from, so it starts cleanly and every
    // note played on its own sounds the same whenever it's played.
    if (parameters.retrigger.load() >= 0.5f)
    {
        const auto anySounding = std::any_of (voices.begin(), voices.end(), [] (auto* voice)
                                              { return static_cast<const SynthVoice*> (voice)->isSounding(); });
        lfo.restart (anySounding ? juce::roundToInt (lfoJumpSeconds * getSampleRate()) : 0);
    }

    Synthesiser::noteOn (midiChannel, midiNoteNumber, velocity);
}

void Synth::allNotesOff (int midiChannel, bool allowTailOff)
{
    if (midiChannel <= 0)
    {
        Synthesiser::allNotesOff (midiChannel, allowTailOff);
        return;
    }

    const juce::ScopedLock sl (lock);

    // JUCE routes both CC 120 and CC 123 here. Release the keys on this channel so its pedal-up
    // releases every note on it through its envelope, including notes the pedal was holding.
    for (auto* voice : voices)
    {
        if (voice->isPlayingChannel (midiChannel))
        {
            voice->setKeyDown (false);

            if (! allowTailOff)
                stopVoice (voice, 1.0f, false);
        }
    }

    handleSustainPedal (midiChannel, false);
}

void Synth::resetVoices()
{
    const juce::ScopedLock sl (lock);

    for (auto* voice : voices)
        static_cast<SynthVoice*> (voice)->reset();

    for (int channel = 1; channel <= 16; ++channel)
        handleSustainPedal (channel, false);
}

void Synth::handleController (int midiChannel, int controllerNumber, int controllerValue)
{
    // MIDI's mod wheel, controller 1. Its fine-resolution half, controller 33, is ignored.
    if (controllerNumber == modWheelController)
        modWheel = (float) controllerValue / 127.0f;
    else if (controllerNumber == resetAllControllers)
    {
        modWheel = 0.0f;
        handleSustainPedal (midiChannel, false);
        lastPitchWheelValues[midiChannel - 1] = pitchWheelCentre;
        handlePitchWheel (midiChannel, pitchWheelCentre);
    }

    Synthesiser::handleController (midiChannel, controllerNumber, controllerValue);
}

bool Synth::CappedSongBlock::continuesInto (const CappedSongBlock& next, double currentSampleRate) const noexcept
{
    const auto beatsAdvanced = next.quarterNotes - quarterNotes;
    if (noteQuarterNotes != next.noteQuarterNotes || (numSamples > 0 && beatsAdvanced <= 0.0))
        return false;

    const auto seconds = numSamples / currentSampleRate;
    const auto expectedBeats = seconds * quarterNotesPerSecond;
    const auto tolerance = lfoSyncTolerance * quarterNotesPerSecond / maxSyncedLfoRateHz;

    if (samplePosition.has_value() && next.samplePosition.has_value() && *samplePosition != *next.samplePosition)
    {
        // Subtract unsigned positions so even a jump across the signed range is well defined.
        const auto sampleAdvance = static_cast<std::uint64_t> (*next.samplePosition) - static_cast<std::uint64_t> (*samplePosition);
        if (*next.samplePosition > *samplePosition && sampleAdvance == static_cast<std::uint64_t> (numSamples))
            return true;

        // Hosts can rebase their sample timeline on a tempo change while the beats stay continuous.
        return next.quarterNotesPerSecond != quarterNotesPerSecond && std::abs (beatsAdvanced - expectedBeats) <= tolerance;
    }

    // With only a usable beat position, a tempo step or ramp can advance anywhere between these
    // bounds. A short seek during the change can look the same to a host that reports no samples.
    const auto beatsAtNewTempo = seconds * next.quarterNotesPerSecond;
    const auto [minBeats, maxBeats] = std::minmax (expectedBeats, beatsAtNewTempo);
    return beatsAdvanced >= minBeats - tolerance && beatsAdvanced <= maxBeats + tolerance;
}

void Synth::setTransport (const Transport& transport, int numSamples)
{
    if (transport.tempoBpm.has_value() && *transport.tempoBpm > 0.0)
        tempoBpm = *transport.tempoBpm;

    // While playing, the song sets the synced LFO's phase unless notes are set to retrigger it.
    const auto followSong = isSynced() && parameters.retrigger.load() < 0.5f
                         && transport.isPlaying && transport.songPositionQuarterNotes.has_value();

    if (! followSong)
    {
        previousCappedSongBlock.reset();
        return;
    }

    constexpr auto twoPi = juce::MathConstants<double>::twoPi;
    const auto quarterNotes = *transport.songPositionQuarterNotes;
    const auto quarterNotesPerSecond = tempoBpm / 60.0;
    const auto noteQuarterNotes = getSyncedCycleQuarterNotes();
    // At high tempos the 50 Hz cap makes each cycle span more of the song's quarter notes.
    const auto cappedQuarterNotes = quarterNotesPerSecond / maxSyncedLfoRateHz;
    const auto currentSampleRate = getSampleRate();

    if (cappedQuarterNotes >= noteQuarterNotes && currentSampleRate > 0.0)
    {
        const CappedSongBlock block { transport.songPositionSamples, quarterNotes, quarterNotesPerSecond, noteQuarterNotes, numSamples };
        const auto continuesSong = previousCappedSongBlock.has_value() && previousCappedSongBlock->continuesInto (block, currentSampleRate);
        previousCappedSongBlock = block;

        // The capped LFO advances at 50 Hz through continuous playback independently of tempo.
        if (continuesSong)
            return;
    }
    else
    {
        previousCappedSongBlock.reset();
    }

    const auto cycles = quarterNotes / std::max (noteQuarterNotes, cappedQuarterNotes);
    const auto songPhase = twoPi * (cycles - std::floor (cycles));
    const auto drift = std::remainder (songPhase - lfo.getPhase(), twoPi) / twoPi;

    if (std::abs (drift) > lfoSyncTolerance)
        lfo.restart (juce::roundToInt (lfoJumpSeconds * currentSampleRate), songPhase < twoPi ? songPhase : 0.0);
}

// The LFO's rate in Hz: the knob's, or synced, a cycle every so many quarter notes at the tempo, at
// most maxSyncedLfoRateHz.
double Synth::getLfoRateHz() const
{
    if (! isSynced())
        return parameters.rate.load();

    return std::min (tempoBpm / 60.0 / getSyncedCycleQuarterNotes(), maxSyncedLfoRateHz);
}

double Synth::getSyncedCycleQuarterNotes() const
{
    return lfoSyncRateQuarterNotes[juce::jlimit (0, lfoSyncRateNames.size() - 1, juce::roundToInt (parameters.syncRate.load()))];
}

bool Synth::isSynced() const
{
    return parameters.sync.load() >= 0.5f;
}

// The LFO's depth, 0 to 1: the knob, plus the mod wheel scaled by how much it adds, at most 1. With
// the wheel's amount at 0 it's exactly the knob.
float Synth::getLfoDepthTarget() const
{
    return std::min (1.0f, parameters.depth.load() / 100.0f + parameters.modWheelDepth.load() / 100.0f * modWheel);
}

int Synth::getCurrentShape() const
{
    return juce::jlimit (0, lfoShapeNames.size() - 1, juce::roundToInt (parameters.shape.load()));
}

int Synth::getCurrentDestination() const
{
    return juce::jlimit (0, lfoDestinationNames.size() - 1, juce::roundToInt (parameters.destination.load()));
}

} // namespace boringsynth
