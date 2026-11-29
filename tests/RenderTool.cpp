#include "TestHelpers.h"

#include "BoringSynthProcessor.h"

#include <filesystem>
#include <limits>

// The --render tool: plays a MIDI file through the plug-in, with one of its factory presets, and
// writes what comes out to a WAV file. For reproducing what someone heard in their DAW, exactly.
// Also its tests, which check the WAV is exactly what the plug-in plays.

namespace testing
{

namespace
{

std::filesystem::path nativePath (const juce::File& file)
{
   #if JUCE_WINDOWS
    return std::filesystem::path (file.getFullPathName().toWideCharPointer());
   #else
    return std::filesystem::path (file.getFullPathName().toRawUTF8());
   #endif
}

bool isSameMidiAndWavFile (const juce::File& midi, const juce::File& wav)
{
    std::error_code error;

    if (midi != wav && ! std::filesystem::equivalent (nativePath (midi), nativePath (wav), error))
        return false;

    std::printf ("WAV output \"%s\" identifies the input MIDI file\n", wav.getFullPathName().toRawUTF8());
    return true;
}

std::optional<double> smpteSecondsPerTick (short timeFormat)
{
    if (timeFormat >= 0)
        return {};

    const auto frameCode = -(timeFormat >> 8);
    const auto ticksPerFrame = timeFormat & 0xff;

    if (ticksPerFrame == 0 || (frameCode != 24 && frameCode != 25 && frameCode != 29 && frameCode != 30))
        return {};

    const auto framesPerSecond = frameCode == 29 ? 30000.0 / 1001.0 : (double) frameCode;
    return 1.0 / (framesPerSecond * ticksPerFrame);
}

// A folder for the tests' files, deleted afterwards.
struct TemporaryFolder
{
    juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("BoringSynthRenderTests-" + juce::String (juce::Random::getSystemRandom().nextInt64()));

    TemporaryFolder() { folder.createDirectory(); }
    ~TemporaryFolder() { folder.deleteRecursively(); }
};

std::vector<float> readWav (const juce::File& file)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (file.createInputStream().release(), true));

    if (reader == nullptr)
        return {};

    juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) reader->lengthInSamples);
    reader->read (&buffer, 0, buffer.getNumSamples(), 0, true, true);
    return { buffer.getReadPointer (0), buffer.getReadPointer (0) + buffer.getNumSamples() };
}

void writeMidiFile (const juce::File& file, const juce::MidiFile& midi)
{
    juce::FileOutputStream stream (file);
    midi.writeTo (stream);
}

// Writes a MIDI file of one track, timed at 96 ticks to the quarter note, into the folder.
juce::File writeMidiFile (const juce::File& folder, const juce::MidiMessageSequence& track)
{
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote (96);
    midi.addTrack (track);
    const auto file = folder.getChildFile ("test.mid");
    writeMidiFile (file, midi);
    return file;
}

