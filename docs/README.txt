LowKei Siren — User Guide

Siren turns one vocal into a stack: up to four harmony voices, two natural doubles and a haunted
"siren" voice. It is the harmonizer that listens to the beat. Put Siren Link on your instrumental
(or route it into Siren's sidechain) and the harmonies follow the chord under every word. You never
set a key or program a chord track.

Siren runs as VST3 and CLAP in any Windows DAW (Serato Studio, FL Studio, Ableton Live, Bitwig,
Reaper and others), and as a standalone app.

----------------------------------------------------------------------------------------------------

Installing

1.  Run Siren-1.1.2-Windows-Setup.exe.
2.  Pick VST3 and CLAP plug-ins and standalone app (the default) or Plug-ins only.
3.  Rescan plug-ins in your DAW. Siren and Siren Link are listed under the vendor LowKei Audio.

  Format       Installed to
  ------------ -------------------------------------------------------------------
  VST3         C:\Program Files\Common Files\VST3\Siren.vst3 and Siren Link.vst3
  CLAP         C:\Program Files\Common Files\CLAP\Siren.clap and Siren Link.clap
  Standalone   C:\Program Files\LowKei\Siren\Siren.exe

The installer is not code-signed yet, so Windows SmartScreen may warn you. Click More info, then Run
anyway.

----------------------------------------------------------------------------------------------------

Quick start

1.  Put Siren on your vocal track (an insert).
2.  Give Siren the beat: put Siren Link on the beat's track (any DAW, no routing), or route the beat
    into Siren's sidechain (see below). The chord ribbon under the display shows the chord Siren
    hears.
3.  Pick an Arrangement (Thirds Up is the default) and how many Voices sing.
4.  Sing, or play the vocal. Every voice Siren adds lights up on the Siren Song display.
5.  Add Double for width, Siren for the haunted layer, and set Mix (50% = the full vocal plus the
    full stack).

Siren Link: the beat without routing

Siren Link is a small companion plug-in, installed with Siren. Load it on the track that plays the
chords: the full beat, or the part with the keys, the chord sample or the bass. Drums alone have no
notes to follow. The beat passes through untouched, with no delay, and every Siren in the session
hears it.

-   Both use Link channel 1 unless you change it. For a second beat in the same session, set that
    Siren Link and its Sirens to another channel (Siren: Settings > Beat Link; Siren Link: its
    channel buttons).
-   Siren Link's screen shows whether it is sending, how many Sirens are listening, the beat's level
    and the chord it hears.
-   OFF stops sharing that beat without removing Siren Link. Two decks in a transition: switch the
    one going out to Off, and the other Siren Link takes over the channel.
-   Siren's chord screen says Beat from Siren Link 1 while it follows it.
-   If the beat is also routed into Siren's sidechain, the sidechain comes first while it plays.
    Siren Link takes over after one second of silence on the sidechain, or at once if the sidechain
    carries drums only.
-   Do not put Siren Link on the master: it would hear the vocal and Siren's own harmonies.

Routing the beat into the sidechain

  DAW            How
  -------------- ---------------------------------------------------------------------------------------------------------------------------------------------------------------------
  FL Studio      Route the beat's mixer track to the vocal's track with Sidechain to this track. Then, in Siren's wrapper (cog > Processing), set the sidechain input to that track.
  Ableton Live   Show Siren's device I/O (the triangle in the title bar). Set Sidechain to the beat's track.
  Reaper         On the vocal track, open the plug-in pin connector and send a second track (the beat) to inputs 3/4.

With no beat (no sidechain and no Siren Link), Beat mode still works: Siren uses the key it hears in
the vocal. The ribbon tells you this.

Drums only. A beat with no notes (a drum kit alone) has no chords to follow. Siren notices this,
follows the key it hears in the vocal instead, and the chord screen says Drums only. Give Siren the
part that plays the chords.

Serato Studio

In Serato Studio, plug-ins go in the FX slots of a track: an Audio Track, a Sample, Drum, Instrument
or Plugin Deck, or the Master track (select it, then Show FX Panel).

1.  Put Siren in an FX slot of what you want harmonized: the vocal's Audio Track, or an Instrument
    or Sample Deck. Set Follow to Beat.
2.  Put Siren Link in an FX slot of the deck or Audio Track that plays the chords: an Instrument
    Deck with keys or pads, a Sample Deck with a chord sample, or the Audio Track with the full
    beat. Not the Drum Deck alone, and not the Master track.
3.  Press play. Siren follows the chords, and the chord screen says Beat from Siren Link 1.

If you route a deck into Siren's sidechain instead, choose the deck that plays the chords. With only
the Drum Deck on the sidechain, Siren follows the vocal's key and the chord screen says Drums only.

-   The Chord Map needs Serato to report the song position to plug-ins. Settings > Host readout
    shows whether it does (Play position from host). Live chord-following works either way.
-   Without Siren Link, Beat mode follows the key it hears in the vocal. For an exact key from the
    first note, set Key (and Scale) in the Harmony panel.
-   Serato Studio sends no MIDI to effects, so MIDI Chord and MIDI Notes have nothing to follow
    there: use Beat or Key.
-   Settings > Host readout shows what Serato sends Siren, including a Beat Link line. COPY REPORT
    copies it for a support message.

----------------------------------------------------------------------------------------------------

Where the harmony comes from (Follow)

  Follow       What the voices sing
  ------------ -----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  Beat         The chord the beat plays right now. On a chord tone, each voice takes the nearest chord tone in its direction. On a passing note, each voice takes scale steps in the song's key.
  Key          Scale steps in a key: Auto, or a key and scale you set
  MIDI Chord   Like Beat, but the chord is the one you hold on MIDI (any channel)
  MIDI Notes   Each voice sings exactly one held note, lowest note first
  Fixed        Parallel: each voice sings its own Shift in semitones

The Chord Map (Beat mode)

Hearing a chord takes about a third of a second. On the first play of a song, Siren writes the
chords it hears onto the song's timeline, at the bar and beat where they happen. From the second
play on, it reads that map slightly ahead, so harmonies change exactly on the chord. Each pass
votes, so one bad reading never spoils a chord that earlier passes confirmed. The map is saved with
your session; presets never touch it.

  Chord Map               Behaviour
  ----------------------- ------------------------------------------------------------
  Learn + Use (default)   Learns while playing, reads ahead where it knows the chord
  Live Only               Ignores the map (always reacts to what it hears)
  Locked                  Uses the map but never changes it

Clear it from Settings > Clear the Chord Map, or with the CLEAR button in the Pro view.

Ear sets how quickly Siren accepts a new live chord. Fast follows quick changes. Steady ignores
melody notes in the beat.

----------------------------------------------------------------------------------------------------

The stack

  Section              Controls
  -------------------- ------------------------------------------------------------------------------------
  Harmony              Follow, Key, Scale, Arrangement, Voices (1 to 4), Tightness, Glide, Ear, Chord Map
  Voice 1 to 4 (Pro)   Interval (Arrangement: Custom), Shift (Fixed mode), Level, Pan, Formant, Mute
  Ensemble             Humanize, Choir, Character, Auto Formant (1.3.0)
  Double               Double (level), Detune, Delay, Spread
  Siren                Siren (level), Siren Pitch, Air, Drift, Space, Haunt
  Stack                Stack (level), Low Cut, Air, Glue, Width
  Singer & Output      Range, Sensitivity, Input, Output, Mix, Heat Shield

-   Tightness: at 0 the harmonies keep every scoop and vibrato of the singer. At 100% they sit
    exactly on the note (robotic).
-   Glide: how quickly a voice moves to a new note.
-   Humanize: each voice drifts a little in timing, pitch and level, like a real backing singer.
-   Choir: up to two extra copies of every harmony voice, spread around it.
-   Character: moves the formants of the whole stack. Lower is deeper and bigger; higher is younger
    and brighter. It does not change the pitch.
-   Formant (per voice): the same for one voice.
-   Auto Formant (new in 1.3.0): makes each voice sound like a different singer. Voices above the
    lead get a lighter formant and voices below get a darker one, more the further each voice is
    from the lead (at 100%, an octave up is 3 semitones lighter). The Undertone follows it too. At
    0% nothing changes. Each voice's own Formant still adds on top.
-   Double: two extra takes of the lead, one early and flat and one late and sharp, panned apart.
-   Siren: a voice above the lead (an octave by default) with lifted formants, singing into its own
    long, moving space called the Veil. Haunt sends the harmony stack into the Veil as well.
-   Glue: gentle compression on the stack, so it sits together behind the lead.
-   Range and Sensitivity: setup for the pitch tracker. Pick the singer's range; raise Sensitivity
    for breathy or quiet takes. Presets never change them.
-   Input: level into the voices. The dry vocal is untouched.
-   Mix: 0% = the dry vocal only; 50% = the full vocal plus the full stack; 100% = the stack only
    (for a harmony bus).

Arrangements

  Arrangement     Voices 1 to 4
  --------------- ----------------------------------------------------
  Thirds Up       3rd up, 5th up, octave up, 3rd down
  Thirds Down     3rd down, 5th down, octave down, 3rd up
  Triad Stack     3rd up, 5th up, 3rd down, octave down
  Power Fifths    5th up, octave down, octave up, 4th down
  Octaves         octave up, octave down, 5th up, octave + 5th up
  Gospel Spread   3rd up, 6th up, 4th down, octave down
  Open Choir      5th down, 3rd up, 10th up, octave down
  Dark Low        octave down, 5th down, 3rd down, octave + 5th down
  Sky High        octave up, 10th up, 5th up, octave + 5th up
  Custom          each voice's own Interval

Voices keeps the first voices of the arrangement. For example, Voices 2 on Thirds Up is a third and
a fifth above.

----------------------------------------------------------------------------------------------------

Motion (new in 1.2.0)

Everything on this page starts off, so an old session sounds exactly as it did.

Pulse

A 16-step gate that plays in time with your song. Each harmony voice has its own lane, and so does
the Undertone, so voices can answer each other.

-   Click a step to open or close it. Drag a step up or down to set its level (0 to 100%).
-   Pattern: choose one of 8 patterns: Straight 8ths, 16th Stabs, Offbeat Chops, Trance Gate, Call &
    Answer, Ladder, Dotted Pump or Swell. Choosing a pattern switches Pulse on. Change any step and
    the menu says Custom.
-   Rate: the length of a step: 1/8, 1/16, 1/16 triplets or 1/32.
-   Swing: pushes every second step late.
-   Smooth: how quickly each step opens and closes (1 ms is a hard chop; 30 ms or more is a swell).
-   Depth: how far a closed step goes down (0% leaves the voices alone).
-   Gate / Arp (new in 1.3.0): Gate chops each voice by its own lane. Arp plays the harmony voices
    one at a time, one per step, so a held chord becomes a vocal arpeggio. The lanes still apply: a
    closed step is a rest for the voice whose turn it is. The Undertone and Vocoder lanes keep
    working as a gate.
-   Arp order: Up and Down go by pitch; Up-Down goes up and back without repeating the top or
    bottom; Random plays every voice once per cycle in a new order, never the same voice twice in a
    row (it is the same every time the song plays); Played goes Voice 1, 2, 3, 4.
-   Arp Gate: how long each arp note lasts within its step (100% is legato).
-   Two more patterns for the Arp: Every Step and Accent Arp.

The Vocoder has its own lane too (new in 1.3.0). Pulse locks to the host's tempo and play position
while the song plays. While the song is stopped it keeps running at the last tempo, so you can
audition it. It follows the beat you hear, not the beat Siren is processing, so the chops land on
time even with Siren's latency. Your custom pattern is saved with the session and with your presets.

Hold

Press HOLD while you sing to freeze the harmonies into a pad. Keep singing over it; press HOLD again
to let go. It fades in and out, so it never clicks.

-   Hold Level: how loud the frozen pad is.
-   MIDI: note C0 (MIDI note 24) toggles Hold, so you can play it from a pad or automate it on a
    MIDI clip. Presets never switch Hold on or off.

Undertone

A fifth voice one or two octaves under the lead, for a sub or bass part.

-   In Beat and MIDI Chord it sings the root of the chord. In MIDI Notes it sings the lowest held
    note. In Key it sings the key's tonic.
-   Undertone: its level. Octave: 1 or 2 octaves down. Formant: lower is darker and bigger.
-   It has its own Pulse lane and its own Throw send.

Throws

The last word of the stack echoes on its own, the classic "throw" effect.

-   AUTO: throws the last word every time you stop singing (after a phrase of at least 200 ms).
-   THROW (or MIDI note D0, number 26): throws the last word now.
-   Throw: the echo level. Time: 1/16 to 1/2, with dotted and triplet times. Word: how much of the
    end of the phrase is thrown (1/16, 1/8 or 1/4 of a beat).
-   Feedback: how many repeats. Tone: darker to brighter repeats. PING-PONG: repeats bounce left and
    right.
-   Voice 1 to 4 and the Undertone's Throw: how much of each voice is thrown.

Vocoder (new in 1.3.0)

A talkbox-style layer. An internal synth plays the chord Siren is singing (your lead note plus every
harmony that sings), and your voice shapes it, band by band.

-   Vocoder: its level (0% is off).
-   Carrier: the synth your voice shapes: Saw (bright), Square (hollow, like a talkbox) or Choir
    (three detuned voices with a slow vibrato).
-   Bands: 8, 16, 24 or 32. Fewer is smoother and more robotic; more is clearer.
-   Formant: up is smaller, down is bigger.
-   Sibilance: lets your consonants ("s", "t") through on top, so the words stay clear.
-   Throw: its send to the Throws.
-   It is part of the stack, so Stack, Low Cut, Air, Glue, Width, Hold and Pulse all apply to it.

MIDI out (new in 1.3.0)

Switch on MIDI OUT (in the Outputs panel or the Settings menu) and Siren sends the notes the
harmonies and the Undertone sing as MIDI, on the channel you choose. A synth playing them doubles
your harmonies. With Pulse or Arp on, every chop is a note. While Hold freezes the pad, the notes
hold too. Each note goes out with the audio it belongs to (Siren's latency is allowed for).

-   FL Studio: in Siren's wrapper, open the Processing tab (the gear), set MIDI output port to a
    number, then set the synth's MIDI input port to the same number.
-   Ableton Live cannot take MIDI out of an audio effect, so MIDI out does not work there.
-   Serato Studio ignores MIDI out.
-   MIDI out and its channel are routing, like Multi-Out: presets, A/B, Ripple and Undo never change
    them. When it is on, the MIDI that comes in to Siren is not passed on.

Per-voice outputs (Multi-Out)

Switch on Multi-Out (in the Outputs panel or the Settings menu) to send each layer to its own output
for separate mixing: Voice 1 to 4, Undertone, Double, Siren and (1.3.0) Vocoder. Each output you use
takes its layer out of the main mix, so nothing is heard twice. Outputs your DAW has not switched on
stay in the main mix. Multi-Out is saved with the session, not with presets.

-   FL Studio: in the plug-in's wrapper, open the Processing tab (the gear) and route Siren's extra
    outputs to mixer tracks.
-   Ableton Live: add an Audio track, set its Audio From to the Siren track and choose the output
    (for example "Voice 1").
-   Serato Studio uses the main output only; leave Multi-Out off there.

----------------------------------------------------------------------------------------------------

The two views

-   Easy: Follow, Key, Scale, Voices, Tightness, Choir and Humanize; the Siren Song display; the
    chord ribbon; the Arrangement grid; and the stack controls (Stack, Double, Siren, Character,
    Width, Space, Haunt, Air, Glue and Mix).
-   Easy also has a compact Motion strip under Harmony: the Pulse pattern, HOLD, Depth, Undertone
    and Throw.
-   Pro: every control, the four voice strips, the Chord Map lane around the playhead, and the
    meters. The VOICES / MOTION switch next to the chord ribbon changes the bottom half: VOICES
    shows the voice strips and the stack; MOTION shows Pulse (with Arp), Hold, the Vocoder, the
    Undertone, Throws and the outputs (Multi-Out and MIDI out).

On the Siren Song display, height is pitch. The lead is the moon. Each harmony is a teal light at
the pitch it really sings, placed by its pan and sized by its level. The doubles are pearls beside
the moon, and the Siren voice is a violet wisp in the mist above. Click a harmony light to mute or
unmute that voice.

The window follows your system's light or dark mode, and you can resize it from 50% to 200%.

----------------------------------------------------------------------------------------------------

Presets, A/B, Ripple and Undo

-   47 factory presets in ten categories: Hooks, Ad-Libs, Doubles, Siren, Character, MIDI, Key,
    Motion (Pulse, Undertone and Throws), Arp and Vocoder. Save your own with SAVE; they are stored
    in Documents\Siren Presets.
-   The preset browser (new in 1.3.0): click the preset name. Type to search by name or category.
    Click a preset to load it; the browser stays open so you can try the next. Click a preset's star
    to make it a favourite, and switch on STARRED to see only those. SAVE... and OPEN FOLDER are at
    the bottom. Your stars are kept in Favourites.txt next to your presets.
-   Undo and Redo (new in 1.3.0): the two arrows next to the preset name (or Ctrl+Z, and
    Ctrl+Shift+Z or Ctrl+Y). Every change you make is one step: a knob or button move, a preset,
    A/B, a morph, Ripple, a Pulse pattern or a step. Host automation and MIDI learn are not steps.
    Up to 100 steps are kept. Loading a session starts the history over, and it is not saved with
    the session.
-   A/B: two complete sounds. COPY copies the active slot to the other one, and MORPH blends between
    them.
-   Ripple: a new sound from every unlocked section. The arrow next to it locks the sections you
    want to keep. New in 1.3.0: a Motion section (Pulse with its pattern and Arp, the Undertone,
    Throws, the Vocoder and Auto Formant). Ripple leaves most of Motion off most of the time, so a
    Ripple is still a harmony first. Lock Motion to keep yours. Ripple never changes Follow, Key,
    Scale, Mix or Output.
-   Mix Lock (in the Settings menu): presets, A/B and Ripple keep your Mix. Use it on a harmony bus
    at 100%.
-   Presets change without a click: the output fades to your dry vocal, swaps, then fades the new
    sound back in.

----------------------------------------------------------------------------------------------------

Settings menu

  Item                           What it does
  ------------------------------ ------------------------------------------------------------------------------------------------------------------------------------------------
  Visual intensity               How lively the display is (Calm by default)
  Latency                        Studio (15 ms): the most accurate tracking. Live (3 ms): for singing through Siren while recording.
  Multi-Out                      Each voice and layer on its own output (see Per-voice outputs). Saved with the session.
  MIDI Out                       The harmonies as MIDI notes (see MIDI out). Saved with the session.
  Variation                      Another take of the same humanize and drift
  Mix Lock                       Presets keep the Mix
  Heat Shield                    The output limiter (on by default)
  Beat Link                      Which Siren Link channel Siren listens to: Channel 1 (default) to 4, or Off (sidechain only). Saved with the session; presets never change it.
  Clear the Chord Map            Forget the chords learned for this song
  MIDI                           Clear all MIDI learn assignments; cancel MIDI learn
  Using Siren in Serato Studio   The Serato steps above, in short
  Host readout                   What the host sends Siren (tempo, play position, MIDI, sidechain, Beat Link). COPY REPORT copies it.

MIDI learn: right-click any control, choose MIDI Learn and move a hardware knob. Double-click a
control to reset it.

----------------------------------------------------------------------------------------------------

The standalone app

Drop a vocal file on the left half of the window and a beat on the right half (or drop both at
once). You can also use the VOCAL and BEAT players in the footer. The vocal plays as Siren's input.
The beat plays into the sidechain, so Beat mode follows it, and you hear it too. Neither needs a DAW
or a microphone.

----------------------------------------------------------------------------------------------------

Tips

-   Rap and spoken ad-libs: set Range to Rap/Spoken, use Thirds Down or Octave Down Ad-Lib, and keep
    Voices at 1 or 2.
-   Hooks: Triad Stack or Big Chorus Stack, Choir 40 to 60%, Double 30 to 45%, Width 140 to 170%.
-   A beat with a lot of melody on top: set Ear to Steady.
-   A beat tuned off A440: Siren measures the tuning and harmonizes to it. The ribbon shows the
    offset.
-   Key changes: the Chord Map and the key detection follow them. You do not need to split the
    vocal.
-   Harmony bus: Mix 100%, Mix Lock on, and the lead on its own track.

----------------------------------------------------------------------------------------------------

Troubleshooting

  Problem                                                                                                                          Fix
  -------------------------------------------------------------------------------------------------------------------------------- --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------
  The ribbon says "Put Siren Link on the beat, or route it into the sidechain"                                                     Siren hears no beat. Load Siren Link on the beat's track, or route the beat into Siren's sidechain (see above).
  The screen says "No beat heard: following the vocal's key"                                                                       Nothing arrives from the sidechain or Siren Link. Load Siren Link on the beat (in Serato Studio, this is the way), check its channel matches Siren's (Settings > Beat Link), and press play.
  Siren Link says "No Siren listening yet"                                                                                         Siren is on another channel, or set to Off. In Siren: Settings > Beat Link > the same channel.
  Siren Link says "used by another Siren Link"                                                                                     Two Siren Links are on the same channel. Pick another channel on one of them (and on its Sirens).
  Siren Link says "Shared memory unavailable"                                                                                      Windows refused the shared memory Siren Link uses (rare; security software can do this). Route the beat into the sidechain instead, and send us the Host readout.
  The screen says "No MIDI arriving"                                                                                               The host sends Siren no MIDI. In FL Studio, add a MIDI Out channel and set its Port, then in Siren's wrapper (cog > Settings) set the MIDI Input port to the same number. Notes in MIDI Out's Piano roll then reach Siren. In Serato Studio use Beat or Key.
  Harmonies change a moment late                                                                                                   That is the first pass. The Chord Map makes the next pass exact (Chord Map: Learn + Use).
  Wrong chord on a busy beat                                                                                                       Set Ear to Steady. If one section stays wrong, clear the map and play it again, or use Key mode for that part.
  Harmonies flutter on a breathy take                                                                                              Raise Sensitivity, or pick the right Range
  Siren or Siren Link is not listed in Serato Studio                                                                               Setup > Plugins: enable Default VST3 Folder and click Scan
  The screen says "Drums only"                                                                                                     The sidechain or Siren Link hears a part with no notes (a drum kit). Move Siren Link (or the sidechain) to the deck or track that plays the chords.
  Pulse is off the beat                                                                                                            Pulse locks to the host's bar and beat only while the song plays: press play. Stopped (and in the standalone app) it runs freely.
  A synth gets no notes from MIDI out                                                                                              Switch on MIDI OUT, and route it in your DAW (FL Studio: the same MIDI port number on Siren's output and the synth's input). Siren sends notes only while you sing. Ableton cannot route MIDI out of an audio effect.
  Undo does nothing for an automated knob                                                                                          Automation is not an Undo step. Undo covers what you change by hand.
  A Multi-Out output is silent                                                                                                     Switch on Multi-Out, and enable that output in your DAW (FL Studio: the wrapper's Processing tab; Ableton: Audio From > Siren).
  A layer disappeared from the main mix                                                                                            Multi-Out is on and that layer has its own output. Listen to that output, or switch Multi-Out off.
  C0 or D0 in my MIDI part toggles Hold or throws                                                                                  These two notes control Hold and Throw and are never sung. Move the part up an octave.
  Crackle or clicks on an instrument or a sample, when notes are added or removed, or while changing presets (1.1.1 and earlier)   Fixed in 1.1.2. Update to 1.1.2.
  Harmonies sound slightly out of tune with a beat on the sidechain (1.1.0 and earlier)                                            Fixed in 1.1.1: Siren no longer takes a tuning from drums. Update to 1.1.1.
