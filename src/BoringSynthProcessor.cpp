#include "BoringSynthProcessor.h"

#include "BoringSynthEditor.h"
#include "SynthVoice.h"

namespace boringsynth
{

namespace
{

constexpr int numVoices = 16;
constexpr int importChecksPerSecond = 10;

// How long a volume change takes to glide to its new value. Jumping instantly makes fast knob
// moves crackle ("zipper noise").
constexpr double volumeSmoothingSeconds = 0.02;

// The saved state's property for the editor window's size.
constexpr const char* editorScaleId = "editorScale";

// Last line of defence before audio leaves the plug-in. NaN or infinity would poison every
// effect after us, so it becomes silence; anything past full scale is clipped to it.
void protectOutput (juce::AudioBuffer<float>& buffer)
{
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        auto* data = buffer.getWritePointer (ch);

        for (int i = 0; i < buffer.getNumSamples(); ++i)
            data[i] = std::isfinite (data[i]) ? juce::jlimit (-1.0f, 1.0f, data[i]) : 0.0f;
    }
}

// What the host's play head says about its transport, if it has one: some hosts leave out the tempo
// or the song position, and some (and the tests, unless they give one) have no play head at all.
Transport readTransport (juce::AudioPlayHead* playHead)
{
    Transport transport;

    if (playHead == nullptr)
        return transport;

    if (const auto position = playHead->getPosition())
    {
        if (const auto bpm = position->getBpm())
            transport.tempoBpm = *bpm;

        if (const auto quarterNotes = position->getPpqPosition())
            transport.songPositionQuarterNotes = *quarterNotes;

        if (const auto samples = position->getTimeInSamples())
            transport.songPositionSamples = *samples;

        transport.isPlaying = position->getIsPlaying();
    }

    return transport;
}

} // namespace

BoringSynthProcessor::BoringSynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    // Named, so a parameter can't be connected to the wrong field: they must be in VoiceParameters'
    // order, and leaving one out doesn't compile.
    const VoiceParameters voiceParameters { .velocitySensitivity = *velocitySensitivity,
                                            .pitchBendRange = *pitchBendRange,
                                            .waveform = *waveform,
                                            .wavetablePosition = *wavetablePosition,
                                            .positionAttack = *positionAttack,
                                            .positionDecay = *positionDecay,
                                            .positionSustain = *positionSustain,
                                            .positionRelease = *positionRelease,
                                            .positionEnvAmount = *positionEnvAmount,
                                            .ampAttack = *ampAttack,
                                            .ampDecay = *ampDecay,
                                            .ampSustain = *ampSustain,
                                            .ampRelease = *ampRelease,
                                            .filterEnabled = *filterEnabled,
                                            .filterCutoff = *filterCutoff,
                                            .filterResonance = *filterResonance,
                                            .filterType = *filterType,
                                            .filterKeyTracking = *filterKeyTracking,
                                            .filterVelocity = *filterVelocity,
                                            .filterAttack = *filterAttack,
                                            .filterDecay = *filterDecay,
                                            .filterSustain = *filterSustain,
                                            .filterRelease = *filterRelease,
                                            .filterEnvAmount = *filterEnvAmount };

    voices.reserve ((size_t) numVoices);

    for (int i = 0; i < numVoices; ++i)
    {
        voices.push_back (new SynthVoice (*waveformTables, wavetableImporter, synth.getModulation(), voiceParameters));
        synth.addVoice (voices.back());
    }

    synth.addSound (new SynthSound());

    // By default the synth handles MIDI events up to 31 samples early to avoid tiny
    // render chunks. Rendering in chunks of any size keeps note timing sample-accurate.
    synth.setMinimumRenderingSubdivisionSize (1);

    // Keep this listener for the processor's lifetime, including while the editor opens or closes.
    addListener (&parameterRevision);
}

BoringSynthProcessor::~BoringSynthProcessor()
{
    removeListener (&parameterRevision);

    const juce::ScopedLock sl (wavetableSelectionLock);
    stopTimer();
}

void BoringSynthProcessor::loadWavetable (const juce::File& file)
{
    const juce::ScopedLock sl (wavetableSelectionLock);
    importToSelect = wavetableImporter.import (file);
    startTimerHz (importChecksPerSecond);
}

