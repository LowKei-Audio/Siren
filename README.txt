Siren

LowKei Audio · Vocal harmonizer that listens to the beat · VST3, CLAP and Windows standalone

Siren turns one vocal into a stack, and the stack follows the chords of the beat it is sung over:

-   Beat mode: route the instrumental into Siren's sidechain, or put Siren Link on the beat (1.1.0:
    no routing needed, made for Serato Studio). Siren hears the chord under every word: major,
    minor, 7, maj7, m7, sus2, sus4, dim and power chords on all 12 roots. It works through drums and
    noise, and on beats tuned away from A440.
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

  Status: 1.3.0 release (Arp, Vocoder, Auto Formant, MIDI out, Undo/Redo, preset browser with
  favourites, Ripple Motion section, 8 new presets). 1.2.0: Motion: Pulse, Hold, Undertone, Throws,
  per-voice outputs, 8 new presets, deep vibrato fix. 1.1.2: no more crackle on instruments,
  samples, MIDI note changes and preset changes. 1.1.1: drums are not chords (the tonality gate).
  1.1.0 "Beat Link": Siren Link carries the beat to Siren with no sidechain routing, so Beat mode
  and the Chord Map work in Serato Studio. 1.0.1: Serato Studio guidance and a Host readout (the
  sound is unchanged). 1.0.0: The pitch tracker, the chord listener and Chord Map, the TD-PSOLA
  voice engine, the doubles, the Siren voice and the Veil, the interactive GUI (Easy and Pro
  layouts, light and dark themes), 31 factory presets, MIDI learn, A/B compare with morph, Ripple,
  Mix Lock, the standalone vocal and beat players and the Windows installer are complete and tested.

----------------------------------------------------------------------------------------------------

