#pragma once

#include "Parameters.h"
#include "PresetManager.h"
#include "Synth.h"
#include "Waveforms.h"
#include "WavetableImporter.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdint>

// A synth that plays one waveform (sine, triangle, saw, square, one of its wavetables or one you load) at the pitch of each held key,
// through an optional resonant filter (low-pass, high-pass or band-pass), shaped by an ADSR amp
// envelope. An LFO moves the pitch (vibrato), the volume (tremolo), the filter cutoff or the wavetable position. Its editor
// (BoringSynthEditor) lays out a control for every parameter, under a preset menu (PresetManager):
// factory presets, which are also its programs (with one more for anything else), and your own. The
// pitch wheel bends notes, the mod wheel can add to the LFO's depth, and the sustain pedal holds
// notes. The parameters are the output volume, velocity sensitivity, pitch bend range, waveform, wavetable position, its own envelope's attack, decay, sustain, release and amount, the amp envelope's attack, decay,
// sustain and release, the filter's on/off switch, type, cutoff, resonance, key tracking, velocity
// amount, and its own envelope's attack, decay, sustain, release and amount, the LFO's rate, depth,
// destination and shape, how much the mod wheel adds to the LFO's depth, whether each note restarts
// the LFO, and whether its rate is synced to the host's tempo, as a note length.