void BoringSynthProcessor::timerCallback()
{
    const juce::ScopedTryLock sl (wavetableSelectionLock);

    if (! sl.isLocked() || wavetableImporter.isBusy())
        return;

    stopTimer();

    if (wavetableImporter.didImportSucceed (importToSelect))
    {
        if (auto* parameter = parameters.getParameter (waveformId))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) importedWaveform));
            parameter->endChangeGesture();
        }
    }
}

void BoringSynthProcessor::prepareToPlay (double sampleRate, int)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
    publishVoiceState();

    // Start at the current volume rather than gliding to it, so a project's saved volume
    // doesn't fade in when playback starts.
    volumeGain.reset (sampleRate, volumeSmoothingSeconds);
    volumeGain.setCurrentAndTargetValue (getVolumeGain());
}

void BoringSynthProcessor::reset()
{
    const juce::ScopedLock sl (getCallbackLock());
    synth.resetVoices();
    publishVoiceState();
}

juce::AudioProcessorEditor* BoringSynthProcessor::createEditor()
{
    return new BoringSynthEditor (*this, parameters, presets, editorScale, *waveformTables, wavetableImporter, playedPosition);
}

bool BoringSynthProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void BoringSynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    synth.setTransport (readTransport (getPlayHead()), buffer.getNumSamples());
    wavetableImporter.prepareForBlock();
    synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());
    publishVoiceState();
    volumeGain.setTargetValue (getVolumeGain());
    volumeGain.applyGain (buffer, buffer.getNumSamples());
    protectOutput (buffer);
}

void BoringSynthProcessor::publishVoiceState() noexcept
{
    const SynthVoice* newest = nullptr;
    double longestRelease = 0.0;

    for (const auto* voice : voices)
    {
        if (! voice->isVoiceActive())
            continue;

        if (newest == nullptr || newest->wasStartedBefore (*voice))
            newest = voice;

        longestRelease = std::max (longestRelease, voice->getRemainingReleaseSeconds());
    }

    playedPosition.store (newest != nullptr ? newest->getLastPosition() : -1.0f);
    remainingReleaseSeconds.store (longestRelease);
}

double BoringSynthProcessor::getTailLengthSeconds() const
{
    // Cover both notes released now and those still fading after a longer release setting.
    return std::max ((double) ampRelease->load(), remainingReleaseSeconds.load());
}

int BoringSynthProcessor::getNumPrograms()
{
    return presets.getNumFactoryPresets() + 1;
}

int BoringSynthProcessor::getCurrentProgram()
{
    const auto factoryPreset = presets.getCurrentFactoryPreset();
    return factoryPreset >= 0 ? factoryPreset : getUserPresetProgram();
}

void BoringSynthProcessor::setCurrentProgram (int index)
{
    // Some hosts set the program again when they reopen a project, after restoring its settings.
    // Loading it then would throw away any changes made since choosing it, so choosing the program
    // that's already current does nothing. The user-preset program has nothing to load either: it's
    // past the factory presets, which loadFactoryPreset ignores.
    if (index != getCurrentProgram())
        presets.loadFactoryPreset (index);
}

const juce::String BoringSynthProcessor::getProgramName (int index)
{
    return index == getUserPresetProgram() ? juce::String (userPresetProgramName) : presets.getFactoryPresetName (index);
}

int BoringSynthProcessor::getUserPresetProgram() const
{
    return presets.getNumFactoryPresets();
}

juce::ValueTree BoringSynthProcessor::copyProjectSettings()
{
    auto state = parameters.copyState();
    state.setProperty (stateVersionId, currentStateVersion, nullptr);
    presets.writeTo (state);
    return state;
}

void BoringSynthProcessor::ParameterRevision::audioProcessorParameterChanged (juce::AudioProcessor*, int, float)
{
    // JUCE forwards this after the parameter tree has marked its state for updating.
    value.fetch_add (1, std::memory_order_release);
}

bool BoringSynthProcessor::hasPreservedNewerProject() const
{
    const juce::ScopedLock sl (projectStateLock);
    return newerProjectState.getSize() != 0;
}

