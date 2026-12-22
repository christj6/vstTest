#include "Parameters.h"

#include "Lfo.h"
#include "Waveforms.h"

#include <cmath>
#include <initializer_list>
#include <limits>
#include <optional>
#include <utility>

namespace boringsynth
{

namespace
{

// Times under a second show in milliseconds ("5 ms"), longer ones in seconds ("1.50 s").
juce::String secondsToText (float seconds, int)
{
    return seconds < 1.0f ? juce::String (juce::roundToInt (seconds * 1000.0f)) + " ms"
                          : juce::String (seconds, 2) + " s";
}

// A unit typed after a number, and what the number is multiplied by to give the parameter's value. A
// suffix of "" accepts a number on its own.
struct Unit
{
    const char* suffix;
    float scale;
};

using Parser = std::optional<float> (*) (const juce::String&);

// Reads a number followed by one of the units, ignoring case and spaces around the unit. Anything else,
// including an empty box, a misplaced character or a number with no digits, gives nothing.
std::optional<float> parseNumber (const juce::String& text, std::initializer_list<Unit> units)
{
    const auto trimmed = text.trim();
    auto* start = trimmed.toRawUTF8();
    auto* end = start;

    if (*end == '+' || *end == '-')
        ++end;

    auto digits = 0;

    for (; *end >= '0' && *end <= '9'; ++end)
        ++digits;

    if (*end == '.')
        for (++end; *end >= '0' && *end <= '9'; ++end)
            ++digits;

    if (digits == 0)
        return std::nullopt;

    const auto number = juce::String (start, (size_t) (end - start)).getDoubleValue();
    const auto unit = juce::String::fromUTF8 (end).trim();

    // Check the number and its conversion to the parameter's units before narrowing to float.
    constexpr auto limit = (double) std::numeric_limits<float>::max();

    if (std::abs (number) > limit)
        return std::nullopt;

    for (const auto& candidate : units)
        if (unit.equalsIgnoreCase (candidate.suffix))
            if (const auto value = number * (double) candidate.scale; std::abs (value) <= limit)
                return (float) value;

    return std::nullopt;
}

// A parameter whose typed values must parse completely. Text that doesn't leaves the value where it
// was, rather than JUCE's usual reading of it as 0.
template <typename Base>
class TypedParameter  : public Base
{
public:
    template <typename... Args>
    explicit TypedParameter (Parser textParser, Args&&... args)
        : Base (std::forward<Args> (args)...), parse (textParser)
    {
    }

    float getValueForText (const juce::String& text) const override
    {
        if (const auto parsed = parse (text))
            return this->convertTo0to1 (*parsed);

        return static_cast<const juce::AudioProcessorParameter&> (*this).getValue();
    }

private:
    Parser parse;
};

using FloatParameter = TypedParameter<juce::AudioParameterFloat>;
using IntParameter = TypedParameter<juce::AudioParameterInt>;

// "250 ms" and "0.25 s" mean the same. A number on its own means milliseconds, as most times show.
std::optional<float> textToSeconds (const juce::String& text)
{
    return parseNumber (text, { { "", 0.001f }, { "ms", 0.001f }, { "s", 1.0f } });
}

// "440", "440 Hz", "1.2k" and "1.2 kHz".
std::optional<float> textToHertz (const juce::String& text)
{
    return parseNumber (text, { { "", 1.0f }, { "hz", 1.0f }, { "k", 1000.0f }, { "khz", 1000.0f } });
}

std::optional<float> textToPercent (const juce::String& text)
{
    return parseNumber (text, { { "", 1.0f }, { "%", 1.0f } });
}

std::optional<float> textToOctaves (const juce::String& text)
{
    return parseNumber (text, { { "", 1.0f }, { "oct", 1.0f } });
}

// "-inf" is the bottom of the range.
std::optional<float> textToVolume (const juce::String& text)
{
    auto value = text.trim();

    if (value.endsWithIgnoreCase ("db"))
        value = value.dropLastCharacters (2).trimEnd();

    if (value.equalsIgnoreCase ("-inf"))
        return minVolumeDb;

    return parseNumber (value, { { "", 1.0f } });
}

std::optional<float> textToSemitones (const juce::String& text)
{
    // AudioParameterInt clamps to the legal range before rounding to a whole semitone.
    return parseNumber (text, { { "", 1.0f }, { "st", 1.0f }, { "semitones", 1.0f } });
}

std::unique_ptr<juce::AudioParameterFloat> makeTimeParameter (const char* id, const char* name,
                                                              float minimumSeconds, float defaultSeconds)
{
    juce::NormalisableRange<float> range (minimumSeconds, maxEnvelopeSeconds);
    range.setSkewForCentre (envelopeKnobCentreSeconds);

    return std::make_unique<FloatParameter> (textToSeconds,
                                             juce::ParameterID { id, 1 },
                                             name,
                                             range,
                                             defaultSeconds,
                                             juce::AudioParameterFloatAttributes().withStringFromValueFunction (secondsToText));
}

// Frequencies under 1 kHz show in hertz ("440 Hz"), higher ones in kilohertz ("1.20 kHz").
juce::String hertzToText (float hertz, int)
{
    return hertz < 1000.0f ? juce::String (juce::roundToInt (hertz)) + " Hz"
                           : juce::String (hertz / 1000.0f, 2) + " kHz";
}

} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    auto volumeToText = [] (float value, int)
    {
        return value <= minVolumeDb ? juce::String ("-inf") : juce::String (value, 1);
    };

