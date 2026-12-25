# LowKei Siren — Design Document

**Product:** LowKei Siren, a vocal harmonizer that listens to the beat (VST3, CLAP, Windows standalone)
**Vendor:** LowKei Audio · **Version:** 1.0.0 · **Plugin code:** `Sirn` (manufacturer `Lwki`)
**Lineage:** Lodestone's pitch tracking and TD-PSOLA voices, Shoal's doubling, Hall of Illusions' ghost voices, and Breakwater's plugin shell, release workflow and FDN tank.

---

## 1. Goal

Turn one vocal into a full stack: harmonies, doubles and a haunted "siren" layer. The stack follows the chords of the beat it is sung over, so you never have to set a key or program a chord track. Easy mode should give a finished hook in two moves. Pro mode should give control of every voice.

## 2. The field (November 2026)

| Plugin | Known for | Gap Siren targets |
|---|---|---|
| Antares Harmony Engine | 4 formant-corrected voices; scale, chord-degree and MIDI modes; humanize; Choir multiplier | Follows a key you set or MIDI you play. It never hears the song's chords. Subscription only. |
| Waves Harmony | Up to 8 voices, a pan/level radar, auto "Generate Notes", MIDI override | Wide intervals sound processed. A key change means splitting the vocal across tracks. Users report they could not get it to follow an instrument track. Heavy on CPU. |
| BLEASS Voices | 12 voices (4 interval + 8 MIDI), MPE, LFOs and sequencer, per-voice outputs | No chord awareness. Weak for natural doubling (ADT). |
| iZotope Nectar 4 | Harmony module inside a full vocal chain | Harmony is one module among many. Little voice-by-voice control. |
| Soundtoys MicroShift / AVOX Duo / Waves Doubler | Doubling and widening | No harmony at all |
| Soundtoys Little AlterBoy | Formant and pitch shifting, hard-tune robot, drive | One voice, no harmony |
| Allen & Heath Auto-Key harmoniser (hardware) | Detects the **key** from a polyphonic sidechain | Key only (not chords), hardware only |

None of the software harmonizers reads chords from the instrumental. The only sidechain key detection on the market is in console hardware.

## 3. What Siren does better

| Idea | Competitors | Siren |
|---|---|---|
| Where the harmony comes from | A key you set, or MIDI you play | **Beat mode:** route the beat into Siren's sidechain. Siren hears the chord under every word and harmonizes to it. It uses chord tones on chord tones and the song's key on passing notes. |
| Detection lag | Not applicable | **Chord Map:** while the song plays, Siren writes the chords it hears onto the song timeline (host position). On the next pass it reads the map slightly ahead. Harmonies change exactly on the chord, with zero detection lag. The map is saved with the session. |
| Key changes | Split the vocal across tracks | The map and live listening follow the song through key changes. Key mode can also run on **Auto** (from the beat, or from the vocal when there is no beat). |
| Doubles vs harmonies | Separate plugins | **One stack:** 4 harmony voices, each with a Choir copy count, plus 2 natural doubles, plus the Siren layer |
| Wide intervals | Sound processed (Waves) | TD-PSOLA keeps the voice's formants by construction. Each voice has its own Formant control, and a per-voice Tightness keeps or drops the singer's own vibrato. |
| The "haunted" sound | Needs a separate reverb and pitch chain | **Siren layer:** a voice an octave (or a fifth) above, with raised formants and breath, singing into its own modulated FDN space (**Veil**). The harmony stack can also be sent into the Veil (**Haunt**). |
| Hip-hop hooks | Generic presets | Factory arrangements: Thirds, Triad Stack, Power Fifths, Octaves, Gospel Spread, Open Choir, Dark Low and more. Presets are built for hooks, ad-libs and choruses. |
| Standalone | Plugin only | The standalone app has **two** drop zones: a vocal (the input) and a beat (the sidechain, also heard). You can try Beat mode with no DAW. |
| Price model | Subscription (Antares, Nectar) | Perpetual, part of the LowKei family |

## 4. Engine architecture

