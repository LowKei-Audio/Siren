Siren

LowKei Audio · Vocal harmonizer that listens to the beat · VST3, CLAP and Windows standalone

Siren turns one vocal into a stack, and the stack follows the chords of the beat it is sung over:

-   Beat mode: route the instrumental into Siren's sidechain. Siren hears the chord under every
    word: major, minor, 7, maj7, m7, sus2, sus4, dim and power chords on all 12 roots. It works
    through drums and noise, and on beats tuned away from A440.
-   Chord Map: on the first play Siren writes the song's chords onto the timeline. From the next
    play it reads them ahead, so harmonies change exactly on the chord.
-   Four harmony voices, each with up to three Choir copies. They come in ten arrangements, or
    Custom intervals, with per-voice Level, Pan and Formant.
-   Two natural doubles and the Siren: an airy voice above the lead that sings into its own space,
    the Veil.
-   Other ways to follow: Key (Auto or set), MIDI Chord, MIDI Notes and Fixed.
-   Seamless changes: presets, A/B and Ripple fade to the dry vocal, swap and fade back. There is no
    click and no static.

The Siren Song display shows every voice at the pitch it really sings. Click a light to mute that
voice.

  Status: 1.0.1 release (Serato Studio guidance and a Host readout; the sound is unchanged). 1.0.0:
  The pitch tracker, the chord listener and Chord Map, the TD-PSOLA voice engine, the doubles, the
  Siren voice and the Veil, the interactive GUI (Easy and Pro layouts, light and dark themes), 31
  factory presets, MIDI learn, A/B compare with morph, Ripple, Mix Lock, the standalone vocal and
  beat players and the Windows installer are complete and tested.

----------------------------------------------------------------------------------------------------

Changes

  Version   Changes
  --------- -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  1.0.1     Serato Studio, tested. Serato Studio cannot send audio to a plug-in's sidechain: its Sidechain button loads Serato's own effect. It also sends effects no MIDI. Beat mode already handles this: with a silent sidechain it follows the key it hears in the vocal, bit for bit the same as Follow Key (Auto). A test now proves it. New on the chord screen: after 4 s of playback with the sidechain connected and silent, the screen says No beat on the sidechain: following the vocal's key (…). For an exact key, set Key instead of asking for a beat that cannot arrive. With the Chord Map in use it says Sidechain quiet: playing the Chord Map. In MIDI Chord and MIDI Notes, after 4 s of playback with no note ever received, it says No MIDI arriving. New in Settings: Using Siren in Serato Studio, and a Host readout (tempo, play position, transport, MIDI, sidechain level, sample rate, block, latency) with COPY REPORT. Corrected: the Serato steps in the user guide (there is no sidechain selector to pick a deck in). FL Studio and every other DAW: the sidechain, Beat mode and the Chord Map are untouched. Every factory preset renders bit for bit as in 1.0.0 with a beat routed into the sidechain, the transport playing and the block size changing from block to block, as FL Studio does.
  1.0.0     First release.

----------------------------------------------------------------------------------------------------

