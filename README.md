# BoringSynth

BoringSynth is a VST3 instrument with one oscillator per voice and up to 16 voices. Start with **Init** and play a key. You get a sine wave at the note's pitch, with instant attack and about 5 ms of release. The filter is off, the LFO depth is zero and velocity has no effect. The output is mono, with the same signal on both channels in stereo.

[Build](#how-to-build-the-plug-in) · [Install](#how-to-install-the-plug-in) · [Controls](#controls) · [Import a wavetable](#importing-a-wavetable) · [Presets](#presets) · [Tests](#running-the-tests)

![The BoringSynth window: a preset menu and Save button along the top, then Global, Oscillator, Amp Envelope, Position Envelope, Filter Envelope, Filter and LFO groups of knobs, menus and tick boxes](docs/editor.png)

## Controls

The window shows all 33 parameters. Your DAW can automate them and save them with the project. Drag the bottom-right corner to resize the window from 75% to 200%. The project stores the size for the next time you open the window.

Drag a knob vertically or horizontally, double-click to reset it, or click its value to type. **A time without a unit now means milliseconds**, so `250`, `250 ms` and `0.25 s` all mean a quarter of a second. Frequencies default to Hz. For a 1,200 Hz cutoff you can type `1200`, `1.2k` or `1.2 kHz`. For Volume, `-6` and `-6 dB` set the same gain. Type `-inf` to mute. Percentages accept `25` or `25 %`. An invalid entry leaves the setting alone. This change to typed times has no effect on saved settings or automation.

### Global and MIDI

- **Volume** defaults to 0 dB. It goes up to +6 dB. The bottom setting (−60 dB internally) displays `-inf` and mutes the output. Gain changes glide over 20 ms.
- **Velocity** in Global (Velocity Sensitivity in the DAW) sets how strongly the velocity at note-on affects that note's gain. At 0% (default), every strike gets the same gain. At 100%, gain is `(velocity / 127)²`, so velocity 64 is about 12 dB quieter than 127. Changing sensitivity affects new notes. Filter Velocity works independently.
- **Bend Range** (Pitch Bend Range in the DAW) sets the wheel's travel in each direction, from 0 to 24 semitones (default 2). A new note starts at the current bend. Changes glide over 10 ms. At or above half the sample rate the oscillator goes silent, though the filter can still ring.

**If a chord or filter sweep distorts, lower Volume in BoringSynth.** Each full-strength sine peaks at 0.1 before Volume. Eight aligned sines reach 0.8, but eight saws can already clip at 0 dB. The plug-in hard-clips the sum after Volume to the range −1 to +1. Turning down the DAW fader afterwards leaves that distortion in the sound.

When all 16 voices are busy, a new note takes over an earlier voice. The old note normally fades out over 5 ms. If you play 17 notes at the same instant, the 17th replaces one of the earlier notes before it plays a sample, so there's nothing to fade out. Notes in release can still occupy voices.

| MIDI input | What happens |
|---|---|
| Pitch wheel and sustain pedal (CC 64) | Each channel has its own bend and sustain. The pedal holds released keys until you lift it. |
| Mod wheel (CC 1) | The last move on any channel sets one shared wheel value. Set **Mod Wheel** in the LFO section above zero to hear it. |
| Reset All Controllers (CC 121) | Lifts sustain and centres pitch bend on that channel. Also resets the shared mod wheel. |
| All Sound Off (CC 120) and All Notes Off (CC 123) | Both lift sustain and release notes on that channel using Amp Release. A long release can keep playing for seconds. |

Other controllers, including sostenuto and soft pedal, have no assigned action. A host reset silences voices and their fades immediately.

### Oscillator

**Waveform** selects Sine (default), Triangle, Saw, Square, one of eight built-in wavetables or [Imported](#importing-a-wavetable). The built-in cycles are matched for average power. They can have different peaks and perceived loudness. Changing Waveform crossfades over 10 ms. Changing it again during the fade starts from the current blend. The synth can fade out four distinct waveforms at once. If a fifth joins the blend, it drops the smallest share and rescales the others, which can cause a jump.

A wavetable holds a series of cycles called frames. **Position** (Wavetable Position in the DAW) runs from the first frame at 0% (default) to the last at 100%, blending neighbouring frames. A new note starts at the current setting. Held notes follow changes over 20 ms. Position and its envelope are enabled only for tables with more than one frame.

| Wavetable | What changes as Position rises |
|---|---|
| Sine to Saw | A sine gradually turns into a saw. |
| Pulse Width | A square narrows into shorter positive and negative pulses. |
| Hard Sync | A sine fits more cycles into the same period, up to eight, restarting each period. |
| FM Sweep | A sine gains a brighter, more metallic tone as the amount of frequency modulation in the stored wave increases. |
| FM Hollow | A similar sweep using only odd harmonics. |
| Wavefold | A nearly pure sine folds back on itself more and more. |
| Formant | A group of strong harmonics moves up from the fundamental, giving a vowel-like sound. |
| Harmonics | The sound moves from the fundamental to the eighth harmonic. The ends are pure. At intermediate positions up to three neighbouring harmonics can overlap. |

**The picture shows one source cycle.** It uses the most detailed version of the table, scaled to the largest peak across its frames, before pitch-dependent filtering, the note's filter or volume changes. The marker follows the newest active note's Position, including its envelope and LFO, or the knob when idle. The display refreshes up to 30 times a second.

To reduce aliasing, higher notes use versions of the waveform with fewer harmonics. The oscillator blends neighbouring versions as pitch rises, fading out the top harmonics before they reach half the sample rate. In exchange, a note leaves out some harmonics that would still fit, and plays its highest remaining ones more softly. At 48 kHz, a saw on A4 keeps 32 harmonics and plays the 17th to 32nd at 70%. Wavetables built from high harmonics, such as Harmonics near 75% Position, fade out gradually towards the top of the keyboard.

### Envelopes

Every note starts three independent envelopes. Attack rises to full level, decay falls to the sustain level, and release falls from the current level to zero when you let go of the key or lift the pedal. The stages are straight lines. Only the **Amp Envelope** determines how long the note lasts.

| Control | Range | Amp default | Position and Filter defaults |
|---|---|---|---|
| Attack | 0–10 s | 0 ms | 0 ms |
| Decay | 5 ms–10 s | 200 ms | 300 ms |
| Sustain | 0–100% | 100% | 0% |
| Release | 5 ms–10 s | 5 ms | 300 ms |

The time knobs reach half a second at their midpoint. Changes apply to sounding notes, but a release already in progress keeps its original slope. While holding at sustain, a full-range change takes about 20 ms and smaller moves take less time. The synth rounds nonzero attack, decay and release times to the nearest sample, with a minimum of one sample. A note that starts with Attack at 0 starts at full level. If you turn Attack down to 0 while a note is still rising, it finishes rising within 5 ms instead of jumping.

- **Amount** in Position Envelope (Position Env Amount) runs from −100% to +100% of the table, default 0%. The envelope and LFO add to the knob setting, then Position stops at either end. Try FM Sweep at 0% Position and +60% Amount for a bright strike that settles to a sine.
- **Amount** in Filter Envelope (Filter Env Amount) runs from −8 to +8 octaves, default 0. With the filter on, try a low cutoff and +3 or +4 octaves for a plucked bass. Both Amount knobs glide over 20 ms.

### Filter

Each note has its own filter. **On** defaults to off. **Type** selects Low-pass (default), High-pass or Band-pass. Low-pass attenuates frequencies above the cutoff, High-pass attenuates those below it, and Band-pass attenuates both sides. Switching the filter on or off or changing its type crossfades over 10 ms.

- **Cutoff** runs from 20 Hz to 20 kHz (default 20 kHz). It reaches about 39 Hz a quarter of the way round and 632 Hz halfway. Even at maximum cutoff the filter can change the sound. Untick **On** to bypass it.
- **Resonance** runs from 0% (default) to 100%. At the cutoff, all three types have about −3 dB gain at minimum resonance and +20 dB at maximum. Cutoff and Resonance glide over 20 ms.
- **Key Track** runs from 0% (default) to 100%. At 100%, cutoff moves an octave for every octave you play, relative to middle C (MIDI 60). It follows the key you struck and stays put during pitch bends and vibrato.
- **Velocity** in Filter (Filter Velocity in the DAW) lowers cutoff by up to 8 octaves (default 0). The reduction is the setting times `1 − velocity / 127`. Velocity 64 gives about half the reduction and 127 gives none. This usually darkens a low-pass sound. With High-pass it lets more bass through. Each note remembers its velocity, so changing this knob affects held notes too.

The synth limits cutoff to 20 Hz–20 kHz after key tracking and velocity, then again after adding the filter envelope and LFO. For example, start at 40 Hz with full tracking and play two octaves below middle C. The calculated 10 Hz becomes 20 Hz. A +2 octave envelope then takes it to 80 Hz. The filter also caps the result at 45% of the sample rate (19,845 Hz at 44.1 kHz).

Switching the filter back on after its fade-out has finished starts it fresh, with no ringing left over from before.

### LFO

One low-frequency oscillator runs continuously and moves one **Destination** for all notes. **Rate** runs from 0.05 to 20 Hz, with 1 Hz at the midpoint and 5 Hz by default. **Depth** runs from 0% (default) to 100%.

**Mod Wheel** (Mod Wheel LFO Depth in the DAW) sets how much a fully raised mod wheel adds, from 0% (default) to 100%. The combined depth stops at 100% and glides over 20 ms. In the table, `d` is the combined depth expressed as a fraction, so 50% means 0.5.

| Destination | Effect | At 50% depth |
|---|---|---|
| Pitch (default) | Vibrato up to ±12 × d² semitones | ±3 semitones |
| Volume | Tremolo between full gain and 1 − d | Half to full gain |
| Filter Cutoff | Up to ±4 × d octaves while the filter is on | ±2 octaves |
| Position | Up to ±d of the table on a multi-frame waveform | Sweeps the whole table from a centre setting of 50% |

**Shape** selects Sine (default), Triangle, Saw or Square. At a steady rate the saw's drop and the square's edges are straight 5 ms ramps. The synth limits how fast the LFO output can change, including during a rate change or a fade. Changing Shape or Destination crossfades over 10 ms.

**Retrigger** is off by default, so a new note joins the current cycle. Turn it on to restart the shared LFO on every note, including for notes already sounding. If a previous note has already played and its amp envelope is above zero, the restart blends from the previous cycle over 5 ms. Otherwise the LFO starts at zero immediately, even if you're holding a key that has decayed to silence.

**Sync** is off by default. Turn it on to use **Sync Rate** in place of Rate. One cycle lasts the chosen note length at the host tempo, up to a maximum of 50 Hz. The synth uses the last tempo the host supplied or 120 BPM until it gets one.

- Sync Rate choices are `4/1`, `2/1`, `1/1`, `1/2.`, `1/2`, `1/2T`, `1/4.`, `1/4` (default), `1/4T`, `1/8.`, `1/8`, `1/8T`, `1/16.`, `1/16`, `1/16T` and `1/32`. A dot adds half the length. A triplet (`T`) lasts two thirds as long. A whole note (`1/1`) lasts four quarter notes in any time signature.
- With Retrigger off, the LFO follows song position during playback when the host supplies it. A position correction fades in over 5 ms. When stopped or without a position, the LFO runs freely at the synced rate. With Retrigger on, notes restart the cycle at that rate.
- At `1/32` the LFO reaches 50 Hz at 375 BPM. While capped, it keeps running at 50 Hz through continuous tempo changes. A detected seek can still move its phase.

## Importing a wavetable

Choose **Load wavetable...** and select a WAV, AIFF or FLAC file. The file loads in the background. The label beside the button shows the file name, a loading message or an error. A successful load selects **Imported** even if you closed the window. Loading a preset or restoring a project cancels a pending import. A new table crossfades in over 10 ms under held notes. With no table loaded, Imported plays a sine.

The importer mixes the channels to mono and counts samples per channel. It applies these rules in order.

1. A whole number of 2,048-sample frames, from 1 to 256, becomes that many frames. A 4,096-sample file gives two frames and an 8,192-sample file gives four.
2. Other nonempty files up to 8,192 samples become one cycle, resampled to 2,048 points by linear interpolation.
3. Other lengths are refused.

For the most predictable results, supply **2,048 samples per cycle**. Reducing a longer cycle can fold high harmonics into the sound. The importer removes each frame's DC offset and scales it towards the sine's average power, limiting the frame's peak to three times the sine's before band-limiting. A frame that is only a constant offset becomes silence. If the decoder reports a read error, the synth shows the error and keeps the current table.

If any frame starts away from zero at any playback level (magnitude at least 0.0001), the whole table gets an extra 5 ms fade-in on each note.

Frames can cancel as they blend. A sine and its inverted copy are silent halfway between them. The Position readout shows tenths of a percent, so on a 256-frame table the first frame, the midpoint between the first two frames and the second frame read 0.0, 0.2 and 0.4.

## Presets

**Factory presets** are Init, Soft Pad, Pluck Bass, Squelch, Tremolo Organ, Wobble Bass, Vibrato Lead, Chopped Chords, Sub Bass, Hollow Reed, Sync Stab, Vowel Pad and Folded Bass. Try moving the mod wheel on Vibrato Lead. Chopped Chords pulses in sixteenths and restarts the pulse on each note.

**Save...** asks for a name and checks before replacing an existing preset. The plug-in removes characters it can't use in a file name. It saves user presets as `.xml` files in `BoringSynth/Presets` under your system's Documents folder. Rename or delete the files there to manage them. The menu reads the folder each time it opens. Parameters missing from older presets take their default values. The plug-in refuses presets with a newer format version.

The menu keeps showing the last preset name after you turn a knob. **Choosing it again in the plug-in reloads its saved settings.** A host repeating the current program leaves edits alone. Hosts that show programs can list the factory presets and one extra entry, **(User preset)**. Choosing that entry loads nothing.

### What happens to an imported table

| Action | Result |
|---|---|
| Save a project or user preset | Includes the loaded table's processed frames, even if a different waveform is selected. A 256-frame table adds about 2.8 MB. The original file can move or disappear. |
| Load a project or preset with a table | Rebuilds the saved table before returning to the host. |
| Load a project without a table | Clears the table. Imported plays a sine. |
| Load a factory preset or a user preset without a table | Keeps the current table. A preset saved on Imported with no table can therefore sound different after you load a file. |

If an embedded table is truncated or has an invalid frame count, the rest of the settings can still load. The table is cleared, the error appears by **Load wavetable...** and Imported plays a sine. The menu can still show the damaged preset as loaded.

### Reopening a project

The project remembers the selected preset and the editor size. Loading a preset leaves the window size alone.

If the project's plug-in state uses a newer format, BoringSynth keeps playing its current settings and the menu shows **(Project from a newer BoringSynth)**. When the parameters, preset identity and imported table match what was active when the warning appeared, saving returns the original plug-in data unchanged. Resizing the window alone does not count as an edit.

**Saving with different settings replaces the newer plug-in data.** Save a copy of the project if you want to keep both. Returning the settings to their original values before saving restores the warning and the original data.

## How to build the plug-in

### 1. Install the tools

Install [Git](https://git-scm.com/downloads), [CMake](https://cmake.org/download/) 3.22 or later and a C++20 compiler. The [Visual Studio 2026 generator](https://cmake.org/cmake/help/latest/generator/Visual%20Studio%2018%202026.html) needs CMake 4.2 or later.

- **Windows** — Install [Visual Studio](https://visualstudio.microsoft.com/) 2022 or 2026 with the **Desktop development with C++** workload. Add CMake to PATH during installation.
- **macOS** — Install Xcode and open it to finish setup.
- **Linux** — The [Ubuntu example](#building-on-linux) below includes the compiler and build dependencies.

Check that these commands print version numbers in PowerShell or Terminal.

```sh
git --version
cmake --version
```

### 2. Download the code

Clone with the JUCE submodule.

```sh
git clone --recursive https://github.com/christj6/vstTest.git
cd vstTest
```

If you already cloned the repository and `libs/JUCE` is empty, run this from the repository root.

```sh
git submodule update --init --recursive
```

### 3. Build

Run the commands for your system from the repository root. The first time you run CMake, it also builds JUCE's helper tools. The examples use a multi-configuration build so you can substitute `Debug` for `Release` when debugging.

#### Building on Windows

```powershell
cmake -S . -B build
cmake --build build --config Release --target BoringSynth_VST3
```

With the Visual Studio generator, you can also open the solution in `build` and build **BoringSynth_VST3** in **Release**. To select a [generator](https://cmake.org/cmake/help/latest/manual/cmake-generators.7.html) explicitly, add `-G "Visual Studio 17 2022"` or `-G "Visual Studio 18 2026"` to the first command in a fresh build directory.

#### Building on macOS

These [Xcode](https://cmake.org/cmake/help/latest/generator/Xcode.html) steps haven't been tested for BoringSynth. The architecture list requests a universal build for Apple Silicon and Intel. Omit the `-D` option to use the [default architecture](https://cmake.org/cmake/help/latest/variable/CMAKE_OSX_ARCHITECTURES.html).

```sh
cmake -S . -B build -G Xcode -D"CMAKE_OSX_ARCHITECTURES=arm64;x86_64"
cmake --build build --config Release --target BoringSynth_VST3
```

#### Building on Linux

These Ubuntu steps haven't been tested for BoringSynth. Package names vary by distribution. See `libs/JUCE/docs/Linux Dependencies.md` in the clone for JUCE's list. This project disables JUCE's browser and curl support.

```sh
sudo apt update
sudo apt install git cmake build-essential ninja-build pkg-config libasound2-dev \
    libjack-jackd2-dev ladspa-sdk libfontconfig1-dev libfreetype-dev libx11-dev \
    libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev \
    libxrender-dev libxi-dev
cmake -S . -B build -G "Ninja Multi-Config"
cmake --build build --config Release --target BoringSynth_VST3
```

## How to install the plug-in

The build leaves the plug-in in `build/BoringSynth_artefacts/Release/VST3/BoringSynth.vst3`. Copy the **whole bundle** to a [VST3 location](https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/Locations+Format/Plugin+Locations.html) your DAW scans. On Windows the bundle is a folder. Copying just the binary inside it leaves files behind.

| System | Example VST3 folders |
|---|---|
| Windows (64-bit) | `C:\Program Files\Common Files\VST3` (usually requires administrator rights) |
| macOS | `/Library/Audio/Plug-Ins/VST3` or `~/Library/Audio/Plug-Ins/VST3` |
| Linux | `~/.vst3` |

Rescan in your DAW. Look for **BoringSynth** under instruments or synths. Its vendor is **Jack**.

For **FL Studio on Windows**, use the standard system folder above. Open **Options > File settings > Manage plugins** and run **Find installed plugins**. Enable **Verify plugins** to classify instruments and effects. [Image-Line's installation guide](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/basics_externalplugins.htm) lists the VST3 paths FL Studio scans.

### Tip for development on Windows

If you rebuild often, you can point a directory junction at the build output. Build the Release plug-in first. The destination in the system VST3 folder must be unused. From the repository root, run this once in an administrator PowerShell window.

```powershell
$bundle = (Resolve-Path -LiteralPath 'build\BoringSynth_artefacts\Release\VST3\BoringSynth.vst3').Path
New-Item -ItemType Junction -Path 'C:\Program Files\Common Files\VST3\BoringSynth.vst3' -Target $bundle
```

Close any DAW or scanner that has the plug-in loaded before rebuilding. Rescan if the new build doesn't appear.

## Troubleshooting

- **Empty `libs/JUCE` folder.** Run `git submodule update --init --recursive` in the repository root.
- **CMake can't find a C++ compiler on Windows.** Check the Visual Studio Installer for **Desktop development with C++** and make sure the CMake version supports your Visual Studio generator.
- **The terminal doesn't recognise `cmake`.** Check PATH and reopen the terminal after installing CMake.
- **The linker can't open the VST3 file.** Close the DAW or scanner and check that you can write to the build directory.
- **The DAW can't find BoringSynth.** Check the complete bundle is in a VST3 folder the host scans, check its architecture and rescan.
- **CMake reports a generator mismatch.** Configure in a fresh directory such as `build-vs` and use that directory in the build, test and output paths.

## Running the tests

After configuring the build, run these commands from the repository root.

```sh
cmake --build build --config Release --target Tests
ctest --test-dir build -C Release --output-on-failure
```

The [Tests target](tests/CMakeLists.txt) builds the processor and editor directly into one console app. CTest runs that app. Testing the packaged VST3 in a host is a separate check. Run `./build/tests/Tests_artefacts/Release/Tests` directly to see individual `PASS` and `FAIL` lines. On Windows the executable has a `.exe` extension.

| Tests | Examples of what they check |
|---|---|
| [Notes](tests/NoteTests.cpp), [controls](tests/ControlTests.cpp), [sound](tests/SoundTests.cpp) | MIDI timing, pedals, stealing voices, pitch bend, velocity, envelopes, filter modulation and matching renders across selected block sizes |
| [LFO](tests/LfoTests.cpp), [oscillator](tests/OscillatorTests.cpp), [envelope](tests/EnvelopeTests.cpp), [filter](tests/FilterTests.cpp) | Shapes, timing, sync, selected harmonics, frame blends, frequency response and stability during sweeps |
| [Parameters](tests/ParameterTests.cpp), [editor](tests/EditorTests.cpp), [presets](tests/PresetTests.cpp) | Saved IDs and values, control connections, resizing, preset selection and newer project formats |
| [Import](tests/ImportTests.cpp) | Sample files, channel mixing, levels, crossfades, table lifetime, recovery from damaged project data and restoring embedded frames |
| [Render tool](tests/RenderTool.cpp), [reference render](tests/ReferenceRender.cpp) | MIDI timing and tempo changes, render tails, output files, numeric arguments and comparison tolerances |

The [roadmap](docs/ROADMAP.md#next) lists known cases outside those checks, including possible heap allocations during voice stealing and long SysEx messages.

### Checking that a change doesn't alter the sound

Before changing the code, record a reference. This replaces any existing file at the given path.

```sh
./build/tests/Tests_artefacts/Release/Tests --record build/reference.bin
```

Make the change, rebuild **Tests** and compare.

```sh
./build/tests/Tests_artefacts/Release/Tests --compare build/reference.bin
```

The [reference](tests/ReferenceRender.cpp) contains three 3-second renders at 48 kHz. All play the same notes, bends and pedal events. The first uses default settings. The other two use 60% velocity sensitivity and a 5-semitone bend range, with blocks of 512 and 64 samples. Only the 64-sample run applies the volume change. The scheduled sample (44,800) falls inside a 512-sample block, and the tool checks only block starts.

The comparison reports the largest difference in each section and exits with a failure on any difference. To allow a maximum absolute difference of −120 dBFS, use the following command.

```sh
./build/tests/Tests_artefacts/Release/Tests --compare build/reference.bin -120
```

Compare builds on the same machine with the same toolchain and configuration. Keep the local recording in `build/` and out of Git.

### Checking that a change doesn't slow it down

```sh
./build/tests/Tests_artefacts/Release/Tests --benchmark
```

The [benchmark](tests/Benchmark.cpp) measures 11 cases, one idle and ten with 16 notes. They cover sine, saw, wavetable position, pitch changes and filter sweeps. Each case renders about 30 seconds at 48 kHz in 512-sample blocks. The figures use the fastest of three runs and report average time per block. Individual blocks can take longer. Compare Release builds on the same computer under similar load.

### Looking at the window without a DAW

```sh
./build/tests/Tests_artefacts/Release/Tests --snapshot build/editor.png
./build/tests/Tests_artefacts/Release/Tests --snapshot build/pad.png 2 "Soft Pad"
```

The [snapshot tool](tests/EditorTests.cpp) replaces the named PNG. The first example draws the default window, as in [the screenshot above](docs/editor.png). The second uses a display scale of 2 and a factory preset. To refresh the repository screenshot after a layout change, use `docs/editor.png` as the first command's output path.

### Rendering a MIDI file without a DAW

```sh
./build/tests/Tests_artefacts/Release/Tests --render notes.mid out.wav "Chopped Chords"
./build/tests/Tests_artefacts/Release/Tests --render notes.mid bass.wav "Pluck Bass" filterCutoff=1500 lfoDepth=50
```

Provide your own MIDI file and use the exact name of a factory preset. The [renderer](tests/RenderTool.cpp) plays all tracks through one instance and replaces the output with a mono 44.1 kHz, 32-bit float WAV. The output must be a different file from the input. The renderer has no access to your DAW's mixer, effects or automation.

The renderer uses 512-sample blocks and follows the MIDI tempo map from 120 BPM unless the file specifies another tempo. In SMPTE files, timecode sets event timing and tempo events set the beat grid. At the latest end-of-track it releases remaining notes, including pedal-held ones. The WAV continues for the configured Amp Release plus 250 ms, with a minimum of one second.

Overrides set a fixed value before rendering. Use `parameterId=number` in the parameter's own units, including seconds for envelope times. Menu choices count from zero (`waveform=2` selects Saw). Switches use 0 for off and 1 for on. Overrides and comparison tolerances require complete, finite numbers. See [parameter IDs and menu order](docs/DESIGN.md#permanent-identifiers).

## Checking commits for secrets

To scan staged changes, install [Gitleaks](https://github.com/gitleaks/gitleaks) and enable the repository's [pre-commit hook](.githooks/pre-commit) once per clone.

```sh
git config core.hooksPath .githooks
```

The hook blocks the commit if Gitleaks is missing or the scan fails. If you already use custom Git hooks, check your existing `core.hooksPath` before replacing it.

If a credential reaches GitHub, [revoke or rotate it](https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/removing-sensitive-data-from-a-repository) promptly. Deleting it in a later commit leaves the old copy in history.

## Code guide

BoringSynth uses [JUCE](https://juce.com) 9.0.3 and [CMake](CMakeLists.txt). Before changing the plug-in, read [DESIGN.md](docs/DESIGN.md) for the signal path, permanent identifiers and real-time rules. [MATH.md](docs/MATH.md) explains the calculations. [ROADMAP.md](docs/ROADMAP.md) tracks fixes and future work.

| Source | Responsibility |
|---|---|
| [BoringSynthProcessor](src/BoringSynthProcessor.cpp) | Audio callback, Volume, output clipping, project state and selecting a finished import |
| [BoringSynthEditor](src/BoringSynthEditor.cpp) | Window layout, controls, preset menu and file chooser |
| [Parameters.h](src/Parameters.h) and [Parameters.cpp](src/Parameters.cpp) | Parameter IDs, ranges, defaults and value text |
| [PresetManager](src/PresetManager.cpp) and [FactoryPresets](src/FactoryPresets.cpp) | Saving and loading user presets, built-in settings and the current preset |
| [Synth](src/Synth.cpp) and [SynthVoice](src/SynthVoice.cpp) | MIDI, shared modulation, one playing note per voice and fades for stolen notes |
| [Envelope](src/Envelope.h), [Filter](src/Filter.h) and [Lfo](src/Lfo.h) | Linear ADSR stages, resonant state-variable filter and LFO shapes |
| [Oscillator](src/Oscillator.h) | Phase, pitch-dependent table selection and waveform crossfades |
| [Waveforms](src/Waveforms.cpp) and [WavetableLibrary](src/WavetableLibrary.cpp) | Basic waves and built-in tables shared across plug-in instances |
| [WavetableImporter](src/WavetableImporter.cpp) and [WavetableDisplay](src/WavetableDisplay.cpp) | File loading, embedded frames, table lifetime and the source preview |
| [MultiFrameWaveTable](src/MultiFrameWaveTable.h), [BandLimitedWaveTable](src/BandLimitedWaveTable.cpp) and [WaveTable](src/WaveTable.h) | Frame blending, FFT filtering and interpolating samples within a cycle |

## Code style

Follow the [JUCE coding standards](https://juce.com/blog/coding-standards/) with the project's extra blank line inside namespace braces.