void testRenderToolPlaysTheMidiFile()
{
    // A MIDI file at 100 BPM (96 ticks to the quarter note): two notes, a sixteenth apart, then off.
    TemporaryFolder temporary;
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::tempoMetaEvent (600000), 0.0);
    track.addEvent (juce::MidiMessage::noteOn (1, 45, (juce::uint8) 100), 0.0);
    track.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 80), 24.0);
    track.addEvent (juce::MidiMessage::noteOff (1, 45), 192.0);
    track.addEvent (juce::MidiMessage::noteOff (1, 57), 192.0);
    const auto midiFile = writeMidiFile (temporary.folder, track);

    const auto wavFile = temporary.folder.getChildFile ("test.wav");
    wavFile.replaceWithText ("old output");
    const auto result = renderMidiFile (midiFile.getFullPathName().toRawUTF8(), wavFile.getFullPathName().toRawUTF8(), "Pluck Bass",
                                        juce::StringArray ("filterCutoff= +5e2 "));
    const auto rendered = readWav (wavFile);

    // The same notes played directly, at the same times: a sixteenth at 100 BPM is 0.15 s.
    constexpr double sampleRate = 44100.0;
    const auto direct = render ({ .sampleRate = sampleRate,
                                  .numSamples = (int) rendered.size(),
                                  .events = { { 0, noteOn (45, 100) }, { juce::roundToInt (0.15 * sampleRate), noteOn (57, 80) },
                                              { juce::roundToInt (1.2 * sampleRate), noteOff (45) }, { juce::roundToInt (1.2 * sampleRate), noteOff (57) } },
                                  .setUp = [] (juce::AudioProcessor& p)
                                  {
                                      dynamic_cast<boringsynth::BoringSynthProcessor&> (p).getPresetManager().loadFactoryPreset (2);
                                      setParameter (p, "filterCutoff", 500.0f);
                                  },
                                  .transport = [] (int blockStart)
                                  {
                                      juce::AudioPlayHead::PositionInfo position;
                                      position.setBpm (100.0);
                                      position.setPpqPosition (blockStart / sampleRate * 100.0 / 60.0);
                                      position.setIsPlaying (true);
                                      return position;
                                  } });

    std::printf ("      rendered %.3f s\n", rendered.size() / sampleRate);
    check (result == 0 && rendered.size() > (size_t) (1.2 * sampleRate) && rendered == direct,
           "--render plays a MIDI file through the plug-in with a preset and changes, exactly as the plug-in plays it");

    const auto missing = temporary.folder.getChildFile ("missing.wav");
    check (renderMidiFile ("no such file.mid", missing.getFullPathName().toRawUTF8(), "Init", {}) != 0
               && renderMidiFile (midiFile.getFullPathName().toRawUTF8(), missing.getFullPathName().toRawUTF8(), "No Such Preset", {}) != 0
               && renderMidiFile (midiFile.getFullPathName().toRawUTF8(), missing.getFullPathName().toRawUTF8(), "Init", juce::StringArray ("noSuchParameter=1")) != 0
               && ! missing.exists(),
           "--render refuses a missing MIDI file, an unknown preset or an unknown parameter, writing nothing");

    for (const auto* invalid : { "waveform=Saw", "filterCutoff=500Hz", "ampRelease=", "volume=NaN", "lfoRate=1e100" })
    {
        const auto description = juce::String ("--render rejects the numeric override ") + invalid;
        check (renderMidiFile (midiFile.getFullPathName().toRawUTF8(), missing.getFullPathName().toRawUTF8(), "Init", { invalid }) != 0
                   && ! missing.exists(), description.toRawUTF8());
        missing.deleteFile();
    }
}

void testRenderToolProtectsTheInput()
{
    TemporaryFolder temporary;
    juce::MidiMessageSequence track;
    track.addEvent (noteOn (69), 0.0);
    track.addEvent (noteOff (69), 96.0);
    const auto midiFile = writeMidiFile (temporary.folder, track);
    const auto path = midiFile.getFullPathName();
    const auto relative = midiFile.getRelativePathFrom (juce::File::getCurrentWorkingDirectory());
    juce::MemoryBlock original, after;
    midiFile.loadFileAsData (original);
    const auto result = renderMidiFile (path.toRawUTF8(), relative.toRawUTF8(), "Init", {});
    check (result != 0 && midiFile.loadFileAsData (after) && after == original,
           "--render rejects an output path to the input MIDI and preserves its bytes");

    // Restore the fixture if the first check failed, then try a different file name for the same file.
    midiFile.replaceWithData (original.getData(), original.getSize());
    const auto alias = temporary.folder.getChildFile ("alias.wav").getFullPathName();
    std::error_code error;
    std::filesystem::create_hard_link (nativePath (midiFile), nativePath (juce::File (alias)), error);

    if (error)
    {
        std::printf ("      hard links unavailable in the test folder (%s)\n", error.message().c_str());
        return;
    }

    juce::MemoryBlock aliasBytes;
    check (renderMidiFile (path.toRawUTF8(), alias.toRawUTF8(), "Init", {}) != 0
               && juce::File (alias).loadFileAsData (aliasBytes) && aliasBytes == original,
           "--render rejects a hard link to the input MIDI and preserves its bytes");
}