Changes

  Version   Changes
  --------- --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  1.3.0     Arp, Vocoder, MIDI out, Undo. Arp: Pulse gets a Gate / Arp mode; in Arp the harmony voices play one per step in the order you choose (Up, Down, Up-Down, Random, Played) with Arp Gate, and two new patterns (Every Step, Accent Arp). Vocoder: a talkbox-style layer: a Saw, Square or Choir carrier plays the chord being sung (the lead and every harmony), shaped by the voice in 8 to 32 bands, with Formant, Sibilance, a Throw send, its own Pulse lane and its own output. Auto Formant: voices above the lead lighter, below darker, by how far they are from it. MIDI out: the notes the harmonies and the Undertone sing, on a channel you choose, timed to the audio (FL Studio; Ableton cannot route MIDI out of an audio effect). Undo / Redo (arrows in the header, Ctrl+Z): knob and button gestures, presets, A/B, morph, Ripple and Pulse edits; automation is not a step. Preset browser: search, favourites (stars) and a STARRED filter. Ripple gains a lockable Motion section. 8 presets (47 in all, appended). Sound: all of this starts off; the 39 1.2.0 presets render bit for bit as in 1.2.0, through the sidechain and through Siren Link. 12 parameters are appended (94 in all); a 1.2 Pulse pattern gets a Vocoder lane that follows Voice 1.
  1.2.0     Motion. Pulse: a 16-step gate on the tempo, with a lane per harmony voice and one for the Undertone (5 × 16 steps, each step 0 to 100%), 8 patterns (Straight 8ths, 16th Stabs, Offbeat Chops, Trance Gate, Call & Answer, Ladder, Dotted Pump, Swell), Rate (1/8, 1/16, 1/16 T, 1/32), Swing, Smooth and Depth; the gate follows the beat you hear (it allows for Siren's latency). Hold: freezes the harmonies into a pad while you keep singing (a latching button, or MIDI note C0), with Hold Level; it captures the loudest 400 ms and loops it with four grains, and fades in and out over 80 ms. Undertone: a fifth voice one or two octaves under the lead, on the chord root in Beat and MIDI Chord, the lowest held note in MIDI Notes and the key's tonic in Key, with its own Formant. Throws: the stack's last word echoes on its own at the end of a phrase (Auto) or when you press THROW (or MIDI note D0); Time (1/16 to 1/2, dotted and triplet), Word (1/16, 1/8, 1/4), Feedback, Tone, Ping-Pong and a send per voice. Multi-Out (Settings, or the Outputs panel): seven extra outputs, Voice 1 to 4, Undertone, Double and Siren; each one takes its layer out of the main mix, so nothing is heard twice. 8 Motion presets (39 in all), added after the 31 so hosts recall programs as before. Deep vibrato no longer confuses the chord listener: with ±50 cents of vibrato the chord was right 9% of the time in 1.1.2 and 100% now (±60: 0% to 100%; ±80: 0% to 72%). New Pro page: VOICES / MOTION; the Easy view gains Pulse, Hold, Depth, Undertone and Throw. Sound: all of this starts off. The 31 1.1 presets render bit for bit as in 1.1.2, through the sidechain and through Siren Link. 23 parameters are appended (82 in all); old sessions and presets load unchanged.
  1.1.2     No more crackle. Reported on an instrument and on samples, when notes were added or removed, and while cycling presets. Found and measured: when the pitch period (or a formant) grew suddenly, which happens at note onsets, at chord changes, on any sound with more than one note and at every preset change, the next grain of a harmony voice reached back before the current sample, and its window started half-way up instead of at zero: a click in every voice at once. On synth chords this put broadband clicks 38 dB above the input's own top end (-55 dB against -93 dB above 12 kHz). A grain's rising half now fits into the time it has left, and when that is under 1.5 ms the grain waits until it has room. Choppy chords and samples: on chords, pads and full samples the pitch tracker flickered between voiced and unvoiced, which gated the harmonies on and off every few milliseconds. A dropout of up to 50 ms while the sound carries on at a similar level now keeps the last note (198 voicing flips in 8 s of chords became 32; chops halved). Sung notes still end on time: the bridge never holds across a rest. Sound: a clean sung vocal sounds the same. Over the 31 factory presets the long-term spectrum moves by 0.4 dB and the level by 0.14 dB at most. Played Harmony and Vocal Keys (their harmonies wait for MIDI) render bit for bit as in 1.1.1. The rest are not bit-identical, because grains after a former click are timed slightly differently from then on. Siren Link still equals a routed sidechain, bit for bit.
  1.1.1     Drums are not chords (found in a Serato Studio capture: Siren on an Instrument Deck with the Drum Deck on its sidechain). 1.1.0 read chords, a key and a tuning from drums alone (the screen showed "beat tuned -43 cents"), read an in-tune C as C# and sang an F# over C minor, with voices about a quarter-tone off. The chord listener now has a tonality gate: each frame scores how well its peaks agree on one tuning grid and how steady they are, averaged over about a second with hysteresis. Drums alone score 0.11 to 0.35; chords, chords with drums, detuned chords, supersaw, vibrato, lo-fi wow and a staccato line score 0.58 to 0.99. Without notes there is no chord, key or tuning, and Beat mode follows the vocal's key. The chord screen says Drums only, and so does the Host readout and Siren Link's screen. The tuning now learns only from frames whose peaks agree on a grid, which also fixes a +36 cent false tuning from vibrato pads. Priority: a sidechain with drums only no longer outranks a playing Siren Link. Scale is dimmed while Key is Auto, since Auto finds major or minor itself. The Serato guide now uses Serato's own terms (FX slots on Audio Tracks and Sample, Drum, Instrument or Plugin Decks), says Serato can feed a sidechain, and warns against the Master track. Sound: for pitched beats, 11 of 31 presets render bit for bit as in 1.1.0; the rest differ by 51 to 66 dB below the signal (the cleaner tuning estimate moves harmonies by hundredths of a cent). The exception is Robot Harmony (Tightness 100%, Glide 0), which after an octave jump sings the same notes with differently timed grains (spectra 20 dB apart). Siren Link equals a routed sidechain on every preset, bit for bit.
  1.1.0     Beat Link: Beat mode and the Chord Map in Serato Studio. New companion plug-in Siren Link (VST3 and CLAP, installed with Siren): put it on the beat's deck, pads or track. It passes the beat through untouched with zero latency and shares it with every Siren in the session on Link channel 1 to 4, through Windows shared memory, so it also works when a host runs plug-ins in separate processes (FL Studio's bridged mode, sandboxed hosts). Its screen shows the channel, whether it is sending, how many Sirens are listening, the beat's level and the chord it hears. Off stops sharing without removing it (two decks in a transition). A second Siren Link on a channel already in use is refused (with a message), never mixed in. Siren listens on channel 1 by default (Settings > Beat Link: Channel 1 to 4 or Off, saved with the session, never changed by presets). Where the beat comes from: a routed sidechain while it carries sound (it keeps charge through 1 s of quiet), then Siren Link, then the vocal's key as before. FL Studio and every DAW with sidechain routing behave exactly as before. The chord screen says Beat from Siren Link 1 and gives Siren Link hints, and the Host readout has a Beat Link line. Checked bit for bit: every factory preset renders identically to 1.0.1 with the beat routed into the sidechain, and identically again with the beat sent through Siren Link instead (FL-style changing block sizes, transport playing).
  1.0.1     Serato Studio, tested. Serato Studio cannot send audio to a plug-in's sidechain: its Sidechain button loads Serato's own effect. It also sends effects no MIDI. Beat mode already handles this: with a silent sidechain it follows the key it hears in the vocal, bit for bit the same as Follow Key (Auto). A test now proves it. New on the chord screen: after 4 s of playback with the sidechain connected and silent, the screen says No beat on the sidechain: following the vocal's key (…). For an exact key, set Key instead of asking for a beat that cannot arrive. With the Chord Map in use it says Sidechain quiet: playing the Chord Map. In MIDI Chord and MIDI Notes, after 4 s of playback with no note ever received, it says No MIDI arriving. New in Settings: Using Siren in Serato Studio, and a Host readout (tempo, play position, transport, MIDI, sidechain level, sample rate, block, latency) with COPY REPORT. Corrected: the Serato steps in the user guide (there is no sidechain selector to pick a deck in). FL Studio and every other DAW: the sidechain, Beat mode and the Chord Map are untouched. Every factory preset renders bit for bit as in 1.0.0 with a beat routed into the sidechain, the transport playing and the block size changing from block to block, as FL Studio does.
  1.0.0     First release.