    auto percentToText = [] (float value, int) { return juce::String (juce::roundToInt (value)); };

    // A tenth of a percent, so neighbouring frames of even a 256-frame table read differently.
    auto positionToText = [] (float value, int) { return juce::String (value, 1); };

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<FloatParameter> (textToVolume,
                                                  juce::ParameterID { volumeId, 1 },
                                                  "Volume",
                                                  juce::NormalisableRange<float> (minVolumeDb, maxVolumeDb, 0.1f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("dB")
                                                      .withStringFromValueFunction (volumeToText)));

    // Defaults to 0 %, which ignores velocity: the plug-in's behaviour before this existed.
    layout.add (std::make_unique<FloatParameter> (textToPercent,
                                                  juce::ParameterID { velocitySensitivityId, 1 },
                                                  "Velocity Sensitivity",
                                                  juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("%")
                                                      .withStringFromValueFunction (percentToText)));

    // 0 ignores the pitch wheel.
    layout.add (std::make_unique<IntParameter> (textToSemitones,
                                                juce::ParameterID { pitchBendRangeId, 1 },
                                                "Pitch Bend Range",
                                                0,
                                                maxPitchBendRange,
                                                defaultPitchBendRange,
                                                juce::AudioParameterIntAttributes().withLabel ("semitones")));

