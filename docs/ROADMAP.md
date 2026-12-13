# BoringSynth roadmap

BoringSynth should do what its controls and manual say. A player should be able to predict a sound, save it and get it back. Use the simplest implementation that meets those promises. See [what's next](#next) and [how the plug-in works](DESIGN.md).

**Rules for every step.** Keep each change to one working commit. The audio thread must never allocate or free memory, take a lock or touch files. A new feature at its default must preserve the old sound. Show that each new test fails when the code it protects is broken. Before moving on, run the tests and pluginval and listen in a DAW.

## Done

| Phase | Steps |
|-------|-------|
| 0. Groundwork | 1. Permanent tests · 2. Final identity (BoringSynth, `Jack` / `Brng`) |
| 1. Parameters | 3. Parameter system and Volume · 4. Smoothing |
| 2. Playing basics | 5. Velocity sensitivity · 6. Pitch bend and range · 7. Sustain pedal |
| 3. Oscillator | 8. Split into files, `Oscillator` class · 9. Sine read from a wave table · 10. Band-limited table levels (FFT) · 11. Waveform choice: sine, triangle, saw, square |
| 4. Amp envelope | 12. ADSR amp envelope, our own `Envelope` class, with defaults that reproduce the old 5 ms fade · 13. Stolen voices fade their old note out over 5 ms instead of clicking |
| 5. Filter | 14. Per-voice resonant low-pass filter (our own `Filter` class): an on/off switch (off by default), Cutoff and Resonance · 15. Filter type: low-pass, high-pass, band-pass, crossfading when changed · 16. Key tracking, 0–100 % around middle C · 17. A filter envelope per note, its amount in octaves · 18. Velocity → filter: softer notes darker, by up to 8 octaves |
| 6. LFO | 19. One shared, free-running LFO on pitch (vibrato): Rate and Depth, worked out once per sample for every voice · 20. LFO destination: pitch, volume (tremolo) or filter cutoff, crossfading when changed · 21a. The LFO's own shapes, each exactly within ±1 · 21b. LFO Shape: sine, triangle, saw or square, crossfading when changed, with the saw's and square's jumps as 5 ms ramps (band-limited tables were tried first and rejected; see DESIGN.md) · 22. Mod wheel → LFO depth, its amount 0–100 % on top of the knob · 23a. LFO Retrigger: every note restarts the LFO, fading over 5 ms · 23b. LFO Sync: the rate as a note length at the host's tempo. With Retrigger off, the LFO follows the song position the host reports during playback |
| 7. GUI and presets | 24. JUCE's generic editor: a row for each parameter · 25. A plain laid-out editor: JUCE's standard controls in six labelled groups, connected through parameter attachments · 26. Presets: Init and seven more built in (also the host's programs; Sub Bass added since), and your own saved as XML files, from a menu in the window · 27. Polish: the window resizes from 75 % to 200 % by scaling, its size saved with the project; the rows of groups line up; high-DPI checked (JUCE already draws it sharp). Envelope and filter displays were left out (see DESIGN.md) |
| 8. Full wavetables (so far) | 28a. `MultiFrameWaveTable`: a stack of frames, each band-limited on its own, with the four waveforms as one frame each, sounding bit-for-bit as before; LFO Shape's list separated from Waveform's · 28b. Wavetable Position, blending neighbouring frames, and the first wavetable, Sine to Saw · 29. Seven more wavetables, from formulas; one set of tables shared by every copy of the plug-in; four presets using them · 30a. Position as an LFO destination · 30b. A Position envelope for each note · 31. A picture of the waveform, following the newest note's Position · 32a. Importing wavetables from files, on a thread of their own, with a lock-free handover to the audio thread · 32b. Imported wavetables embedded in projects and presets |

**Wavetable decisions.** Wavetables follow the four basic waves in the Waveform menu. Each basic wave has one frame, so Position has no effect on it. Position has its own envelope. Projects embed imported audio so they can reopen without the original file.

Along the way, the test tools also gained a reference render (`--record` / `--compare`), named render options, shared measuring helpers, a CPU benchmark (`--benchmark`), a stand-in for a host's play head (tempo, song position, playing or not), a picture of the window (`--snapshot`), and a way to play a MIDI file through the plug-in to a WAV file (`--render`).

**Fixes from a code review**, done in three passes, all done. Pass 1: `--compare` now fails on a difference (it used to report and succeed), with an optional tolerance; and choosing Init from the host after one of your own presets now loads it, through a `(User preset)` program after the factory presets. Pass 2: an LFO fade interrupted part-way by another starts from what the LFO was actually putting out, and a voice keeps four fading notes, so stealing it twice in 5 ms doesn't cut the first off. Pass 3: `--render` waits for the preset's release instead of a fixed second, and follows the MIDI file's tempo changes; and the docs and comments no longer overstate a few things (aliasing, the filter's 8-sample steps, what the reference render covers, and releases already under way). Left as they were, with reasons in DESIGN.md: the waveform crossfade interrupted by a second change, clipping at high resonance, the cutoff clamped before its modulation, and MIDI All Sound Off using Amp Release (5 ms by default).

**Made plainer**, after a review for anything trying too hard to be clever: imported wavetables are freed by reference count, through a release pool, rather than after a set amount of audio; and the filter's coefficients are worked out whenever its settings change, rather than every 8 samples with special cases to keep that independent of the block size; the window scales one component holding everything, laid out once, rather than every control separately; and every table is built from lists of samples (`sampleCycle` samples a shape once), rather than three ways, one of them turning phases back into sample positions by rounding.

## Completed review fixes

Steps 34a–34e covered playback, envelopes, presets, wavetable loading and the offline tools. The checklist records the cases each fix covered.

### Wavetables and presets

- [x] **Finish wavetable loads when the editor is closed.** The processor selects Imported after a successful file import, even if the editor has closed. [Import completion](../src/BoringSynthProcessor.cpp#L126)
- [x] **Let the most recent preset or supported project choice win.** Loading either supersedes an earlier file request and its pending waveform switch. A supported project restored without a table still saves without one. [Import cancellation](../src/WavetableImporter.cpp#L121)
- [x] **Reload a preset chosen again in the plug-in menu.** Choosing the same factory or user preset reloads its saved settings. Hosts can repeat their current program to keep the live settings. [Preset menu](../src/BoringSynthEditor.cpp#L75)
- [x] **Show which preset actually loaded.** When the loader reports failure, the menu restores the active preset and shows the error. Step 34h covers damaged tables that the loader currently accepts. [Preset selection](../src/BoringSynthEditor.cpp#L250)
- [x] **Notify the DAW when a preset is chosen from the menu.** Choosing a factory or user preset in the menu sends a program-change notification after it loads. [Preset selection](../src/BoringSynthEditor.cpp#L250)
- [x] **Protect projects saved in a newer state format.** Opening a newer project cancels older import requests before the processor captures the current settings. A save preserves the original bytes both when the import is still running and when the switch to Imported is queued. [Project restore](../src/BoringSynthProcessor.cpp#L310)
- [x] **Update the newer-project notice as edits are made (P2).** The menu reflects edits during startup and while open, and restores the notice if the settings return to their original values. The processor tracks automation throughout the editor's lifetime. [Preset display](../src/BoringSynthEditor.cpp#L222) · [Parameter notifications](../src/BoringSynthProcessor.cpp#L253)
- [x] **Notify the DAW when saving a new user preset changes programs (P2).** A successful save from a factory preset reports the switch to `(User preset)` once. [Program selection on save](../src/PresetManager.cpp#L131)
- [x] **Disable Position controls for single-frame imports.** Imported enables Position and its envelope controls once its table has several frames. [Waveform controls](../src/BoringSynthEditor.cpp#L365)

### Playback and MIDI

- [x] **Clear playing voices on a host reset.** Held notes, pedal-held notes and voice-stealing fades fall silent immediately. [Processor reset](../src/BoringSynthProcessor.cpp#L157)
- [x] **Reset sustain and pitch bend on Reset All Controllers.** CC 121 lifts sustain and centres pitch bend for current and future notes on the addressed channel. [Controller handling](../src/Synth.cpp#L167)
- [x] **Keep sustain on other MIDI channels when ending notes.** All Notes Off (CC 123) and All Sound Off (CC 120) release notes and lift sustain on the addressed channel only. [All Notes Off handling](../src/Synth.cpp#L130)
- [x] **Apply release automation at the first sample of a block.** Note-off at samples 0 and 1 uses the new release time for amp, filter and position. [Voice note-off](../src/SynthVoice.cpp#L164)
- [x] **Keep an envelope's release end time on repeated pedal-up.** A release in progress keeps its original slope and end time. [Envelope note-off](../src/Envelope.h#L66)
- [x] **Report the remaining tail when Amp Release is shortened.** Each block updates the longest release still sounding. The reported tail covers that release and the current Amp Release setting. [Host tail length](../src/BoringSynthProcessor.cpp#L208)
- [x] **Make long, shallow decays reach sustain.** The shared envelope counts samples through its decay so that a 10-second decay reaches 99% sustain on schedule at 44.1 kHz. [Decay calculation](../src/Envelope.h#L103)
- [x] **Apply the 50 Hz synced LFO limit at steady tempos during playback.** At 1/32 and a steady 600 BPM, the LFO advances at 50 Hz and uses that rate to follow the song position across block sizes. [Transport sync](../src/Synth.cpp#L211)
- [x] **Keep the capped LFO in phase across tempo changes (P3).** At 1/32, a step or ramp from 375 to 600 BPM keeps the 50 Hz tremolo in phase, even when the tempo changes inside a block. A transport seek still fades to the new song position. [Transport sync](../src/Synth.cpp#L183)

### Offline render and comparison tools

- [x] **Protect the source MIDI file during rendering.** The renderer rejects a WAV path that identifies the input MIDI, including file aliases, and preserves the input bytes. [WAV output](../tests/RenderTool.cpp#L27)
- [x] **Reject invalid numeric arguments.** `--render` overrides and `--compare` tolerances require complete, finite numbers. Both report the invalid argument and exit with a failure. [Render overrides](../tests/RenderTool.cpp#L464) · [Compare arguments](../tests/Main.cpp#L23)
- [x] **Release sustained notes at the end of a MIDI file.** The renderer waits through the latest end-of-track, releases remaining notes, and renders the amp release. [Event collection and render tail](../tests/RenderTool.cpp#L495)
- [x] **Read tempo events in timecode-based MIDI files.** SMPTE sets note and tempo-event timing, and the tempo events set the synced LFO's beat grid. [Tempo map](../tests/RenderTool.cpp#L353)

## Next

**Phase 9. Make the existing controls predictable before adding more routing.** Start with playback, imports and preset recall. Each unchecked item below is a separate change or decision. The cases come from the review of `cc2a17f`, where the existing Release tests passed.

Keep the [reference render](../README.md#checking-that-a-change-doesnt-alter-the-sound) identical for changes that should preserve the sound. Where a fix deliberately changes it, measure the difference and explain it in [DESIGN.md](DESIGN.md). Add a regression test for the case that exposed each bug.

### 34f. Playback and MIDI

- [x] **Finish filter bypass when the mix reaches zero.** At 48 kHz, hold A4 with a 440 Hz low-pass and 100% resonance. Switch the filter off at sample 2,048 and on at 2,560. Compare 32- and 512-sample blocks, then repeat the 512-sample render with an ignored CC 7 at 2,528. All three renders should match sample for sample. [Filter switching](../src/SynthVoice.cpp#L331)
- [x] **Skip the fade-out of a voice stolen before its first sample.** Import one cosine cycle, set Attack to zero and start MIDI notes 50–65 together. Repeat with note 66 at the same instant. Both renders should start at zero. The 17-note case currently starts at +0.1. [Voice stealing](../src/SynthVoice.cpp#L197)
- [ ] **Check for heap use inside the audio callback.** Source review found that JUCE clears and refills the voice-stealing array and copies long SysEx messages before ignoring them. Count allocations and frees on the first steal, repeated steals and long SysEx. Bring both counts to zero while preserving which voice gets stolen. [Audio callback](../src/BoringSynthProcessor.cpp#L175)

### 34g. Wavetable import

- [x] **Remove DC before matching the level.** Sum in double precision. A frame of 2,048 copies of `0.1f` currently becomes a constant −0.707. It should be silent. Also check a quiet sine on a large offset. [Frame processing](../src/WavetableImporter.cpp#L55)
- [ ] **Filter long single cycles before downsampling.** A 5,120-sample cycle containing only harmonic 2,047 currently gains a strong fundamental. Check that conversion to 2,048 samples removes that harmonic without adding a low tone. [Resampling](../src/WavetableImporter.cpp#L38)
- [x] **Handle a failed audio read.** Check the decoder's return value. Simulate a failure after the file opens and verify that the error is shown and the previous table and Waveform stay selected. [File reading](../src/WavetableImporter.cpp#L22)

### 34h. Presets

- [ ] **Validate a user preset before changing the sound.** Truncate the embedded table in a saved preset. With Soft Pad playing and a different table loaded, try to load the damaged preset. Report failure and keep the current name, parameters and table. Keep partial recovery for damaged projects. [Preset loading](../src/PresetManager.cpp#L183) · [Table recovery](../src/WavetableImporter.cpp#L332)
- [ ] **Make new presets recall the sound they saved.** Save Imported with no table, load a cosine and recall the preset. It should play the original sine. Decide how to mark an explicitly empty table and avoid embedding unrelated imports when saving Init. Preserve the [existing rule for older presets](DESIGN.md#decisions-and-why). [Preset saving](../src/PresetManager.cpp#L175)
- [x] **Keep project details out of preset XML.** Reopen a project, choose Init and save a new user preset. Check that `editorScale`, `presetName` and `factoryPreset` stay in the project only. [Project restore](../src/BoringSynthProcessor.cpp#L347)

### 34i. Envelopes and LFO

- [x] **Count attack and release samples as decay already does.** At 96 kHz a 10-second attack or full-level release takes 972,847 samples. It should take 960,000. Check 44.1, 48, 96 and 192 kHz, including release from partway through attack. Report the remaining release directly from the count. [Envelope](../src/Envelope.h#L78) · [Tail estimate](../src/Envelope.h#L147)
- [x] **Restart the LFO from zero after silence.** With Retrigger on, a 1 Hz sine LFO and 100% pitch depth, compare isolated A4s after 250 and 750 ms of silence. The notes should match from their first sample. Keep the 5 ms fade when other notes are sounding. [Retrigger](../src/Synth.cpp#L119)
- [x] **Keep saw and square edges smooth when Rate changes.** At 48 kHz, change a square LFO from 1 to 20 Hz after 144 samples. It currently jumps from +1 to +0.06 in one sample. Check that the 5 ms ramp limits the step through a rate change. [LFO shape](../src/Lfo.h#L62)

### 34j. Controls and waveforms

- [x] **Show enough digits for Position.** On a 256-frame table starting with a sine and its inverse, 0%, 0.196078% and 0.392157% all display as 0%. Give the sine, silence and inverted sine distinct readouts without changing the automation range. [Position text](../src/Parameters.cpp#L258)
- [x] **Make typed values predictable.** Explain that bare envelope times mean seconds. Check that `250` reaches the 10 s limit and that `250 ms` and `0.25 s` give the same quarter-second release. Invalid input should leave the last value alone. A typo currently sets Release to 5 ms or Volume to 0 dB. [Time entry](../src/Parameters.cpp#L20) · [Volume entry](../src/Parameters.cpp#L65)
- [ ] **Check all eight Harmonics stops.** The 31 intervals miss all six inner pure harmonics. Measure the spectrum at each seventh of the knob's travel at the richest level. Decide whether to use 36 frames for 35 intervals or describe the existing blend accurately. [Harmonics](../src/WavetableLibrary.cpp#L139) · [Endpoint test](../tests/OscillatorTests.cpp#L799)

### 34k. Decisions and documentation

- [ ] **Explain what the waveform picture shows.** It draws the source cycle. At 44.1 kHz and 75% Position, Harmonics goes nearly silent from MIDI 100 to 101. Harmonics 6 and 7 still fit below Nyquist, but the selected level keeps only four. [Level selection](../src/BandLimitedWaveTable.cpp#L60) · [Preview](../src/WavetableDisplay.cpp#L105)
- [ ] **Describe clipping beside Volume.** At 0 dB with the filter off, eight aligned sines peak at 0.8. Eight middle-C saws on separate channels can clip inside the plug-in. Narrow the [eight-note guarantee](DESIGN.md#behaviour-the-tests-protect) and explain the [output guard](../src/BoringSynthProcessor.cpp#L24).
- [ ] **Settle what All Sound Off means.** CC 120 and CC 123 both use Amp Release. Test with a two-second release and decide whether CC 120 should silence notes immediately. Document both messages in the MIDI overview. [Controller handling](../src/Synth.cpp#L130)
- [ ] **Explain both cutoff limits.** With 40 Hz cutoff, 100% tracking and a note two octaves below middle C, 10 Hz becomes 20 Hz before the envelope raises it two octaves to 80 Hz. Limiting only the final sum would give 40 Hz. Preserve existing sounds and show the example in the manual. [Cutoff limits](DESIGN.md#known-limitations)
- [ ] **Explain sync at the 50 Hz limit.** Check the [phase equation](MATH.md#sync) against tempo ramps and seeks at 1/32 above 375 BPM. Decide whether to retain seek tracking or free-run at 50 Hz until beat sync resumes. Record the effect on playback and export before changing the [transport logic](../src/Synth.cpp#L183).

### 34l. Found by the December audit and fixed with 34f–34j

- [x] **Turning Attack down to 0 mid-attack no longer jumps.** A note a tenth of the way up went to full level in one sample. It now finishes rising at the 5 ms slope. [Envelope](../src/Envelope.h)
- [x] **A second waveform change within 10 ms fades from the blend being heard.** [Oscillator](../src/Oscillator.h)
- [x] **Brightness follows pitch smoothly.** Each note blends its band-limited level with the next darker one instead of stepping an octave at a time. [Level blend](../src/BandLimitedWaveTable.cpp)
- [x] **A waveform crossfade keeps counting while the oscillator is silent above Nyquist.** [Oscillator](../src/Oscillator.h)
- [x] **Restoring a state no longer notifies the host when it tidies an on/off value.** [Project restore](../src/BoringSynthProcessor.cpp)
- [x] **A 100 ms release takes exactly 4,800 samples at 48 kHz**, not 4,801.

### 35. Release checks

Run Steinberg's VST3 validator. Run pluginval and the tests on every push with GitHub Actions. Check several DAWs, measure CPU use with 16 voices, and prepare installers and signed releases.

## Optional

**33. Modulation matrix.** Revisit after the predictability fixes. First identify a sound the existing envelopes and shared LFO cannot make.

## Not planned yet

These could each be a phase of their own: a second oscillator, unison, glide and mono mode, built-in effects (chorus, delay, reverb), envelope and filter displays, a Polyphony parameter, the CLAP format, and running pluginval from CTest.