----------------------------------------------------------------------------------------------------

Product identity

  Item                Value
  ------------------- -------------------------------------------------------------------------------------------------------------------------------------
  Name in DAWs        Siren and Siren Link (vendor LowKei Audio)
  Installer name      LowKei Siren
  Manufacturer code   Lwki
  Plugin code         Sirn; Siren Link SrnL (permanent once released)
  Bundle / CLAP ID    com.lowkei.siren; Siren Link com.lowkei.sirenlink
  Formats             VST3, CLAP, Standalone (Windows 64-bit)
  Target hosts        Serato Studio (Beat mode through Siren Link), FL Studio, Ableton Live, Reaper, Studio One, Cubase, Bitwig (sidechain or Siren Link)

----------------------------------------------------------------------------------------------------

Features

  Area                      What you get
  ------------------------- -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  Follow                    Beat (chords from the sidechain or Siren Link, + Chord Map), Key (Auto or 12 keys × 8 scales), MIDI Chord, MIDI Notes, Fixed
  Chord listener            4096-point FFT chroma with peak picking, bass chroma, tuning estimate, 108 chord templates, hysteresis (Ear: Fast, Normal, Steady), key detection (Krumhansl-Kessler)
  Chord Map                 16th-note slots, vote-based learning, read ahead by a 32nd note, Learn + Use / Live Only / Locked, saved with the session
  Voices                    4 harmonies (TD-PSOLA, formants preserved), Interval or Shift, Level, Pan, Formant, Mute; Tightness, Glide, Humanize, Choir (up to 3 copies each), Character
  Double                    Level, Detune, Delay, Spread (two takes, consonants kept)
  Siren                     Level, Pitch (octave up, fifth up, octave + fifth, two octaves, octave down), Air, Drift, Space (Veil: 16-line FDN, 1 to 20 s), Haunt (stack into the Veil)
  Stack bus                 Level, Low Cut, Air, Glue, Width
  Motion (1.2.0)            Pulse (5 lanes × 16 steps, 8 patterns, Rate, Swing, Smooth, Depth), Hold (MIDI C0), Undertone (1 or 2 octaves, Formant), Throws (Auto or THROW / MIDI D0; Time, Word, Feedback, Tone, Ping-Pong, per-voice sends)
  Outputs (1.2.0)           Multi-Out: Voice 1 to 4, Undertone, Double, Siren and (1.3.0) Vocoder on their own outputs, out of the main mix
  Arp and Vocoder (1.3.0)   Pulse Gate / Arp (Up, Down, Up-Down, Random, Played, Arp Gate); Vocoder (Saw, Square, Choir; 8 to 32 bands; Formant, Sibilance, Throw); Auto Formant
  MIDI out (1.3.0)          The harmonies and the Undertone as MIDI notes, channel 1 to 16, with Pulse and Arp
  Setup                     Range (Soprano, Alto/Tenor, Low Male, Rap/Spoken, Instrument), Sensitivity, Latency (Studio 15 ms or Live 3 ms), Heat Shield
  Beat Link                 Siren Link on the beat (zero latency, pass-through), 4 channels or Off, cross-process shared memory, listener count, one sender per channel
  Workflow                  Easy/Pro views (Pro: VOICES and MOTION pages), 47 presets in 10 categories, a preset browser with search and favourites, user presets, Undo / Redo, A/B with morph, Ripple with locks (Motion too), MIDI learn everywhere, Mix Lock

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
Standalone/Siren.exe; Siren Link goes to build/SirenLinkPlugin_artefacts/Release/:
VST3/Siren Link.vst3 and CLAP/Siren Link.clap.

  CMake option           Default   Purpose
  ---------------------- --------- --------------------------------------------------
  SIREN_BUILD_PLUGIN     ON        Plugin targets (needs JUCE)
  SIREN_BUILD_CLAP       ON        Adds the CLAP format
  SIREN_BUILD_TESTS      ON        DSP and plugin test programs
  SIREN_JUCE_PATH        empty     Use a local JUCE checkout instead of downloading
  SIREN_CLAP_JUCE_PATH   empty     Use a local clap-juce-extensions checkout