void testRenderToolWaitsForLongReleases()
{
    // One note, let go after a quarter at 100 BPM (0.6 s), with a 3 s release. The WAV carries on
    // until the release has finished: the note is still sounding 2.5 s after it was let go, and
    // silent by the end.
    TemporaryFolder temporary;
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::tempoMetaEvent (600000), 0.0);
    track.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 100), 0.0);
    track.addEvent (juce::MidiMessage::noteOff (1, 57), 96.0);
    const auto midiFile = writeMidiFile (temporary.folder, track);
    const auto wavFile = temporary.folder.getChildFile ("test.wav");
    renderMidiFile (midiFile.getFullPathName().toRawUTF8(), wavFile.getFullPathName().toRawUTF8(), "Init",
                    juce::StringArray ("ampRelease=3"));
    const auto rendered = readWav (wavFile);

    constexpr double sampleRate = 44100.0;
    auto loudestBetween = [&] (double from, double to)
    {
        float loudest = 0.0f;

        for (auto i = (size_t) (from * sampleRate); i < std::min (rendered.size(), (size_t) (to * sampleRate)); ++i)
            loudest = std::max (loudest, std::abs (rendered[i]));

        return loudest;
    };

    const auto seconds = rendered.size() / sampleRate;
    const auto lateInRelease = loudestBetween (3.0, 3.2);
    const auto atTheEnd = loudestBetween (seconds - 0.1, seconds);
    std::printf ("      rendered %.3f s; loudest 2.4 to 2.6 s after the note was let go %.4f, in the last 0.1 s %.1e\n",
                 seconds, lateInRelease, atTheEnd);
    check (seconds >= 3.6 && lateInRelease > 0.005f && atTheEnd == 0.0f,
           "--render carries on until a long release has finished");
}

void testRenderToolFollowsTempoChanges()
{
    // A file at 100 BPM for four quarters (2.4 s), then 150 BPM: one note through both, with Chopped
    // Chords, whose LFO is synced to the tempo. The WAV is what a host following the tempo map plays,
    // reporting each tempo and the song's position, worked out here by hand.
    TemporaryFolder temporary;
    const auto makeTrack = [] (double tempoChange, double noteEnd)
    {
        juce::MidiMessageSequence track;
        track.addEvent (juce::MidiMessage::tempoMetaEvent (600000), 0.0);
        track.addEvent (juce::MidiMessage::tempoMetaEvent (400000), tempoChange);
        track.addEvent (noteOn (57), 0.0);
        track.addEvent (noteOff (57), noteEnd);
        return track;
    };
    const auto midiFile = writeMidiFile (temporary.folder, makeTrack (384.0, 768.0));
    const auto wavFile = temporary.folder.getChildFile ("test.wav");
    renderMidiFile (midiFile.getFullPathName().toRawUTF8(), wavFile.getFullPathName().toRawUTF8(), "Chopped Chords", {});
    const auto rendered = readWav (wavFile);

    constexpr double sampleRate = 44100.0;
    const auto loadChoppedChords = [] (juce::AudioProcessor& p)
    {
        auto& presets = dynamic_cast<boringsynth::BoringSynthProcessor&> (p).getPresetManager();

        for (int i = 0; i < presets.getNumFactoryPresets(); ++i)
            if (presets.getFactoryPresetName (i) == "Chopped Chords")
                presets.loadFactoryPreset (i);
    };

    const auto direct = render ({ .sampleRate = sampleRate,
                                  .numSamples = (int) rendered.size(),
                                  .events = { { 0, noteOn (57, 100) }, { juce::roundToInt (4.0 * sampleRate), noteOff (57) } },
                                  .setUp = loadChoppedChords,
                                  .transport = [] (int blockStart)
                                  {
                                      const auto seconds = blockStart / sampleRate;
                                      juce::AudioPlayHead::PositionInfo position;
                                      position.setBpm (seconds < 2.4 ? 100.0 : 150.0);
                                      position.setPpqPosition (seconds < 2.4 ? seconds / 0.6 : 4.0 + (seconds - 2.4) / 0.4);
                                      position.setIsPlaying (true);
                                      return position;
                                  } });

    float largestDifference = rendered.size() == direct.size() ? 0.0f : 1.0f;

    for (size_t i = 0; i < std::min (rendered.size(), direct.size()); ++i)
        largestDifference = std::max (largestDifference, std::abs (rendered[i] - direct[i]));

    std::printf ("      rendered %.3f s; largest difference from a host following the tempo map %.1e\n",
                 rendered.size() / sampleRate, largestDifference);
    check (largestDifference < 1.0e-6f, "--render follows the MIDI file's tempo changes, as a host would");

    // The same note and tempos in absolute time, with 1000 timecode ticks per second.
    juce::MidiFile timecode;
    timecode.setSmpteTimeFormat (25, 40);
    timecode.addTrack (makeTrack (2400.0, 4000.0));
    const auto smpteFile = temporary.folder.getChildFile ("timecode.mid");
    const auto smpteWav = temporary.folder.getChildFile ("timecode.wav");
    writeMidiFile (smpteFile, timecode);
    const auto result = renderMidiFile (smpteFile.getFullPathName().toRawUTF8(), smpteWav.getFullPathName().toRawUTF8(), "Chopped Chords", {});
    const auto renderedTimecode = readWav (smpteWav);
    check (result == 0 && ! direct.empty() && renderedTimecode.size() == direct.size()
               && testing::largestDifference (renderedTimecode, direct) < 1.0e-6,
           "--render uses SMPTE for event times and reads tempo changes for the synced LFO");
}

