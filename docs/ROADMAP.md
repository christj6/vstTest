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

Planned as steps 34a–34e, below. Each is ticked off here when its step is done.

### Wavetables and presets

- [ ] **Finish wavetable loads when the editor is closed.** Start an import on Init and close the window before its next timer tick. The table loads, but Sine stays selected on reopening. Check that a successful import selects Imported even after the original editor is gone. [Editor import completion](../src/BoringSynthEditor.cpp#L269)
- [ ] **Let the most recent preset or project choice win.** Start an import, then choose Init before the completion callback. The preset still says Init while the older request switches its waveform to Imported. Also test restoring a project with no imported table during a load. Saving that project again should preserve its choice of waveform and table. [Editor callback](../src/BoringSynthEditor.cpp#L277) · [Project table restore](../src/WavetableImporter.cpp#L253)
- [ ] **Reload a preset chosen again in the plug-in menu.** Change Volume on Init, then choose Init again. The edited volume remains because selecting the same menu item skips the change callback. Check explicit reselection for factory and user presets while preserving the host's existing handling of repeated program messages. [Preset menu](../src/BoringSynthEditor.cpp#L165)
- [ ] **Show which preset actually loaded.** If a listed preset disappears or its file cannot be read, choosing it leaves its name in the menu while the old sound plays. Restore the active preset's name and show the load error. [Preset selection](../src/BoringSynthEditor.cpp#L195)
- [ ] **Notify the DAW when the editor changes programs.** Choosing Soft Pad from Init sent a host listener 33 parameter changes and zero program-change notifications. Check that the host's displayed program follows both an editor-selected factory preset and a user preset. [Preset change](../src/PresetManager.cpp#L186)
- [ ] **Protect projects saved in a newer state format.** A test copy of a version 1 project state marked as version 2 loaded its parameters and was saved back as version 1. The preset loader already rejects that version. Check the project version before applying state and preserve newer data across a save. [Project restore](../src/BoringSynthProcessor.cpp#L198) · [Preset version check](../src/PresetManager.cpp#L155)
- [ ] **Disable Position controls for single-frame imports.** Select Imported with no file loaded, or load one 2,048-sample cycle. Position and its five envelope controls remain enabled even though none can change the sound. Check that replacing the table with a multi-frame file enables them again. [Waveform controls](../src/BoringSynthEditor.cpp#L140)

### Playback and MIDI

- [x] **Clear playing voices on a host reset.** Held notes, pedal-held notes and voice-stealing fades fall silent immediately. [Processor reset](../src/BoringSynthProcessor.cpp#L114)
- [x] **Reset sustain and pitch bend on Reset All Controllers.** CC 121 lifts sustain and centres pitch bend for current and future notes on the addressed channel. [Controller handling](../src/Synth.cpp#L167)
- [x] **Keep sustain on other MIDI channels when ending notes.** All Notes Off (CC 123) and All Sound Off (CC 120) release notes and lift sustain on the addressed channel only. [All Notes Off handling](../src/Synth.cpp#L130)
- [ ] **Apply release automation at the first sample of a block.** Hold a note on Init, change Amp Release from 5 ms to one second, then send note-off at sample 0 of the next block. It still uses 5 ms. The same note-off at sample 1 uses one second because the voice has already refreshed its envelope settings. Check both offsets for amp, filter and position releases. [Voice note-off](../src/SynthVoice.cpp#L164) · [Envelope updates](../src/SynthVoice.cpp#L226)
- [ ] **Keep an envelope's release end time on repeated pedal-up.** Set Amp Release to one second, release a key, then send sustain-pedal up halfway through its tail. The second event restarts the release from its current level and extends the note. The original release should finish on schedule. [Envelope note-off](../src/Envelope.h#L65)
- [ ] **Report the remaining tail when Amp Release is shortened.** Release a note with a two-second fade, then set Amp Release to 5 ms. The plug-in reports a 5 ms tail even while the original note is audible half a second later. A host using that report can cut off a bounce early. Check that the reported tail covers releases already in progress. [Host tail length](../src/BoringSynthProcessor.cpp#L149)
- [ ] **Make long, shallow decays reach sustain.** At 44.1 kHz, set Amp Decay to 10 seconds and Amp Sustain to 99%, then hold a note for 12 seconds. It stays at full level because each decrement rounds away. Check the endpoint of a shallow decay in the envelope shared by amp, filter and position. [Decay calculation](../src/Envelope.h#L103)
- [x] **Apply the 50 Hz synced LFO limit during playback.** At 1/32 and 600 BPM, the LFO advances at 50 Hz and uses that rate to follow the song position across block sizes. [Transport sync](../src/Synth.cpp#L183)

### Offline render and comparison tools

- [ ] **Protect the source MIDI file during rendering.** Passing the same path for MIDI input and WAV output succeeds and replaces the MIDI with WAV data. Reject paths that identify the same file before opening the output, and check that the input bytes survive. [WAV output](../tests/RenderTool.cpp#L315)
- [ ] **Reject invalid numeric arguments.** `--render` accepts `waveform=Saw` as zero and renders Sine. A mistyped `--compare` tolerance such as `typo` becomes 0 dBFS and lets a reference that differs by −12 dBFS pass. Check that both commands report the offending argument and exit with a failure. [Render overrides](../tests/RenderTool.cpp#L290) · [Compare arguments](../tests/Main.cpp#L23)
- [ ] **Release sustained notes at the end of a MIDI file.** A file that ends after note-off with the sustain pedal still down produces a WAV that cuts off at full note level. Honor the end-of-track time, release outstanding notes and let the amp release finish before ending the WAV. [Event collection and render tail](../tests/RenderTool.cpp#L265)
- [ ] **Read tempo events in timecode-based MIDI files.** Two files containing the same one-second note and 60 BPM tempo event render identically on Init. On Chopped Chords the SMPTE-timed file plays its tremolo at 120 BPM. Keep note timing in timecode and use the file's tempo for the synced LFO. [Tempo map](../tests/RenderTool.cpp#L196)

## Next

**Phase 8: Full wavetables.** Milestone: a wavetable synth.
- 33. Optional: a modulation matrix. Decide after 30b.

**Decided for this phase:** wavetables go at the end of the existing Waveform menu, with the four basic waves treated as single-frame tables, on which Position does nothing; Position gets its own envelope rather than sharing the filter's, so the two can move separately; and imported audio is embedded rather than saved as a file path.

**Phase 9: Ready to ship**

First, the open issues above, in five steps. They only change unusual cases, so the reference render should stay identical.
- 34a. Voices and MIDI: a host reset silences every voice, pedal-held and stolen-and-fading notes included; Reset All Controllers (CC 121) also lifts the sustain pedal and centres pitch bend on its channel; All Notes Off and All Sound Off (CC 123, 120) lift the pedal only on their own channel, not every channel as JUCE does; and following the song aims at the synced LFO's capped 50 Hz rate, not the uncapped one.
- 34b. Envelopes and the tail: a note-off on a block's first sample uses that block's release settings, in all three envelopes; another note-off during a release (a second pedal-up) leaves it alone, so it ends on time, as most synths do; long, shallow decays reach sustain (the level kept as a `double` if the reference render stays identical, otherwise counted through the stage); and the tail reported to the host covers releases already under way, worked out each block.
- 34c. Projects and presets: a project from a newer state version is refused rather than loaded and saved back as version 1 (first, as it's the only issue that can lose data); choosing a preset in the window tells the host its program changed; choosing the same preset again reloads it, while the host repeating its current program still does nothing; and a preset that fails to load says why, and the menu shows the one actually playing.
- 34d. Loading wavetables: the processor, not the window's timer, switches Waveform to Imported once an import finishes, so it happens with the window closed; a preset or project chosen after an import began cancels that switch, so the latest choice wins; and Position and its envelope's controls are greyed out on a one-frame imported table, coming back for a table of several frames.
- 34e. The render and compare tools: refuse to write the WAV over the MIDI file; reject numbers that can't be read (`waveform=Saw`, a tolerance of `typo`); let notes held by the pedal ring out at the end of the file; and read the tempo from timecode-based MIDI files.
- 35. Steinberg's VST3 validator; pluginval and the tests on every push (GitHub Actions); several DAWs; CPU measurement at 16 voices; installers and signed releases.

## Not planned yet

These could each be a phase of their own: a second oscillator, unison, glide and mono mode, built-in effects (chorus, delay, reverb), envelope and filter displays, a Polyphony parameter, the CLAP format, and running pluginval from CTest.
