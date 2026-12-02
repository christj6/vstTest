# BoringSynth roadmap

The plan for growing BoringSynth, one small step at a time, from a plain sine synth into a full single-oscillator synth, and then a wavetable synth. Each step leaves the plug-in working and is one commit. Before moving on: the tests pass, pluginval passes, and it's been listened to in a DAW. How things are built, and why, is in [DESIGN.md](DESIGN.md).

**Rules for every step:** nothing on the audio thread allocates, locks or touches files; a new feature at its default sounds like the plug-in did before it; and each new test is shown to fail when the code it protects is broken.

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

Along the way, the test tools also gained a reference render (`--record` / `--compare`), named render options, shared measuring helpers, a CPU benchmark (`--benchmark`), a stand-in for a host's play head (tempo, song position, playing or not), a picture of the window (`--snapshot`), and a way to play a MIDI file through the plug-in to a WAV file (`--render`).

**Fixes from a code review**, done in three passes, all done. Pass 1: `--compare` now fails on a difference (it used to report and succeed), with an optional tolerance; and choosing Init from the host after one of your own presets now loads it, through a `(User preset)` program after the factory presets. Pass 2: an LFO fade interrupted part-way by another starts from what the LFO was actually putting out, and a voice keeps four fading notes, so stealing it twice in 5 ms doesn't cut the first off. Pass 3: `--render` waits for the preset's release instead of a fixed second, and follows the MIDI file's tempo changes; and the docs and comments no longer overstate a few things (aliasing, the filter's 8-sample steps, what the reference render covers, and releases already under way). Left as they were, with reasons in DESIGN.md: the waveform crossfade interrupted by a second change, clipping at high resonance, the cutoff clamped before its modulation, and MIDI All Sound Off as a 5 ms release.

**Made plainer**, after a review for anything trying too hard to be clever: imported wavetables are freed by reference count, through a release pool, rather than after a set amount of audio; and the filter's coefficients are worked out whenever its settings change, rather than every 8 samples with special cases to keep that independent of the block size; the window scales one component holding everything, laid out once, rather than every control separately; and every table is built from lists of samples (`sampleCycle` samples a shape once), rather than three ways, one of them turning phases back into sample positions by rounding.

## Open issues from the code review

The checklist tracks individual fixes and their regression cases for steps 34a–34e below.

### Wavetables and presets