-   DSP tests only (fast, no JUCE): cmake -S . -B build -DSIREN_BUILD_PLUGIN=OFF
-   Editor screenshots: set SIREN_SNAPSHOT_DIR before running SirenPluginTests. It writes Easy and
    Pro, each in dark and light, the quiet-sidechain hint and Siren Link's screen.
-   Release check (bit-for-bit sound): SIREN_DUMP=<folder> makes SirenPluginTests render every
    factory preset the way FL Studio drives it (beat on the sidechain, transport playing, changing
    block sizes) and write raw output. Compare two builds' folders: they must match exactly unless a
    release means to change the sound. Add SIREN_DUMP_VIA_LINK=1 to send the beat through Siren Link
    instead (Siren's sidechain off): the folder must match the routed one exactly.
-   Beat Link region: both plug-ins open the shared region Local\LowKeiSirenBeatLink.v1 (Windows) or
    /lowkei-siren-beatlink-v1-<uid> (Linux). SIREN_LINK_REGION overrides the name; the test programs
    use a private one per run.
-   Documentation: python3 tools/build_docs.py rebuilds the .txt and .pdf versions of every .md
    document. It needs pandoc and wkhtmltopdf.

----------------------------------------------------------------------------------------------------

Tests and validation

  Suite                       What it checks
  --------------------------- ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  SirenTests (DSP, no JUCE)   1.3.0: Auto Formant (an octave up lighter, down darker, the pitch unchanged, a quarter of the interval within ±6 semitones, 0% exact); the Arp in every order (Up, Down, Up-Down, Played, Random with no repeats and repeatable at any block size) and Arp Gate; the Vocoder (the lead's note with no harmonies, at the voice's level, the chord with a harmony, all three carriers, Formant, silence, every band count within 6 dB); MIDI out (none when off, the two harmony notes, timed with the audio, every note ended, a note per open Pulse step). 1.2.0: the Undertone on the chord root, the held bass, the tonic and in octaves (off = no voice); Pulse gating (86 dB closed), Depth 0 exact, swing and block-size independence; Hold sustains at pitch and releases; Throws echo on the beat (nothing before, decaying repeats, Auto off silent, manual THROW); per-voice outputs (main + Voice 1 = the full mix); ±30, ±50 and ±60 cent vibrato read right over 95% with no false tuning (fails on 1.1.2). Theory: tables. HarmonyBrain: Key, Beat chord tones, passing notes, MIDI Notes, Fixed, octaves, no unisons. ChordListener: six-chord progressions clean, with drums and noise, at +35 and -25 cents, under a melody, silence hold and release, the key estimate. Chord Map: votes, lookup, persistence. Voices: harmony pitch within cents, Tightness, formant preservation and Formant, MIDI Notes, the Siren voice, the Veil tail, doubles. No crackle (1.1.2): synth chords whose notes come and go (Key mode, MIDI Notes and MIDI Chord with notes added and removed every 300 ms) and a supersaw lead with glides and gaps stay within 6 dB (2 dB for the lead) of the input above 12 kHz, the harmonies hold through the tracker's dropouts on chords (under 100 chops in 8 s), and MIDI changes over a sung note stay contained; these fail on 1.1.1. Tonality gate (1.1.1): drums alone at three body tunings give no chord, key or tuning and are judged tonal under 10% of the time; chords with drums, a beat tuned -43 cents (tuning still found), supersaw, +-30 cent vibrato (no false tuning), lo-fi wow and a staccato line stay tonal over 99%; an in-tune lead with drums alone on the sidechain is read as C4 and harmonized exactly as with no sidechain. Beat Link (1.1.0): exact samples and the mono rule, channels, one sender per channel, sender timeout and takeover, release, sample-rate mismatch, listener counts, uneven block sizes in either order, ten trips round the ring, a second process, a linked beat driving the engine bit for bit like a routed one. Engine: latency and dry alignment, bypass, Beat mode end to end, Beat mode with a connected but silent sidechain (1.0.1: identical to Key Auto, correct diatonic harmony), the Chord Map removing the detection lag, the fade-to-dry sound change, bit-exact output at any block size, NaN/inf recovery, a stability fuzz, Glue, Width, every sample rate
  SirenPluginTests            1.3.0: MIDI out (takes and sends MIDI, nothing out when off, the channel, notes ending on their own channel and when switched off, never changed by a preset), the Vocoder output (in the main mix, or on its own output and out of the main), a 1.2 Pulse pattern getting a Vocoder lane, Undo / Redo (a gesture, automation not a step, presets, Ripple and Pulse steps as single steps, setup excluded, a session load clearing it, 100 steps), Ripple's Motion lock, the preset browser (every preset, search by name and category, stars saved and restored, STARRED, loading factory and user presets), the 47 presets cycling with no crackle. 1.2.0: the extra output buses (off by default, stereo or mono, 5.1 refused), Multi-Out on and off with a host-enabled Voice 1 output, Multi-Out in sessions and not in presets, MIDI C0 and D0 never sung (Hold latches and lets go, Throw fires), the Pulse pattern in sessions and user presets, every factory preset bringing its pattern and leaving Hold alone, everything off by default, the MOTION page and the Easy strip in both themes. 1.1.2: cycling all 31 presets every 250 ms and adding and removing MIDI notes every 300 ms (MIDI Notes and MIDI Chord), on a sung melody and on synth chords, with no crackle above 12 kHz (fails on 1.1.1). 1.1.1: the Serato drum deck on the sidechain with Siren Link on the chords (Siren Link wins, the readout says why), drums alone (no chord, the key, no tuning, the Drums only screen), Scale dimmed with Key on Auto. 1.1.0: Siren Link (pass-through bit for bit at any block size, zero latency, no parameters, buses, state, the busy channel, Off freeing the channel, its screen and channel buttons) and Siren hearing it (the Serato case with a silent sidechain, the Chord Map learning from it, removal, priority with a routed sidechain and the 1 s hand-over, channels and Off, session save and 1.0.x sessions, presets leaving the channel alone, linked == routed through the whole plug-in). 1.0.1: the Host readout (silent and routed sidechain, MIDI) and the timing of the quiet-sidechain and no-MIDI hints. Parameters and bindings, text round trips, buses, latency (Studio and Live), block sizes, mono, MIDI Notes and MIDI Chord, host bypass, state round trip (Chord Map and Latency included), all presets (applied, contained, audible, setup untouched), Mix Lock, click-free sound changes over every program, Ripple and A/B, morph, MIDI learn, Ripple, the vocal and beat players, editor layouts, themes, resize, clicking a voice light, product identity
  pluginval                   Strictness 10, Siren and Siren Link VST3 (Linux and Windows in CI)
  Steinberg VST3 validator    Siren and Siren Link, Windows CI
  clap-validator 0.4.1        Siren and Siren Link, Windows CI

CI (.github/workflows/build.yml) builds and tests on Linux and Windows, builds the Inno Setup
installer, and runs the self-tagging release job on main.

----------------------------------------------------------------------------------------------------

Layout

    Source/DSP/        engine (JUCE-free): SirenEngine, VoiceEngine (TD-PSOLA), PitchDetector,
                       ChordListener, ChordMap, HarmonyBrain, Theory, Veil, Fdn, HeatShield,
                       Motion (Pulse gate and Arp, Hold freezer, Throw bus), Vocoder
    Source/Params/     parameter IDs (permanent) and layout
    Source/State/      SoundChangeGate, StateGuard, MidiLearn, state schema
    Source/Presets/    factory library and preset manager
    Source/UI/         theme, controls, header, Siren Song display, chord ribbon, Chord Map lane,
                       Motion views (Pulse grid, patterns, Multi-Out), preset browser
    Source/Audition/   standalone vocal and beat players
    Source/Link/       Beat Link: the shared-memory ring between Siren Link and Siren (JUCE-free)
    Source/LinkPlugin/ Siren Link: the processor and its screen
    Tests/             DSP and plugin test programs, pluginval wrapper tests
    installer/         Inno Setup script
    docs/              user guide and design document (.md, .txt, .pdf)
