#pragma once
// Engine -> GUI telemetry. The audio thread writes, the GUI reads at ~60 Hz.
// Everything is a relaxed atomic: no locks, no data races; a frame may mix
// values from two adjacent blocks, which is invisible on screen.
//
// "The engine owns the voices, the GUI only draws them": every light on the
// Siren Song display (the lead, each harmony at its real pitch and level, the
// doubles, the Siren voice and the Veil) and the chord ribbon come from here.

#include "HarmonyBrain.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace siren
{
struct VisualState
{
    // Levels (linear). Peaks are taken (max-hold) by the GUI.
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f }, sidePeak { 0.0f };
    std::atomic<float> shieldDb { 0.0f };          // deepest Heat Shield reduction, taken by the GUI
    std::atomic<float> glueDb { 0.0f };            // stack Glue reduction (dB, <= 0)

    // The singer.
    std::atomic<bool>  voiced { false };
    std::atomic<float> voicedEnv { 0.0f };
    std::atomic<float> inputPitch { 60.0f };       // MIDI, on the beat's tuning grid
    std::atomic<int>   leadNote { -1 };

    // The stack.
    std::array<std::atomic<float>, kNumHarmonies> harmPitch {}, harmLevel {};
    std::array<std::atomic<int>, kNumHarmonies> harmNote {};
    std::array<std::atomic<float>, kNumHarmonies> harmPan {};
    std::atomic<float> doubleLevel { 0.0f }, doubleSpread { 0.8f };
    std::atomic<float> sirenPitch { 72.0f }, sirenLevel { 0.0f }, veilLevel { 0.0f };
    std::atomic<float> stackLevel { 0.0f };        // stack output envelope

    // The harmony source.
    std::atomic<int>   follow { 0 };
    std::atomic<int>   chord { 0 };                // chord id in use (0 = none)
    std::atomic<int>   chordSource { 0 };          // ChordSource
    std::atomic<float> chordConfidence { 0.0f };
    std::atomic<int>   liveChord { 0 };            // what the listener hears right now
    std::atomic<int>   key { -1 };                 // key in use (root + 12 * minor)
    std::atomic<float> tuningCents { 0.0f };
    std::atomic<bool>  sideSignal { false };       // the sidechain carries sound
    std::atomic<bool>  beatTonal { true };         // 1.1.1: ...and it has notes, not only drums
    std::atomic<bool>  sideConnected { false };    // the host feeds the sidechain bus at all
    std::atomic<int>   midiNotesSeen { 0 };        // 1.0.1: note-ons since load (written by the plug-in, not the engine)

    // 1.1.0 Beat Link (written by the plug-in, not the engine).
    std::atomic<int>   linkChannel { 1 };          // 0 = off, 1..4
    std::atomic<int>   linkStatus { 0 };           // link::Reader::Status
    std::atomic<bool>  linkInUse { false };        // the beat Siren hears comes from Siren Link right now

    // The Chord Map lane.
    std::atomic<double> ppq { 0.0 };               // song position of the vocal being heard
    std::atomic<bool>   playing { false };
    std::atomic<int>    mapSlots { 0 };
    std::atomic<float>  swap { 0.0f };             // 0..1 sound-change fade (0 = idle)
};
} // namespace siren