bool BoringSynthProcessor::isKeepingNewerProject()
{
    juce::ValueTree original;

    {
        const juce::ScopedLock sl (projectStateLock);
        original = stateWhenNewerProjectArrived;
    }

    if (! original.isValid())
        return false;

    // Compare the settings first so turning a knob doesn't serialise a large wavetable on each tick.
    auto settings = copyProjectSettings();
    auto originalSettings = original.createCopy();
    originalSettings.removeChild (originalSettings.getChildWithName (WavetableImporter::stateChildId), nullptr);

    if (! settings.isEquivalentTo (originalSettings))
        return false;

    wavetableImporter.writeTo (settings);
    return settings.isEquivalentTo (original);
}

void BoringSynthProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = copyProjectSettings();
    wavetableImporter.writeTo (state);

    {
        const juce::ScopedLock sl (projectStateLock);

        if (newerProjectState.getSize() != 0 && state.isEquivalentTo (stateWhenNewerProjectArrived))
        {
            destData = newerProjectState;
            return;
        }
    }

    state.setProperty (editorScaleId, editorScale.load(), nullptr);

    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void BoringSynthProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // Projects saved before the plug-in had parameters hold no state, and anything that isn't
    // our state is ignored. Either way the parameters keep their current values.
    const auto xml = getXmlFromBinary (data, sizeInBytes);

    if (xml == nullptr || ! xml->hasTagName (stateTag))
        return;

    // Cancel an older import before it can change the table or Waveform after the snapshot below.
    const juce::ScopedLock selection (wavetableSelectionLock);
    wavetableImporter.cancelImport();

    // A project from a newer version might mean something different by the same settings, so it isn't
    // loaded. Its bytes are kept to save back unless something changes (see getStateInformation), and
    // the window says so.
    if (xml->getIntAttribute (stateVersionId, currentStateVersion) > currentStateVersion)
    {
        auto state = copyProjectSettings();
        wavetableImporter.writeTo (state);

        {
            const juce::ScopedLock sl (projectStateLock);
            newerProjectState.replaceAll (data, (size_t) sizeInBytes);
            stateWhenNewerProjectArrived = state;
        }

        newerProjectNotice.sendChangeMessage();
        return;
    }

    {
        const juce::ScopedLock sl (projectStateLock);
        newerProjectState.reset();
        stateWhenNewerProjectArrived = {};
    }

    auto state = juce::ValueTree::fromXml (*xml);

    // Its imported wavetable first, so it's ready when Waveform turns to it. It isn't a parameter, so it
    // isn't left among them.
    wavetableImporter.readFrom (state, WavetableImporter::IfNoneSaved::clear);
    state.removeChild (state.getChildWithName (WavetableImporter::stateChildId), nullptr);
    presets.readFrom (state);

    // Projects saved before the window could be resized open it at its normal size. An open window
    // keeps its size; the next one opens at this.
    editorScale = juce::jlimit (BoringSynthEditor::minScale, BoringSynthEditor::maxScale,
                                (float) state.getProperty (editorScaleId, 1.0f));

    // The preset and window size belong to the project, not the parameters, so they're kept out of the
    // parameter tree, which user presets are saved from.
    PresetManager::removeFrom (state);
    state.removeProperty (editorScaleId, nullptr);

    parameters.replaceState (state);

    // JUCE's on/off parameters keep whatever value a host last gave them: 0.22, say, which counts as
    // off. Restoring a state with one off then leaves 0.22 alone, as it already counts as off, and
    // the host reads back 0.22 rather than the 0 it saved. So set each one to exactly on or off.
    // This only tidies a value the host already counts as the same, so the host isn't told: some hosts
    // would mark the project as changed, or record automation, just from opening it.
    for (auto* parameter : getParameters())
        if (auto* toggle = dynamic_cast<juce::AudioParameterBool*> (parameter))
            if (const auto exact = toggle->get() ? 1.0f : 0.0f; parameter->getValue() != exact)
                parameter->setValue (exact);
}

float BoringSynthProcessor::getVolumeGain() const
{
    return juce::Decibels::decibelsToGain (volumeDb->load(), minVolumeDb);
}

} // namespace boringsynth

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new boringsynth::BoringSynthProcessor();
}