void testDropFrameMidiKeepsNoteTiming()
{
    TemporaryFolder temporary;
    juce::MidiMessageSequence track;
    track.addEvent (noteOn (69), 3000.0);
    track.addEvent (noteOff (69), 6000.0);
    juce::MidiFile midi;
    midi.setSmpteTimeFormat (29, 100);
    midi.addTrack (track);
    const auto midiFile = temporary.folder.getChildFile ("drop-frame.mid");
    const auto wavFile = temporary.folder.getChildFile ("drop-frame.wav");
    writeMidiFile (midiFile, midi);
    const auto result = renderMidiFile (midiFile.getFullPathName().toRawUTF8(), wavFile.getFullPathName().toRawUTF8(), "Init", {});

    constexpr double sampleRate = 44100.0;
    const auto noteStart = juce::roundToInt (1.001 * sampleRate);
    const auto noteEnd = juce::roundToInt (2.002 * sampleRate);
    const auto direct = render ({ .sampleRate = sampleRate, .numSamples = noteEnd + (int) sampleRate,
                                  .events = { { noteStart, noteOn (69) }, { noteEnd, noteOff (69) } } });
    check (result == 0 && readWav (wavFile) == direct, "--render keeps note timing at the SMPTE drop-frame rate");
}

void testRenderToolReleasesAtEndOfTrack()
{
    TemporaryFolder temporary;
    juce::MidiMessageSequence notes, longerTrack;
    notes.addEvent (controller (64, 127, 2), 0.0);
    notes.addEvent (juce::MidiMessage::noteOn (2, 69, (juce::uint8) 100), 0.0);
    notes.addEvent (juce::MidiMessage::noteOn (3, 57, (juce::uint8) 100), 48.0);
    notes.addEvent (juce::MidiMessage::noteOff (2, 69), 96.0);
    notes.addEvent (juce::MidiMessage::endOfTrack(), 192.0);
    longerTrack.addEvent (juce::MidiMessage::endOfTrack(), 288.0);
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote (96);
    midi.addTrack (notes);
    midi.addTrack (longerTrack);
    const auto midiFile = temporary.folder.getChildFile ("pedal.mid");
    const auto wavFile = temporary.folder.getChildFile ("pedal.wav");
    writeMidiFile (midiFile, midi);
    const auto result = renderMidiFile (midiFile.getFullPathName().toRawUTF8(), wavFile.getFullPathName().toRawUTF8(), "Init", { "ampRelease=0.25" });

    constexpr int sampleRate = 44100;
    constexpr int end = sampleRate * 3 / 2;
    const auto direct = render ({ .sampleRate = sampleRate, .numSamples = end + sampleRate,
                                  .events = { { 0, controller (64, 127, 2) },
                                              { 0, juce::MidiMessage::noteOn (2, 69, (juce::uint8) 100) },
                                              { sampleRate / 4, juce::MidiMessage::noteOn (3, 57, (juce::uint8) 100) },
                                              { sampleRate / 2, juce::MidiMessage::noteOff (2, 69) },
                                              { end, controller (64, 0, 2) }, { end, juce::MidiMessage::noteOff (3, 57) } },
                                  .setUp = [] (juce::AudioProcessor& p) { setParameter (p, "ampRelease", 0.25f); } });
    check (result == 0 && readWav (wavFile) == direct,
           "--render holds notes until the latest end-of-track and lets their releases finish");
}

} // namespace

void runRenderToolTests()
{
    testRenderToolPlaysTheMidiFile();
    testRenderToolProtectsTheInput();
    testRenderToolWaitsForLongReleases();
    testRenderToolFollowsTempoChanges();
    testDropFrameMidiKeepsNoteTiming();
    testRenderToolReleasesAtEndOfTrack();
}