```
                     +----------------------- dry (aligned, latency-compensated) ---------------------+
vocal in -> Input -> mono -> PitchDetector (YIN, ~12 kHz) -> pitch track -> Lead note (hysteresis)    |
                         \-> ring buffer -> pitch marks (one per glottal pulse)                        |
sidechain (beat) -> ChordListener (FFT chroma, bass chroma, tuning) -> chord + key --+                 |
host position -----> ChordMap (learn / read ahead) ----------------------------------+                 |
MIDI notes ------------------------------------------------------------------------- +-> HarmonyBrain   |
                                                                                         |  target notes |
     TD-PSOLA voices:  4 harmonies (x Choir 1..3), 2 doubles, Siren voice  <-------------+               |
        harmonies + doubles -> Stack bus (Low Cut, Air, Glue, Width, Level) --+                          |
        Siren voice + Haunt send -> Veil (FDN, modulated) -> Siren level -----+-> wet                    |
   dry vocal + wet -> Mix law -> Output -> Bypass -> Heat Shield  <------------------------------------------+
```

- **Pitch tracking:** Lodestone's detector, a decimated YIN with full-rate refinement and an octave-jump guard. Building Siren found an octave-low lock at 88.2 kHz (a near-tie at a note's onset, then held by the guard); Siren's copy fixes it, and the fix is worth porting back to Lodestone. It has five ranges (Soprano, Alto/Tenor, Low Male, Rap/Spoken, Instrument) and a Sensitivity control.
- **Voices:** TD-PSOLA. Two-period Hann grains are cut on each glottal pulse and re-spaced at the new period. Formants stay put. Reading a grain faster or slower moves the formants on purpose (the Formant control). Unvoiced sounds (s, t, breaths) are not pitched; a harmony is gated by the voiced envelope, so consonants never "sing".
- **Lead note:** the input pitch is rounded to a note with hysteresis (±0.7 semitone), so vibrato never flips the harmony.
- **Tightness:** each harmony = target note + (1 − Tightness) × (the singer's deviation from the lead note). At 0 the harmonies keep every scoop and vibrato of the singer. At 100% they sit exactly on the note.
- **Glide:** the interval to a new harmony note glides (Glide ms). A first entry never glides from far away.
- **Humanize:** per-voice seeded drifts in timing (4–30 ms), pitch (±12 cents) and level. **Choir** adds up to two extra copies of each harmony with their own drifts and spread.
- **Doubles:** two takes, early and late (Delay), sharp and flat (Detune), panned by Spread, with Humanize drift.
- **Siren voice:** the lead's pitch plus the Siren interval (Octave Up, Fifth Up, Octave + Fifth, Two Octaves, Octave Down). Formant is raised by Siren Air, a breathy high-pass is added, and it drifts slowly (Siren Drift).
- **Veil:** the Breakwater FDN (16 lines, Hadamard, Jot decay) behind four input diffusers. Decay runs from 1 to 20 s. Modulation is heavy, and there is a pre-delay of 40 ms. It hears the Siren voice and the Haunt send from the stack.
- **Stack bus:** Low Cut, Air (a high shelf), Glue (a peak compressor with gentle make-up), Width (mid/side), Stack Level.
- **Mix law** (the family's): the dry vocal stays at full level up to 50% and the stack reaches full level at 50%, so 50% is the whole vocal plus the whole stack and 100% is the stack alone (a harmony bus).
- **Sound changes:** preset, program, A/B, Ripple and state loads go through the family **SoundChangeGate**. The output fades to the aligned dry signal, every new setting is taken at once, voices and glides snap, and the new sound fades in. This is the Vessel/Starfire fade-to-dry fix. There is no static on loops, presets or knob jumps.
- **Determinism:** humanize and drift are seeded hashes. The voices restart on transport start. `-ffp-contract=off`. Playback equals bounce.

### Chord Listener

- The sidechain mono sum is low-passed and decimated to ~12 kHz. A 4096-point Hann FFT (341 ms) runs every 512 samples (43 ms).
- Spectral peaks from 55 Hz to 2 kHz are mapped to a 12-bin **chroma**, with parabolic peak interpolation and a running **tuning estimate**, so a sample that sits off A440 still reads right. Peaks from 40 to 260 Hz form a separate **bass chroma**.
- **Templates:** major, minor, 7, maj7, m7, sus2, sus4, dim and power (5), on 12 roots (108 chords). The score is cosine similarity with weighted templates, plus a bass-root bonus and a small simplicity prior that prefers triads unless the 7th is really there.
- **Hysteresis** (the Ear control: Fast, Normal or Steady): a new chord must win for 2, 3 or 6 frames in a row. In silence the last chord is held for 2 s, then the result is "no chord".
- **Key:** Krumhansl-Kessler major and minor profiles against a long (~10 s) chroma, plus the chords in the map.
- **Lag:** about 0.3 s when live. This is the main technical risk, and the Chord Map is the answer to it (below).

### Chord Map

- The map is the song timeline in 16th-note slots (up to 4096 bars). Each slot keeps a chord and a vote count. A pass that agrees adds a vote. A pass that disagrees removes one, and only replaces the chord once the votes reach zero. Several passes therefore settle on the right chord.
- **Learning:** a confident live chord is written to the slot of the song position it describes. That is the current position minus the detection lag, so the map lines up with the music, not with the delay.
- **Reading:** at the vocal's own song position, plus 1/32 note of lookahead. A filled slot wins over live listening.
- **Modes:** Learn + Use (default), Live Only, Locked (use the map, never change it). There is a **Clear** action. The map is saved in the session state and is not part of presets.
- Without a host transport (the standalone app, or the host stopped), only live listening is used.

### HarmonyBrain (note choice)

Each voice has an **Interval**: 3rd, 4th, 5th, 6th, Octave, 10th or Octave + 5th, up or down. In Fixed mode each voice uses its own Shift in semitones.

| Follow | How a voice's note is chosen |
|---|---|
| **Beat** | If the lead note is a chord tone: the chord tone in the interval's direction that is nearest to the interval's natural size. An octave is always the octave. If the lead is a passing note: scale steps in the song's key (detected). With no chord and no key: the Key mode settings. |
| **Key** | Scale steps in Key (Auto, or C to B) and Scale (Major, Minor, Harmonic Minor, Dorian, Mixolydian, Major Pentatonic, Minor Pentatonic, Blues). A lead note outside the scale is snapped first. |
| **MIDI Chord** | Like Beat, but the chord is the MIDI notes being held (any channel). |
| **MIDI Notes** | Each voice sings one held note exactly, lowest note to voice 1. Voices without a note are silent. |
| **Fixed** | The lead plus each voice's Shift (−24 to +24 semitones), in parallel |

Two voices never sing the same note. A duplicate moves one more chord or scale step in its own direction.

## 5. Controls

| Section | Controls |
|---|---|
| Harmony | Follow (Beat, Key, MIDI Chord, MIDI Notes, Fixed), Key (Auto, C to B), Scale, Arrangement (Custom or 9 factory voicings), Voices (1 to 4), Tightness, Glide, Ear (Fast, Normal, Steady), Chord Map (Learn + Use, Live Only, Locked) |
| Voice 1–4 | Interval, Shift (Fixed mode), Level, Pan, Formant, Mute |
| Ensemble | Humanize, Choir |
| Double | Double (level), Detune, Delay, Spread |
| Siren | Siren (level), Siren Pitch, Air, Drift, Space (Veil decay), Haunt (stack send) |
| Stack | Stack Level, Low Cut, Air, Glue, Width |
| Global | Input (into the voices), Output, Mix (50% = full vocal + full stack, 100% = stack only), Range, Sensitivity, Variation (seed), Heat Shield, Bypass. Latency (Live 3 ms or Studio 15 ms) is a session setting in the Settings menu, because the host must be told when it changes. |

**Arrangement** chooses the four voices' intervals in one move: Thirds Up, Thirds Down, Triad Stack, Power Fifths, Octaves, Gospel Spread, Open Choir, Dark Low and Sky High. Custom uses each voice's own Interval. **Voices** sets how many are singing.

**Easy view:** presets and A/B, the Siren Song display, Follow, Key, Scale, Arrangement, Voices, Stack, Double, Siren, Character (stack formant), Width, Humanize and Mix.
**Pro view:** every control in its own panel, the four voice strips, the Chord Map lane and meters.

## 6. UI

- A **1280 × 820 canvas** scaled 50% to 200% at a fixed aspect, as in the rest of the family. Light and dark themes follow the OS. The displays stay dark. Secondary text is never lighter than gray-700 on light panels.
- **Siren Song display** (the hero): a dark sea at night. The lead note is a bright moon on a vertical pitch staff. Each harmony voice is a glowing light at its real pitch, placed by its pan and sized by its level. The doubles shimmer beside the lead, and the Siren voice rises as a wisp above with the Veil's mist around it. Lights fade with the voiced envelope, so you see exactly what Siren is singing.
- **Chord ribbon** (under the display): the chord Siren is using now (large), its source (Beat, Map, MIDI or Key), the detected key, the tuning offset, and a hint when Beat mode has no sidechain signal ("Route your beat into Siren's sidechain").
- **Chord Map lane** (Pro): the learned chords around the playhead (±4 bars), with a Clear button and the map coverage in bars.
- Accent colours: harmony sea-teal, double pearl, siren violet, stack amber.

## 7. Shared LowKei infrastructure (from Breakwater 1.0.0)

The following are reused from Breakwater 1.0.0:

- SoundChangeGate and StateGuard
- MidiLearn and PresetManager
- A/B with morph, and the Ripple randomizer
- Mix Lock
- the audition player
- Heat Shield
- the FDN (as the Veil)
- the LookAndFeel and controls
- the CI validators (pluginval 10, Steinberg validator, CLAP validator)
- the Inno Setup installer
- the **self-tagging release**: bump `project(Siren VERSION x.y.z)`, merge to `main`, and CI tags and publishes

Lodestone's PitchDetector and TD-PSOLA voice engine are ported in as the Siren core.

## 8. Failure modes flagged before the build

| Risk | Mitigation |
|---|---|
| **Chord detection from a full mix is unreliable** (drums, vocals and bass in the sidechain) | Peak-picked chroma (drums are not peaks), separate bass chroma, tuning estimate, a simplicity prior and hysteresis. Passing notes use the key, not the chord. The Chord Map learns over several passes and votes. Key, MIDI Chord and Fixed modes are always there as fallbacks. Tested on synthetic progressions with drums and noise on top. |
| **Detection lag** (~0.3 s live) | The Chord Map reads ahead after the first pass. In Live Only mode the lag is documented. |
| **Hosts without a sidechain, or Serato routing** | Beat mode falls back to Key: Auto (from the vocal) and says so on screen. MIDI Chord is the alternative. The standalone app has its own beat slot. |
| **PSOLA artifacts on wide intervals or fast singing** | Glottal-pulse-locked marks, a voiced gate, a formant per voice, Tightness, and Choir for smearing |
| **CPU** (up to 4 × 3 + 2 + 1 = 15 voices) | Grains are cheap (about 2 reads per output sample per voice). One FFT every 43 ms. Measured: about 7% of one core at the heaviest setting (48 kHz). |
| **Scope creep** (per-voice outputs, MPE, vocoder, lead tuning) | Out of v1 (see section 9). Lead tuning stays Lodestone's job. |
| **Clicks on preset, A/B, loop and knob jumps** | SoundChangeGate fade-to-dry, glided formants and levels, and a stress test of chained random changes |
| **Playback differs from bounce** | Seeded drifts, restart on transport start, bit-exact test across block sizes |

## 9. Out of scope for v1

- Per-voice output buses
- MPE
- Vocoder and lead pitch correction (use Lodestone)
- macOS
- Code signing (deferred family-wide)

## 10. 1.1.0 "Beat Link"

**Problem.** Siren's headline features (Beat mode and the Chord Map) need the beat. 1.0.1 confirmed that Serato Studio, the family's first test host, cannot feed a plug-in's sidechain, so there Siren could only follow the vocal's key.

**Answer.** A companion plug-in, **Siren Link**, sits on the beat and shares it with every Siren in the session. There is no routing, and nothing about the sidechain changes.

```
beat track:  Siren Link --(pass-through, 0 latency)--> out
                 |  0.5 * (L + R), the engine's own sidechain mono
                 v
   shared memory "Local\LowKeiSirenBeatLink.v1": 4 channels x
   { owner id, heartbeat, write index, rate, peak, 8 reader heartbeats, 131072-sample ring }
                 |
vocal track: Siren --(Beat Link reader, paced to its own block)--> SirenEngine sidechain input
```

| Decision | Why |
|---|---|
| A separate plug-in, not a mode of Siren | It is loaded by name from the host's list, with no switch to find. It has zero latency (Siren reports 15 ms). It carries no voices and costs no CPU on the beat track. |
| OS shared memory, not a static in the DLL | It works whether the host runs plug-ins in one process or in several (FL Studio's bridged mode, sandboxed hosts), and the two plug-ins are separate DLLs anyway. |
| Full-rate mono audio, not chords | Siren runs its own listener, so Ear, tuning, lag compensation and the Chord Map all work exactly as with a routed beat. This was tested bit for bit: a linked beat and a routed beat give identical output for all 31 presets. |
| Priority: routed sidechain with sound, then Link, then the key | FL Studio users who route the beat see no change. A sidechain keeps charge through 1 s of quiet (a breakdown), so short gaps never hand over. |
| One sender per channel; a silent owner frees the channel after 1 s | Two beats mixed into one listener would read as nonsense chords. A removed or crashed Siren Link never blocks a channel for long. |
| A sender stops counting after 250 ms without a write | Siren never follows a stale beat. |
| The reader is paced: n samples per block, backlog capped at n + max(2048, 2n) | Hosts process tracks in any order and at different block sizes. Latency stays at about a block, and a late block leaves a short gap that the 341 ms analysis window does not notice. |
| Lock-free `std::atomic_ref` on the mapped region; zero-filled memory is a valid empty state | It is real-time safe on both sides, and there is no initialisation race between processes. A layout change gets a new region name. |
| In Siren the channel is a session setting (default 1), not a parameter | Presets must not move it, and Serato lists every parameter as automation. |
| In Siren Link the channel (Off, 1 to 4) is its one parameter | Off frees the channel without removing the plug-in (a deck going out of a transition). A plug-in with no parameters trips a divide-by-zero bug in clap-validator 0.4.1. After a state load it asks the host to re-read its parameter values, as Siren does. |

**Failure modes, flagged before the build.**
- **Shared memory refused** (security software): Siren Link says so, and routing still works.
- **Two sessions or hosts at once:** they share channels in the same Windows session. Use another channel. Two sessions at different sample rates are told apart: a reader at another rate does not listen and says so.
- **The Chord Map in Serato** needs the host to report song position. The Host readout shows whether it does. Live chord-following works either way.
- **Siren Link has no Easy/Pro views:** it has nothing to set beyond the channel. This is a deliberate exception to the family standard.

**Out of scope for 1.1:** sending chords or keys from other plug-ins, network links between computers, and a Siren Link standalone app.

## 11. 1.1.1: drums are not chords

**What the Serato capture showed.** Siren was on an Instrument Deck (a synth lead in C minor) with the Drum Deck on its sidechain. The listener read chords (F5, D7, Esus2, Eb5), a key and a tuning of -43 cents from the drums. The voice engine places the lead on the beat's tuning grid, so an in-tune C4 sat at +44 cents on that grid and flipped to C# with vibrato. It then harmonized C# (an F# over C minor) and pulled every voice toward the drums' false grid, which left voices about a quarter-tone off. This was reproduced in the engine with synthetic drums whose bodies sit off the A440 grid: at +-45 cents the lead was misread as B3.

**Gate.** Each analysis frame gets two scores; the larger counts:

| Cue | Measures | Fails on |
|---|---|---|
| Grid coherence | How well the peaks' offsets from the semitone grid agree (circular mean length), discounted below 6 peaks | Vibrato: its sidebands sit off the grid |
| Stationarity | Share of peak weight found at the same bin, within 1.5 dB, one hop earlier | Staccato lines, whose notes stop within a window |

Drums fail both: as the 341 ms window slides over a short hit, its peak rises and falls, and its few partials sit at unrelated offsets. A ~1 s average with hysteresis (on above 0.55, off below 0.45) decides **tonal**. Measured averages: drums alone 0.11 to 0.35; chords, chords with drums, a -43 cent beat, supersaw (+-25 cents), vibrato (+-30 cents), lo-fi wow and a staccato saw line 0.58 to 0.99.

**When it is not tonal:** no chord, no key and no Chord Map learning, and the engine applies no tuning. Beat mode follows the vocal's key and the screen says so. The tuning learns only from frames with grid coherence of 0.6 or more, which also ends a +36 cent false tuning from vibrato pads (present since 1.0).

**Priority.** The plug-in probes the host sidechain with its own listener. A sidechain that sounds but has no notes does not outrank a playing Siren Link, and the Host readout says why.

**Considered and dropped:** a separate output ceiling. Heat Shield, on by default, is already a -0.3 dBFS lookahead limiter, so the clipping in the capture came from the effects after Siren.

**Known limit (pre-existing, for a later release):** chord reading on heavy vibrato (+-30 cents) is unreliable; the gate keeps it tonal and stops the false tuning, but the chords it reads can be wrong.

## 12. 1.1.2: no more crackle

**Report.** Crackle on an instrument and on samples, when notes were added or removed, and while cycling presets.

**Reproduced first.** Test material stops at 5.5 kHz and the voices shift by less than an octave, so energy above 12 kHz in the stack measures artefacts alone. A counter in the voice engine logged every grain whose window started above zero.

| Material (stack only) | Input above 12 kHz | 1.1.1 | 1.1.2 |
|---|---|---|---|
| Synth chords, notes coming and going (Key) | -93 dB | -55 dB, 106 cut grains | -92 dB, none |
| Same, MIDI Notes, notes added and removed every 300 ms | -93 dB | -56 dB | -92 dB |
| Supersaw lead with glides and gaps | -74 dB | -67 dB | -74 dB |
| Plug-in, cycling all presets every 250 ms over chords | -93 dB | -76 dB | -84 dB (the rest is octave-up presets) |

**Cause 1: cut grains.** TD-PSOLA emits a grain once its start reaches the output. Its half-width is the period (divided by the formant read rate). When the period grows suddenly (note onsets, chord changes, any sound with more than one note, the formant snap at a preset change), the next grain's start already lies in the past, and the window used to begin half-way up: a step in every harmony voice at once. **Fix:** the rising half is squeezed into the time left before the grain's centre, so grain timing is kept; when that is under 1.5 ms (which would click by itself), the grain waits until it has 1.5 ms of room. A voice that is only just entering (still silent) keeps its timing.

**Cause 2: voicing flicker.** On chords and full samples the tracker alternates voiced and unvoiced readings, which gated the harmonies every few milliseconds (198 flips in 8 s of chords). **Fix:** an unvoiced reading within 50 ms of the last voiced one, at more than 35% of its level, keeps the last period and pitch. Rests and consonants drop in level, so notes still end on time (the stack over a following "s" rises by 1.1 dB).

**Sound.** The long-term spectra of the 31 factory presets move by 0.4 dB at most, levels by 0.14 dB at most. Only Played Harmony and Vocal Keys (no MIDI in the render, so no harmony) stay bit for bit: after a former click, grains are timed slightly differently.

**Considered and dropped:** a second pitch tracker for polyphonic input (a harmonizer follows one line; chords will always give it a single, sometimes changing, note), and a longer bridge (80 ms cut the chops further but lets harmonies hum longer into consonants).


## 13. 1.2.0: Motion

**Scope** (chosen by Carlito): Pulse step gate, Undertone bass voice, Echo Throws, Hold (freeze), a preset pack, the deep-vibrato chord fix, smooth voice leading, per-voice outputs. UI: a second Pro page (VOICES / MOTION), a Pulse lane per voice (5 × 16), Hold as a latching button plus MIDI, outputs for the voices and layers with the main output left as the mix, a compact strip in the Easy view, Throws automatic at phrase ends plus a button.

**Rule kept: an old session sounds the same.** Every feature starts off. The stack is still summed exactly as in 1.1; per-voice group sums are kept beside it and a feature subtracts a group from the stack only while it is active (Pulse on, Hold above 0, an output routed). The Undertone is appended after the 1.1 voices, so the drift and humanize seeds of the old voices do not move. 23 parameters are appended after the 59 of 1.1 (82 in all). The 31 1.1 presets render bit for bit as in 1.1.2, through the sidechain and through Siren Link. The 8 new presets come after them, so a host's saved program numbers still point at the same presets.

**Pulse.** 5 lanes (Voice 1 to 4, Undertone) × 16 steps, each 0 to 1. Rates of 2, 4, 6 or 8 steps per beat; Swing delays odd steps by up to a third of a step; a one-pole Smooth (1 to 60 ms) and Depth. The position is the host's ppq **minus Siren's latency**, so the gate lands on the beat the listener hears, not the one being processed. With the transport stopped it free-runs at the last tempo (the shared TransportClock), so it can be auditioned. Measured: 86 dB between an open and a closed step, Depth 0 bit-exact, swing shifts the second step, results independent of the block size within the host's ppq rounding.

**Hold.** A 1.5 s ring of the stack; on engage the loudest 400 ms is captured and played by four 90 ms Hann grains at random positions (normalised for equal power), with an 80 ms fade in and out. The lead keeps going on top. The parameter latches; MIDI C0 toggles it from the message thread so hosts record it like a click. Presets never change it (a performance control, like THROW).

**Undertone.** HarmonyBrain::undertone: the chord root (Beat, MIDI Chord), the lowest held note (MIDI Notes), the key's tonic (Key), the base note otherwise, placed 9 semitones below to 2 above the lead minus 12 or 24. It glides and gates like a harmony.

**Throws.** A phrase detector (voiced for at least 200 ms, then unvoiced for 90 ms) or THROW / MIDI D0 copies the last 1/16, 1/8 or 1/4 beat of the stack sends into an 8 s delay at the chosen time, with feedback through a 1.5 to 12 kHz low-pass and a 180 Hz high-pass, optionally ping-pong. Measured: the echo arrives at the quarter note with nothing before it; the second repeat is 7 dB lower at 45% feedback.

**Per-voice outputs.** Seven optional output buses (Voice 1 to 4, Undertone, Double, Siren), off by default, mono or stereo. With Multi-Out on, each enabled bus gets its group after Wet, Output and the sound-change fade, delayed by the Heat Shield's lookahead so it lines up with the main out, and the group is removed from the main mix. Measured: main + Voice 1 output = the full mix (residual 0.1%).

**Deep vibrato (the chord listener).** 1.1.2 lost the chord on deep vibrato pads: ±50 cents was right 9% of the time, ±60 cents never. Cause: a deep vibrato smears each partial into a pair of peaks about a semitone apart that straddle the tuning grid and swap from frame to frame, so the chroma sees two neighbouring notes. **Fix:** each frame scores the share of peak energy in such straddling pairs; above 0.14 (off below 0.07) the listener switches to a vibrato mode that freezes the tuning (restoring the last clean tuning) and reads notes from a 10-cent histogram smoothed over ±15 bins by its summits. Measured: ±30, ±50 and ±60 cents all 100% right, tuning stays at 0; ±80 cents 72% (was 0%); ±100 cents is still beyond it. **Note:** part of the old design note's "known limit" was the test signal, whose vibrato was not phase-integrated; the DSP tests now integrate it.

**Smooth voice leading: built, measured, dropped.** The idea: pick each harmony's chord tone to move the least from its last note. Over 64 chord changes it moved the voices 1090 semitones against 1034 without it, and on progressions with a held lead it chose the same notes. Siren's harmonies are already intervals from the lead, so they inherit the lead's smooth line; minimising motion fights that and pulls voices off their arrangement. The parameter, code and test were removed before release.

**Considered and dropped:** a separate output for the Pulse-gated stack (the per-voice outputs already carry the gated voices), and freezing the lead with Hold (it would no longer follow the singer).

## 14. 1.3.0: Arp, Vocoder, MIDI out, Undo

**Scope** (chosen by Carlito): Harmony Arp, MIDI out of the harmonies, a Vocoder voice, a formant shift by voice position, Undo/Redo, preset search and favourites, a randomiser with locks, and a preset pack. UI: Arp as a Pulse mode, the Vocoder in a MOTION page panel, Undo/Redo and the browser in the header, randomising sound only with section locks, MIDI out as a switch plus a channel, one Auto Formant knob, 8 presets. **Randomise already existed as Ripple** (with locks), so Ripple was extended instead of adding a second button: a lockable Motion section.

**Rule kept: an old session sounds the same.** Every new parameter starts off. The Vocoder is a sixth Pulse lane that is not part of the 1.1 stack: while it is off its lane is not even visited, so the 1.2 sums are untouched (adding a zero would turn a -0 into +0 and break the bit-for-bit check). Auto Formant at 0 adds nothing. 12 parameters are appended (version 3; 94 in all). The 39 1.2.0 presets render bit for bit as in 1.2.0, through the sidechain and through Siren Link; the 8 new ones come after them.

**Arp.** PulseGate's harmony lanes switch from "each lane gates its voice" to "one voice per step", chosen from the voices that sing (in the Arrangement, not muted, level above 0), sorted by their current pitch for Up and Down. The step is counted from the song start, so the arp is the same on every playback and bounce. Random shuffles each cycle of N steps from the cycle number and swaps the first two when a cycle would start on the voice the last one ended on (for two voices it alternates). Arp Gate shortens each note within its step (swing-aware). The lanes still apply: a closed step is a rest. Measured: Up, Down, Up-Down and Played give exactly the expected notes, Random never repeats and is identical at block sizes 128 and 256, Gate 50% leaves -64 dB in the second half of each step.

**Vocoder.** The modulator is the latency-aligned dry voice; the carrier plays the lead's pitch and every singing harmony's pitch (glided over 12 ms). 8 to 32 RBJ band-passes, log-spaced 120 Hz to 7.5 kHz, with Q set by the band spacing; each carrier band is divided by its own envelope before the voice's envelope is applied, so the output has the voice's spectrum whatever the carrier. Four low-passes at 8.5 kHz stop the carrier's top leaking through the band skirts (a Saw is bright to 24 kHz): without them the preset-cycling crackle test measured -63 dB above 12 kHz on band-limited input; with them -76 to -80 dB, within the range of the octave-up presets. Sibilance adds the voice above 5 kHz. Measured: the lead's C4 to the cent with no harmonies, -0.2 dB against the voice (Saw, 16 bands), C4 +102 dB when added to a 5th-up stack, every band count within 4 dB, silence when the voice stops.

**Auto Formant.** Each voice's formant moves by a quarter of its interval from the lead (an octave: 3 semitones at 100%), limited to ±6. Measuring it needed care: with the standard narrow-formant test voice, a formant shift sometimes lowered the measured brightness, because the harmonics hit or missed the narrow peaks. A broad-formant C3 voice gives a steady measure (every interval: −3, 0, +3 semitones in order), and on it Auto Formant moves an octave up from 0.622 to 0.685 and an octave down from 0.626 to 0.562, with the pitch unchanged.

**MIDI out.** The engine decides notes on its 32-sample control grid: a harmony's (or the Undertone's) note sounds when it has a note, a level above 0.02, the Pulse gate is above half, and the lead is singing (voiced envelope above 0.3 to start, below 0.1 to stop, so consonants do not retrigger notes). Events wait in a ring for the latency, so they go out with the audio they belong to (measured: 3.8 ms ahead of the first audible harmony). Each note-off uses the channel its note-on used. While Hold freezes, the notes hold. MIDI out and its channel are setup parameters (presets, A/B, Ripple and Undo leave them alone). The VST3 and CLAP now declare a MIDI output; when MIDI out is off nothing is sent, including the input.

**Undo / Redo.** A snapshot is every sound parameter plus the Pulse pattern. A step opens on the first gesture begin from the message thread (a knob, button or menu in Siren's editor or a generic host editor) and closes when the last gesture ends; presets, A/B, morph drags, Ripple, Pulse pattern choices and grid edits open explicit steps. Automation sends no gestures, so it is never a step. 100 steps are kept; a session load (any thread) marks the history stale and the next message-thread use clears it. A snapshot that differs in more than two parameters is applied through the sound-change fade.

**Preset browser.** A CallOutBox from the preset name: search by name or category, a star per preset, a STARRED filter, SAVE and OPEN FOLDER. Favourites are keys ("factory:Category/Name", "user:File") in Favourites.txt beside the user presets.

**Not testable here:** MIDI out routing inside FL Studio itself (the plug-in side is tested: events, timing, channels, note endings), and Ableton's refusal to route MIDI from audio effects, which is a host limit.