Product identity

  Item                Value
  ------------------- ----------------------------------------------------------------------------------------------------------------------------------------------
  Name in DAWs        Siren (vendor LowKei Audio)
  Installer name      LowKei Siren
  Manufacturer code   Lwki
  Plugin code         Sirn (permanent once released)
  Bundle / CLAP ID    com.lowkei.siren
  Formats             VST3, CLAP, Standalone (Windows 64-bit)
  Target hosts        FL Studio, Ableton Live, Reaper, Studio One, Cubase, Bitwig (sidechain Beat mode); Serato Studio (Beat mode follows the vocal's key, or Key)

----------------------------------------------------------------------------------------------------

Features

  Area             What you get
  ---------------- -----------------------------------------------------------------------------------------------------------------------------------------------------------------------
  Follow           Beat (sidechain chords + Chord Map), Key (Auto or 12 keys × 8 scales), MIDI Chord, MIDI Notes, Fixed
  Chord listener   4096-point FFT chroma with peak picking, bass chroma, tuning estimate, 108 chord templates, hysteresis (Ear: Fast, Normal, Steady), key detection (Krumhansl-Kessler)
  Chord Map        16th-note slots, vote-based learning, read ahead by a 32nd note, Learn + Use / Live Only / Locked, saved with the session
  Voices           4 harmonies (TD-PSOLA, formants preserved), Interval or Shift, Level, Pan, Formant, Mute; Tightness, Glide, Humanize, Choir (up to 3 copies each), Character
  Double           Level, Detune, Delay, Spread (two takes, consonants kept)
  Siren            Level, Pitch (octave up, fifth up, octave + fifth, two octaves, octave down), Air, Drift, Space (Veil: 16-line FDN, 1 to 20 s), Haunt (stack into the Veil)
  Stack bus        Level, Low Cut, Air, Glue, Width
  Setup            Range (Soprano, Alto/Tenor, Low Male, Rap/Spoken, Instrument), Sensitivity, Latency (Studio 15 ms or Live 3 ms), Heat Shield
  Workflow         Easy/Pro views, 31 presets in 7 categories, user presets, A/B with morph, Ripple with locks, MIDI learn everywhere, Mix Lock

See docs/README.md for the user guide and docs/Siren_Design_Doc.md for the design and the
competitive analysis.

----------------------------------------------------------------------------------------------------

Releasing (self-tagging)

Nobody pushes a tag. To release:

1.  Set the new version in CMakeLists.txt: project(Siren VERSION x.y.z ...).
2.  Add a line to the Changes table above.
3.  Merge to main.

When every CI job passes on main, the release job checks whether vX.Y.Z already has a release. If it
does not, the job creates the tag on that exact commit and publishes the release with the Windows
installer. A push to main without a version change publishes nothing.

----------------------------------------------------------------------------------------------------

Building

Requirements: CMake 3.22+ and a C++20 compiler (Visual Studio 2022 on Windows). JUCE 8.0.15 and
clap-juce-extensions are downloaded automatically on first configure.

    cmake -S . -B build -A x64
    cmake --build build --config Release --parallel
    ctest --test-dir build -C Release --output-on-failure

Output goes to build/Siren_artefacts/Release/: VST3/Siren.vst3, CLAP/Siren.clap and
Standalone/Siren.exe.

  CMake option           Default   Purpose
  ---------------------- --------- --------------------------------------------------
  SIREN_BUILD_PLUGIN     ON        Plugin targets (needs JUCE)
  SIREN_BUILD_CLAP       ON        Adds the CLAP format
  SIREN_BUILD_TESTS      ON        DSP and plugin test programs
  SIREN_JUCE_PATH        empty     Use a local JUCE checkout instead of downloading
  SIREN_CLAP_JUCE_PATH   empty     Use a local clap-juce-extensions checkout

-   DSP tests only (fast, no JUCE): cmake -S . -B build -DSIREN_BUILD_PLUGIN=OFF
-   Editor screenshots: set SIREN_SNAPSHOT_DIR before running SirenPluginTests. It writes Easy and
    Pro, each in dark and light, plus the quiet-sidechain hint.
-   Release check (bit-for-bit sound): SIREN_DUMP=<folder> makes SirenPluginTests render every
    factory preset the way FL Studio drives it (beat on the sidechain, transport playing, changing
    block sizes) and write raw output. Compare two builds' folders: they must match exactly unless a
    release means to change the sound.
-   Documentation: python3 tools/build_docs.py rebuilds the .txt and .pdf versions of every .md
    document. It needs pandoc and wkhtmltopdf.

----------------------------------------------------------------------------------------------------

Tests and validation

  Suite                       What it checks
  --------------------------- ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  SirenTests (DSP, no JUCE)   Theory: tables. HarmonyBrain: Key, Beat chord tones, passing notes, MIDI Notes, Fixed, octaves, no unisons. ChordListener: six-chord progressions clean, with drums and noise, at +35 and -25 cents, under a melody, silence hold and release, the key estimate. Chord Map: votes, lookup, persistence. Voices: harmony pitch within cents, Tightness, formant preservation and Formant, MIDI Notes, the Siren voice, the Veil tail, doubles. Engine: latency and dry alignment, bypass, Beat mode end to end, Beat mode with a connected but silent sidechain (1.0.1: identical to Key Auto, correct diatonic harmony), the Chord Map removing the detection lag, the fade-to-dry sound change, bit-exact output at any block size, NaN/inf recovery, a stability fuzz, Glue, Width, every sample rate
  SirenPluginTests            1.0.1: the Host readout (silent and routed sidechain, MIDI) and the timing of the quiet-sidechain and no-MIDI hints. Parameters and bindings, text round trips, buses, latency (Studio and Live), block sizes, mono, MIDI Notes and MIDI Chord, host bypass, state round trip (Chord Map and Latency included), all presets (applied, contained, audible, setup untouched), Mix Lock, click-free sound changes over every program, Ripple and A/B, morph, MIDI learn, Ripple, the vocal and beat players, editor layouts, themes, resize, clicking a voice light, product identity
  pluginval                   Strictness 10, VST3 (Linux and Windows in CI)
  Steinberg VST3 validator    Windows CI
  clap-validator 0.4.1        Windows CI

CI (.github/workflows/build.yml) builds and tests on Linux and Windows, builds the Inno Setup
installer, and runs the self-tagging release job on main.

----------------------------------------------------------------------------------------------------

Layout

    Source/DSP/        engine (JUCE-free): SirenEngine, VoiceEngine (TD-PSOLA), PitchDetector,
                       ChordListener, ChordMap, HarmonyBrain, Theory, Veil, Fdn, HeatShield
    Source/Params/     parameter IDs (permanent) and layout
    Source/State/      SoundChangeGate, StateGuard, MidiLearn, state schema
    Source/Presets/    factory library and preset manager
    Source/UI/         theme, controls, header, Siren Song display, chord ribbon, Chord Map lane
    Source/Audition/   standalone vocal and beat players
    Tests/             DSP and plugin test programs, pluginval wrapper tests
    installer/         Inno Setup script
    docs/              user guide and design document (.md, .txt, .pdf)