TempoMap::TempoMap (const juce::MidiFile& midi)
{
    // Tempo events define the beat grid for both tick divisions. SMPTE gives their absolute time.
    std::vector<std::pair<double, double>> tempoEvents;
    const auto ticksPerQuarter = (double) midi.getTimeFormat();
    const auto timecodeTick = smpteSecondsPerTick (midi.getTimeFormat());

    for (int track = 0; track < midi.getNumTracks(); ++track)
        for (const auto* event : *midi.getTrack (track))
            if (event->message.isTempoMetaEvent() && event->message.getMetaEventLength() == 3)
                if (const auto secondsPerQuarter = event->message.getTempoSecondsPerQuarterNote(); secondsPerQuarter > 0.0)
                    tempoEvents.emplace_back (event->message.getTimeStamp(), secondsPerQuarter);

    std::stable_sort (tempoEvents.begin(), tempoEvents.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

    for (const auto& [ticks, secondsPerQuarter] : tempoEvents)
    {
        const auto& previous = changes.back();
        const auto seconds = timecodeTick.has_value() ? ticks * *timecodeTick
                                                      : previous.seconds + (ticks / ticksPerQuarter - previous.quarterNotes) * previous.secondsPerQuarter;
        const auto quarterNotes = timecodeTick.has_value() ? previous.quarterNotes + (seconds - previous.seconds) / previous.secondsPerQuarter
                                                           : ticks / ticksPerQuarter;

        // A tempo event at the same place as the last one replaces it.
        if (seconds == previous.seconds)
            changes.back().secondsPerQuarter = secondsPerQuarter;
        else
            changes.push_back ({ seconds, quarterNotes, secondsPerQuarter });
    }
}

juce::AudioPlayHead::PositionInfo TempoMap::getPositionAt (double seconds) const
{
    // The last change at or before this time.
    auto change = changes.front();

    for (const auto& each : changes)
        if (each.seconds <= seconds)
            change = each;

    juce::AudioPlayHead::PositionInfo position;
    position.setBpm (60.0 / change.secondsPerQuarter);
    position.setPpqPosition (change.quarterNotes + (seconds - change.seconds) / change.secondsPerQuarter);
    position.setIsPlaying (true);
    return position;
}

int renderMidiFile (const char* midiPath, const char* wavPath, const char* presetName, const juce::StringArray& overrides)
{
    constexpr double sampleRate = 44100.0;

    // After the last MIDI event, for releases to finish: the plug-in's tail (its amp release), plus a
    // little, and at least a second.
    constexpr double minimumTailSeconds = 1.0;
    constexpr double extraTailSeconds = 0.25;

    const auto directory = juce::File::getCurrentWorkingDirectory();
    const auto midiFile = directory.getChildFile (midiPath);
    const auto wavFile = directory.getChildFile (wavPath);

    if (isSameMidiAndWavFile (midiFile, wavFile))
        return 1;

    juce::MidiFile midi;

    {
        juce::FileInputStream input (midiFile);

        if (! input.openedOk() || ! midi.readFrom (input))
        {
            std::printf ("couldn't read %s as a MIDI file\n", midiFile.getFullPathName().toRawUTF8());
            return 1;
        }
    }

    const auto timecodeTick = smpteSecondsPerTick (midi.getTimeFormat());

    if (midi.getTimeFormat() <= 0 && ! timecodeTick.has_value())
    {
        std::printf ("invalid MIDI timing division in %s\n", midiFile.getFullPathName().toRawUTF8());
        return 1;
    }

    // The host follows the file's tempo map (120 BPM if it has none), from the start of the song.
    const TempoMap tempoMap (midi);

    if (! timecodeTick.has_value())
        midi.convertTimestampTicksToSeconds();

    const auto timestampToSamples = [secondsPerTimecodeTick = timecodeTick.value_or (1.0)] (double timestamp)
    {
        return timestamp * secondsPerTimecodeTick * sampleRate;
    };

    std::unique_ptr<juce::AudioProcessor> probe (createPluginFilter());
    auto& presets = dynamic_cast<boringsynth::BoringSynthProcessor&> (*probe).getPresetManager();
    int presetIndex = -1;

    for (int i = 0; i < presets.getNumFactoryPresets(); ++i)
        if (presets.getFactoryPresetName (i) == presetName)
            presetIndex = i;

    if (presetIndex < 0)
    {
        std::printf ("no factory preset named \"%s\"\n", presetName);
        return 1;
    }

    // Changes to the preset, each "parameterId=value" in the parameter's own units.
    std::vector<std::pair<juce::String, float>> parameterValues;

    for (const auto& change : overrides)
    {
        const auto parameterId = change.upToFirstOccurrenceOf ("=", false, false);

        if (! change.contains ("=") || findParameter (*probe, parameterId) == nullptr)
        {
            std::printf ("\"%s\" isn't parameterId=value for a parameter the plug-in has\n", change.toRawUTF8());
            return 1;
        }

        const auto value = parseNumber<float> (change.fromFirstOccurrenceOf ("=", false, false));

        if (! value.has_value())
        {
            std::printf ("\"%s\" has an invalid numeric value\n", change.toRawUTF8());
            return 1;
        }

        parameterValues.emplace_back (parameterId, *value);
    }

    const auto setUp = [presetIndex, parameterValues] (juce::AudioProcessor& p)
    {
        dynamic_cast<boringsynth::BoringSynthProcessor&> (p).getPresetManager().loadFactoryPreset (presetIndex);

        for (const auto& [parameterId, value] : parameterValues)
            setParameter (p, parameterId, value);
    };

    setUp (*probe);
    const auto tailSeconds = std::max (minimumTailSeconds, probe->getTailLengthSeconds() + extraTailSeconds);
    const auto tailSamples = (int) (tailSeconds * sampleRate);
    const auto end = timestampToSamples (midi.getLastTimestamp());

    if (! std::isfinite (end) || end >= std::numeric_limits<int>::max() - tailSamples - RenderOptions{}.blockSize)
    {
        std::printf ("MIDI timeline is too long to render from %s\n", midiFile.getFullPathName().toRawUTF8());
        return 1;
    }

    const auto endSample = juce::roundToInt (end);
    std::vector<TimedMessage> events;

    for (int track = 0; track < midi.getNumTracks(); ++track)
        for (const auto* event : *midi.getTrack (track))
            if (! event->message.isMetaEvent())
                events.push_back ({ juce::roundToInt (timestampToSamples (event->message.getTimeStamp())), event->message });

    const auto numMidiEvents = events.size();

    // End-of-track may be later than the last note event. Release any remaining keys and sustain
    // after the file's own events. Voices already in release keep their original fade.
    for (int channel = 1; channel <= 16; ++channel)
        events.push_back ({ endSample, juce::MidiMessage::allNotesOff (channel) });

    const auto output = render ({ .sampleRate = sampleRate,
                                  .numSamples = endSample + tailSamples,
                                  .events = events,
                                  .setUp = setUp,
                                  .transport = [&tempoMap] (int blockStart) { return tempoMap.getPositionAt (blockStart / sampleRate); } });

    // Mono, as 32-bit float, so nothing is lost to rounding.
    const juce::TemporaryFile temporary (wavFile);
    juce::AudioBuffer<float> buffer (1, (int) output.size());
    buffer.copyFrom (0, 0, output.data(), (int) output.size());
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = temporary.getFile().createOutputStream();
    std::unique_ptr<juce::AudioFormatWriter> writer;

    if (stream != nullptr)
        writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (1).withBitsPerSample (32)
                                                  .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));

    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()) || ! writer->flush())
    {
        std::printf ("couldn't write %s\n", wavFile.getFullPathName().toRawUTF8());
        return 1;
    }

    writer.reset();

    if (isSameMidiAndWavFile (midiFile, wavFile))
        return 1;

    if (! temporary.overwriteTargetFileWithTemporary())
    {
        std::printf ("couldn't write %s\n", wavFile.getFullPathName().toRawUTF8());
        return 1;
    }

    const auto tempoChanges = (int) tempoMap.getChanges().size() - 1;
    std::printf ("rendered %zu MIDI events from %.2f BPM%s with \"%s\"%s%s to %s (%.3f s)\n",
                 numMidiEvents, 60.0 / tempoMap.getChanges().front().secondsPerQuarter,
                 tempoChanges > 0 ? (", with " + juce::String (tempoChanges) + (tempoChanges == 1 ? " tempo change" : " tempo changes")).toRawUTF8() : "",
                 presetName, overrides.isEmpty() ? "" : ", changed: ", overrides.joinIntoString (" ").toRawUTF8(),
                 wavFile.getFullPathName().toRawUTF8(), output.size() / sampleRate);
    return 0;
}

} // namespace testing