namespace boringsynth
{

class SynthVoice;

class BoringSynthProcessor  : public juce::AudioProcessor,
                              private juce::Timer
{
public:
    BoringSynthProcessor();
    ~BoringSynthProcessor() override;

    void prepareToPlay (double sampleRate, int) override;
    void releaseResources() override {}
    void reset() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    // The factory presets, as the host's list of programs, followed by one more, userPresetProgramName,
    // which stands for any settings that aren't a factory preset (a user preset, say). The current
    // program is the current factory preset, or that last one. Choosing it loads nothing.
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    static constexpr const char* userPresetProgramName = "(User preset)";

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    PresetManager& getPresetManager() noexcept { return presets; }

    // Whether the processor is holding a project from a newer version.
    bool hasPreservedNewerProject() const;

    // Whether saving now would return that project's original bytes. The notice sends a change
    // message when a newer project arrives.
    bool isKeepingNewerProject();
    juce::ChangeBroadcaster& getNewerProjectNotice() noexcept { return newerProjectNotice; }

    // Goes up after each parameter change is ready for the saved state to read.
    std::uint64_t getParameterRevision() const noexcept { return parameterRevision.value.load (std::memory_order_acquire); }

    const WaveformTables& getWaveformTables() const noexcept { return *waveformTables; }

    // Where in a wavetable's frames the newest note playing has got to, from 0 to 1, or negative with no
    // note playing. Updated with every block, and safe to read from any thread.
    float getPlayedPosition() const noexcept { return playedPosition.load(); }

    WavetableImporter& getWavetableImporter() noexcept { return wavetableImporter; }

    // Starts a file import from the message thread and selects Imported when it succeeds.
    void loadWavetable (const juce::File& file);

private:
    // Declared before the synth, so they outlive the voices that read them. Shared with every other
    // copy of the plug-in, as building them takes a while and they never change.
    juce::SharedResourcePointer<WaveformTables> waveformTables;
    WavetableImporter wavetableImporter;
    // Serialises preset and project choices with file import selection outside processBlock.
    juce::CriticalSection wavetableSelectionLock;
    WavetableImporter::RequestId importToSelect = 0;
    juce::AudioProcessorValueTreeState parameters { *this, nullptr, stateTag, createParameterLayout() };
    PresetManager presets { parameters, wavetableImporter, wavetableSelectionLock, PresetManager::getDefaultUserPresetFolder() };
    std::atomic<float>* volumeDb = parameters.getRawParameterValue (volumeId);
    std::atomic<float>* velocitySensitivity = parameters.getRawParameterValue (velocitySensitivityId);
    std::atomic<float>* pitchBendRange = parameters.getRawParameterValue (pitchBendRangeId);
    std::atomic<float>* waveform = parameters.getRawParameterValue (waveformId);
    std::atomic<float>* wavetablePosition = parameters.getRawParameterValue (wavetablePositionId);
    std::atomic<float>* positionAttack = parameters.getRawParameterValue (positionAttackId);
    std::atomic<float>* positionDecay = parameters.getRawParameterValue (positionDecayId);
    std::atomic<float>* positionSustain = parameters.getRawParameterValue (positionSustainId);
    std::atomic<float>* positionRelease = parameters.getRawParameterValue (positionReleaseId);
    std::atomic<float>* positionEnvAmount = parameters.getRawParameterValue (positionEnvAmountId);
    std::atomic<float>* ampAttack = parameters.getRawParameterValue (ampAttackId);
    std::atomic<float>* ampDecay = parameters.getRawParameterValue (ampDecayId);
    std::atomic<float>* ampSustain = parameters.getRawParameterValue (ampSustainId);
    std::atomic<float>* ampRelease = parameters.getRawParameterValue (ampReleaseId);
    std::atomic<float>* filterEnabled = parameters.getRawParameterValue (filterEnabledId);
    std::atomic<float>* filterCutoff = parameters.getRawParameterValue (filterCutoffId);
    std::atomic<float>* filterResonance = parameters.getRawParameterValue (filterResonanceId);
    std::atomic<float>* filterType = parameters.getRawParameterValue (filterTypeId);
    std::atomic<float>* filterKeyTracking = parameters.getRawParameterValue (filterKeyTrackingId);
    std::atomic<float>* filterVelocity = parameters.getRawParameterValue (filterVelocityId);
    std::atomic<float>* filterAttack = parameters.getRawParameterValue (filterAttackId);
    std::atomic<float>* filterDecay = parameters.getRawParameterValue (filterDecayId);
    std::atomic<float>* filterSustain = parameters.getRawParameterValue (filterSustainId);
    std::atomic<float>* filterRelease = parameters.getRawParameterValue (filterReleaseId);
    std::atomic<float>* filterEnvAmount = parameters.getRawParameterValue (filterEnvAmountId);
    std::atomic<float>* lfoRate = parameters.getRawParameterValue (lfoRateId);
    std::atomic<float>* lfoDepth = parameters.getRawParameterValue (lfoDepthId);
    std::atomic<float>* lfoDestination = parameters.getRawParameterValue (lfoDestinationId);
    std::atomic<float>* lfoShape = parameters.getRawParameterValue (lfoShapeId);
    std::atomic<float>* modWheelLfoDepth = parameters.getRawParameterValue (modWheelLfoDepthId);
    std::atomic<float>* lfoRetrigger = parameters.getRawParameterValue (lfoRetriggerId);
    std::atomic<float>* lfoSync = parameters.getRawParameterValue (lfoSyncId);
    std::atomic<float>* lfoSyncRate = parameters.getRawParameterValue (lfoSyncRateId);

    Synth synth { { .rate = *lfoRate,
                    .depth = *lfoDepth,
                    .destination = *lfoDestination,
                    .shape = *lfoShape,
                    .modWheelDepth = *modWheelLfoDepth,
                    .retrigger = *lfoRetrigger,
                    .sync = *lfoSync,
                    .syncRate = *lfoSyncRate } };

    // The synth's voices, which it owns, for reading where the newest note has got to without taking
    // the synth's lock. Filled when the plug-in loads, and never changed.
    std::vector<SynthVoice*> voices;

    std::atomic<float> playedPosition { -1.0f }; // see getPlayedPosition
    std::atomic<double> remainingReleaseSeconds { 0.0 }; // longest release in progress after the last block

    // How big the editor's window is drawn (1 is its normal size), kept here so the window reopens at
    // the same size and the project remembers it. Not a parameter, and not saved in presets.
    std::atomic<float> editorScale { 1.0f };

    // A project from a newer version of the plug-in isn't loaded. Its bytes are kept, with what our own
    // state was when it arrived, so saving with nothing changed gives the newer version its project back.
    // Once anything changes, saving saves the settings you now have instead.
    juce::CriticalSection projectStateLock;
    juce::MemoryBlock newerProjectState;
    juce::ValueTree stateWhenNewerProjectArrived;
    juce::ChangeBroadcaster newerProjectNotice;

    struct ParameterRevision : juce::AudioProcessorListener
    {
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override;
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}

        std::atomic<std::uint64_t> value { 0 };
    } parameterRevision;

    // Smoothed linearly in gain rather than in dB, because the minimum volume is a gain of
    // exactly 0, which multiplicative (dB-style) smoothing can never reach.
    juce::SmoothedValue<float> volumeGain;

    float getVolumeGain() const;
    int getUserPresetProgram() const;
    juce::ValueTree copyProjectSettings(); // parameters and preset, apart from the table and current window size
    void publishVoiceState() noexcept;
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BoringSynthProcessor)
};

} // namespace boringsynth