- [x] **Finish wavetable loads when the editor is closed.** The processor selects Imported after a successful file import, even if the editor has closed. [Import completion](../src/BoringSynthProcessor.cpp#L118)
- [x] **Let the most recent preset or supported project choice win.** Loading either supersedes an earlier file request and its pending waveform switch. A supported project restored without a table still saves without one. [Import cancellation](../src/WavetableImporter.cpp#L121)
- [x] **Reload a preset chosen again in the plug-in menu.** Choosing the same factory or user preset reloads its saved settings. Hosts can repeat their current program to keep the live settings. [Preset menu](../src/BoringSynthEditor.cpp#L185)
- [x] **Show which preset actually loaded.** A failed load explains the error and restores the active preset in the menu. [Preset selection](../src/BoringSynthEditor.cpp#L231)
- [x] **Notify the DAW when a preset is chosen from the menu.** Choosing a factory or user preset in the menu sends a program-change notification after it loads. [Preset selection](../src/BoringSynthEditor.cpp#L231)
- [ ] **Protect projects saved in a newer state format.** Reopened (P1). Restore a version 2 project while a wavetable import is pending. If the older request then selects Imported, the next save writes version 1 and drops the newer settings without a user edit. Cancel the request before capturing the current settings. Test restoring while the file is loading and again when the table is ready but its selection timer has yet to fire. In both cases, saving after the timer runs should preserve the original bytes. [Project restore](../src/BoringSynthProcessor.cpp#L285) · [Import completion](../src/BoringSynthProcessor.cpp#L118)
- [ ] **Update the newer-project notice as edits are made (P2).** Keep the editor open on a newer project and turn Volume. The menu still shows the newer-project notice even though saving now writes the edited settings. Check that the notice clears immediately and returns if Volume is restored to its original value. [Preset display](../src/BoringSynthEditor.cpp#L219) · [Change notifications](../src/BoringSynthEditor.cpp#L303)
- [ ] **Notify the DAW when saving a new user preset changes programs (P2).** Start on a factory preset and save it under a new name. The current program becomes `(User preset)`, but the host receives no program-change notification. Check that a host listener receives one notification after a successful save that changes the program. [Editor save](../src/BoringSynthEditor.cpp#L295) · [Program selection on save](../src/PresetManager.cpp#L142)
- [x] **Disable Position controls for single-frame imports.** Imported enables Position and its envelope controls once its table has several frames. [Waveform controls](../src/BoringSynthEditor.cpp#L336)

### Playback and MIDI

- [x] **Clear playing voices on a host reset.** Held notes, pedal-held notes and voice-stealing fades fall silent immediately. [Processor reset](../src/BoringSynthProcessor.cpp#L114)
- [x] **Reset sustain and pitch bend on Reset All Controllers.** CC 121 lifts sustain and centres pitch bend for current and future notes on the addressed channel. [Controller handling](../src/Synth.cpp#L167)
- [x] **Keep sustain on other MIDI channels when ending notes.** All Notes Off (CC 123) and All Sound Off (CC 120) release notes and lift sustain on the addressed channel only. [All Notes Off handling](../src/Synth.cpp#L130)
- [x] **Apply release automation at the first sample of a block.** Note-off at samples 0 and 1 uses the new release time for amp, filter and position. [Voice note-off](../src/SynthVoice.cpp#L164)
- [x] **Keep an envelope's release end time on repeated pedal-up.** A release in progress keeps its original slope and end time. [Envelope note-off](../src/Envelope.h#L66)
- [x] **Report the remaining tail when Amp Release is shortened.** Each block updates the longest release still sounding. The reported tail covers that release and the current Amp Release setting. [Host tail length](../src/BoringSynthProcessor.cpp#L166)
- [x] **Make long, shallow decays reach sustain.** The shared envelope counts samples through its decay so that a 10-second decay reaches 99% sustain on schedule at 44.1 kHz. [Decay calculation](../src/Envelope.h#L103)
- [x] **Apply the 50 Hz synced LFO limit at steady tempos during playback.** At 1/32 and a steady 600 BPM, the LFO advances at 50 Hz and uses that rate to follow the song position across block sizes. [Transport sync](../src/Synth.cpp#L183)
- [ ] **Keep the capped LFO in phase across tempo changes (P3).** Hold a note with full-depth 1/32 synced tremolo and Retrigger off. During continuous playback, changing from 375 to 600 BPM shifts the tremolo phase even though both tempos give 50 Hz. Compare that render with one held at 375 BPM and check that a transport seek still moves the LFO to the song position. [Song-phase calculation](../src/Synth.cpp#L199)

### Offline render and comparison tools

- [x] **Protect the source MIDI file during rendering.** The renderer rejects a WAV path that identifies the input MIDI, including file aliases, and preserves the input bytes. [WAV output](../tests/RenderTool.cpp#L27)
- [x] **Reject invalid numeric arguments.** `--render` overrides and `--compare` tolerances require complete, finite numbers. Both report the invalid argument and exit with a failure. [Render overrides](../tests/RenderTool.cpp#L460) · [Compare arguments](../tests/Main.cpp#L23)
- [x] **Release sustained notes at the end of a MIDI file.** The renderer waits through the latest end-of-track, releases remaining notes, and renders the amp release. [Event collection and render tail](../tests/RenderTool.cpp#L495)
- [x] **Read tempo events in timecode-based MIDI files.** SMPTE sets note and tempo-event timing, and the tempo events set the synced LFO's beat grid. [Tempo map](../tests/RenderTool.cpp#L353)

## Next

**Phase 8: Full wavetables.** Milestone: a wavetable synth.
- 33. Optional: a modulation matrix. Decide after 30b.

**Decided for this phase:** wavetables go at the end of the existing Waveform menu, with the four basic waves treated as single-frame tables, on which Position does nothing; Position gets its own envelope rather than sharing the filter's, so the two can move separately; and imported audio is embedded rather than saved as a file path.

**Phase 9: Ready to ship**

The four open cases above follow up on steps 34a, 34c and 34d. Fix the newer-project data loss first. The reference render should stay identical.
- 34a. Voices and MIDI: a host reset silences every voice, pedal-held and stolen-and-fading notes included; Reset All Controllers (CC 121) also lifts the sustain pedal and centres pitch bend on its channel; All Notes Off and All Sound Off (CC 123, 120) lift the pedal only on their own channel, not every channel as JUCE does; and following the song aims at the synced LFO's capped 50 Hz rate, not the uncapped one.
- 34b. Envelopes and the tail: a note-off on a block's first sample uses that block's release settings, in all three envelopes; another note-off during a release (a second pedal-up) leaves it alone, so it ends on time, as most synths do; long, shallow decays reach sustain (the level kept as a `double` if the reference render stays identical, otherwise counted through the stage); and the tail reported to the host covers releases already under way, worked out each block.
- 34c. Projects and presets: a project from a newer state version is refused rather than loaded and saved back as version 1 (first, as it's the only issue that can lose data); choosing a preset in the window tells the host its program changed; choosing the same preset again reloads it, while the host repeating its current program still does nothing; and a preset that fails to load says why, and the menu shows the one actually playing.
- 34d. Loading wavetables: the processor, not the window's timer, switches Waveform to Imported once an import finishes, so it happens with the window closed; a preset or project chosen after an import began cancels that switch, so the latest choice wins; and Position and its envelope's controls are greyed out on a one-frame imported table, coming back for a table of several frames.
- 34e. The render and compare tools: refuse to write the WAV over the MIDI file; reject numbers that can't be read (`waveform=Saw`, a tolerance of `typo`); let notes held by the pedal ring out at the end of the file; and read the tempo from timecode-based MIDI files.
- 35. Steinberg's VST3 validator; pluginval and the tests on every push (GitHub Actions); several DAWs; CPU measurement at 16 voices; installers and signed releases.

## Not planned yet

These could each be a phase of their own: a second oscillator, unison, glide and mono mode, built-in effects (chorus, delay, reverb), envelope and filter displays, a Polyphony parameter, the CLAP format, and running pluginval from CTest.