    // Sine, the plug-in's only waveform before this existed. The choices are saved by position, so
    // waveformNames' order is permanent.
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { waveformId, 1 },
                                                              "Waveform",
                                                              waveformNames,
                                                              sineWaveform));

    // The defaults reproduce the plug-in before the envelope existed: full level at once, held
    // while the key is down, and a 5 ms fade on release. Decay only matters once Sustain is lowered.
    layout.add (makeTimeParameter (ampAttackId, "Amp Attack", 0.0f, 0.0f));
    layout.add (makeTimeParameter (ampDecayId, "Amp Decay", minDecaySeconds, 0.2f));
    layout.add (std::make_unique<FloatParameter> (textToPercent,
                                                  juce::ParameterID { ampSustainId, 1 },
                                                  "Amp Sustain",
                                                  juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f),
                                                  100.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("%")
                                                      .withStringFromValueFunction (percentToText)));
    layout.add (makeTimeParameter (ampReleaseId, "Amp Release", minReleaseSeconds, minReleaseSeconds));

    // Off by default, so the plug-in sounds exactly as it did before the filter existed. When it's
    // switched on, the cutoff starts fully open and the resonance flat, so nothing changes until
    // they're moved.
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { filterEnabledId, 1 }, "Filter", false));

    juce::NormalisableRange<float> cutoffRange (minCutoffHz, maxCutoffHz);
    cutoffRange.setSkewForCentre (cutoffKnobCentreHz);

    layout.add (std::make_unique<FloatParameter> (textToHertz,
                                                  juce::ParameterID { filterCutoffId, 1 },
                                                  "Filter Cutoff",
                                                  cutoffRange,
                                                  maxCutoffHz,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withStringFromValueFunction (hertzToText)));

    layout.add (std::make_unique<FloatParameter> (textToPercent,
                                                  juce::ParameterID { filterResonanceId, 1 },
                                                  "Filter Resonance",
                                                  juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("%")
                                                      .withStringFromValueFunction (percentToText)));

    // Low-pass, the only type before this existed. The choices are saved by position, so
    // filterTypeNames' order is permanent.
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { filterTypeId, 1 },
                                                              "Filter Type",
                                                              filterTypeNames,
                                                              lowPassType));

    // How far the cutoff follows the note played: 0 % keeps it where the knob says for every note
    // (the behaviour before this existed); 100 % moves it an octave for every octave played.
    layout.add (std::make_unique<FloatParameter> (textToPercent,
                                                  juce::ParameterID { filterKeyTrackingId, 1 },
                                                  "Filter Key Tracking",
                                                  juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("%")
                                                      .withStringFromValueFunction (percentToText)));

    // The filter envelope's shape defaults to a classic "pluck": bright at the start of each note,
    // closing over 300 ms. It only matters once the amount is turned up, which defaults to 0: no
    // effect, the behaviour before this existed.
    layout.add (makeTimeParameter (filterAttackId, "Filter Attack", 0.0f, 0.0f));
    layout.add (makeTimeParameter (filterDecayId, "Filter Decay", minDecaySeconds, 0.3f));
    layout.add (std::make_unique<FloatParameter> (textToPercent,
                                                  juce::ParameterID { filterSustainId, 1 },
                                                  "Filter Sustain",
                                                  juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("%")
                                                      .withStringFromValueFunction (percentToText)));
    layout.add (makeTimeParameter (filterReleaseId, "Filter Release", minReleaseSeconds, 0.3f));

    // In octaves: how far the cutoff moves when the envelope is at its peak. Negative amounts move it
    // down instead.
    auto octavesToText = [] (float octaves, int)
    {
        return (octaves > 0.0f ? "+" : "") + juce::String (octaves, 2) + " oct";
    };

    layout.add (std::make_unique<FloatParameter> (textToOctaves,
                                                  juce::ParameterID { filterEnvAmountId, 1 },
                                                  "Filter Env Amount",
                                                  juce::NormalisableRange<float> (-maxFilterEnvOctaves, maxFilterEnvOctaves, 0.01f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withStringFromValueFunction (octavesToText)));

    // In octaves: how far the cutoff of the softest notes is lowered. The hardest notes always get
    // the cutoff the knob sets, as with Velocity Sensitivity and level. Defaults to 0, which ignores
    // velocity: the behaviour before this existed.
    auto velocityOctavesToText = [] (float octaves, int) { return juce::String (octaves, 2) + " oct"; };

    layout.add (std::make_unique<FloatParameter> (textToOctaves,
                                                  juce::ParameterID { filterVelocityId, 1 },
                                                  "Filter Velocity",
                                                  juce::NormalisableRange<float> (0.0f, maxFilterVelocityOctaves, 0.01f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withStringFromValueFunction (velocityOctavesToText)));

    juce::NormalisableRange<float> lfoRateRange (minLfoRateHz, maxLfoRateHz);
    lfoRateRange.setSkewForCentre (lfoRateKnobCentreHz);

    layout.add (std::make_unique<FloatParameter> (textToHertz,
                                                  juce::ParameterID { lfoRateId, 1 },
                                                  "LFO Rate",
                                                  lfoRateRange,
                                                  defaultLfoRateHz,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withStringFromValueFunction ([] (float hertz, int) { return juce::String (hertz, 2) + " Hz"; })));

    // Defaults to 0 %, no effect: the behaviour before the LFO existed.
    layout.add (std::make_unique<FloatParameter> (textToPercent,
                                                  juce::ParameterID { lfoDepthId, 1 },
                                                  "LFO Depth",
                                                  juce::NormalisableRange<float> (0.0f, 100.0f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("%")
                                                      .withStringFromValueFunction (percentToText)));

    // Pitch, the LFO's only destination before this existed. The choices are saved by position, so
    // lfoDestinationNames' order is permanent.
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { lfoDestinationId, 1 },
                                                              "LFO Destination",
                                                              lfoDestinationNames,
                                                              pitchDestination));

    // lfoShapeNames' order is permanent. Sine, the LFO's only shape before this existed.
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { lfoShapeId, 1 },
                                                              "LFO Shape",
                                                              lfoShapeNames,
                                                              sineLfoShape));

    // With the mod wheel fully up, this much is added to LFO Depth. Defaults to 0 %, which ignores the
    // wheel: the behaviour before this existed.
    layout.add (std::make_unique<FloatParameter> (textToPercent,
                                                  juce::ParameterID { modWheelLfoDepthId, 1 },
                                                  "Mod Wheel LFO Depth",
                                                  juce::NormalisableRange<float> (0.0f, 100.0f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("%")
                                                      .withStringFromValueFunction (percentToText)));

    // Off by default: the LFO runs freely, as it did before this existed.
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { lfoRetriggerId, 1 }, "LFO Retrigger", false));

    // Off by default: the rate is LFO Rate, in Hz, as it was before this existed. On, the rate is LFO
    // Sync Rate, a note length at the host's tempo, and LFO Rate is ignored. The lengths are saved by
    // position, so lfoSyncRateNames' order is permanent.
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { lfoSyncId, 1 }, "LFO Sync", false));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { lfoSyncRateId, 1 },
                                                              "LFO Sync Rate",
                                                              lfoSyncRateNames,
                                                              defaultLfoSyncRate));

    // Defaults to 0 %, the first frame: Sine to Saw's is a sine. It does nothing to a waveform of one
    // frame, so older projects sound as they did.
    layout.add (std::make_unique<FloatParameter> (textToPercent,
                                                  juce::ParameterID { wavetablePositionId, 1 },
                                                  "Wavetable Position",
                                                  juce::NormalisableRange<float> (0.0f, 100.0f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("%")
                                                      .withStringFromValueFunction (positionToText)));

    // The Position envelope's shape defaults to the same "pluck" as the filter's: from the amount away
    // from the knob, back to it over 300 ms. It only matters once the amount is turned up, which
    // defaults to 0: no effect, the behaviour before this existed.
    layout.add (makeTimeParameter (positionAttackId, "Position Attack", 0.0f, 0.0f));
    layout.add (makeTimeParameter (positionDecayId, "Position Decay", minDecaySeconds, 0.3f));
    layout.add (std::make_unique<FloatParameter> (textToPercent,
                                                  juce::ParameterID { positionSustainId, 1 },
                                                  "Position Sustain",
                                                  juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("%")
                                                      .withStringFromValueFunction (percentToText)));
    layout.add (makeTimeParameter (positionReleaseId, "Position Release", minReleaseSeconds, 0.3f));

    // How far Position moves when the envelope is at its peak, as a share of the whole table. Negative
    // amounts move it down instead.
    layout.add (std::make_unique<FloatParameter> (textToPercent,
                                                  juce::ParameterID { positionEnvAmountId, 1 },
                                                  "Position Env Amount",
                                                  juce::NormalisableRange<float> (-100.0f, 100.0f),
                                                  0.0f,
                                                  juce::AudioParameterFloatAttributes()
                                                      .withLabel ("%")
                                                      .withStringFromValueFunction ([] (float percent, int)
                                                      {
                                                          return (percent > 0.0f ? "+" : "") + juce::String (juce::roundToInt (percent));
                                                                 })));

    return layout;
}

} // namespace boringsynth
