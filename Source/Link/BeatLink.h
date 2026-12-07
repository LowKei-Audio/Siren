#pragma once
// Beat Link (1.1.0): carries the beat from Siren Link (on the beat's track) to every Siren
// in the session, with no sidechain routing. Serato Studio cannot feed a plug-in's
// sidechain; this is how Beat mode and the Chord Map work there.
//
//   Siren Link (beat track) --mono beat--> shared memory, channel 1..4 --> Siren (vocal)
//
// The region is named OS shared memory (Windows: a page-file mapping in the session's
// Local\ namespace; Linux: POSIX shm), so it works whether the host runs plug-ins in one
// process or in several (FL Studio's bridged mode, sandboxed hosts).
//
// Per channel: one single-producer ring of full-rate mono samples (the same 0.5 * (L + R)
// the engine makes from a sidechain, so a linked beat is heard exactly like a routed
// one), a write index, the sender's identity, heartbeat, sample rate and peak, and
// heartbeats of up to 8 readers (so Siren Link can show how many Sirens listen).
//
// Real-time safety: open()/close() map and unmap (message thread). write() and read()
// are lock-free and allocation-free (atomics on the shared region, one clock read).
//
// Zero-filled memory is a valid empty region, so nothing needs initialising. The name
// carries a layout version: a future layout uses a new name and never meets this one.

#include <cstddef>
#include <cstdint>
#include <string>

namespace siren::link
{
constexpr int kChannels = 4;
constexpr int kCapacity = 1 << 17;   // samples per channel: 2.7 s at 48 kHz, 0.7 s at 192 kHz
constexpr int kReaders = 8;
constexpr std::uint64_t kSenderTimeoutNs = 250'000'000;    // no write for 250 ms: no sender
constexpr std::uint64_t kClaimTimeoutNs = 1'000'000'000;   // a silent owner's channel is free after 1 s
constexpr std::uint64_t kReaderTimeoutNs = 1'000'000'000;  // a reader counts as listening for 1 s

/** Monotonic, system-wide nanoseconds (the same clock in every process). */
std::uint64_t nowNs() noexcept;

/** The default region name (per user session). Tests pass their own. */
std::string defaultRegionName();

struct Region;   // the shared layout (BeatLink.cpp)

/** One mapping of the shared region. Each Siren and Siren Link instance holds its own. */
class Mapping
{
public:
    Mapping() = default;
    ~Mapping() { close(); }
    Mapping (const Mapping&) = delete;
    Mapping& operator= (const Mapping&) = delete;

    /** Maps (creating if needed) the named region. Message thread. False if the OS refused. */
    bool open (const std::string& name = defaultRegionName());
    void close() noexcept;
    bool isOpen() const noexcept { return region != nullptr; }
    Region* get() const noexcept { return region; }

    /** Linux/tests only: removes the name (mappings stay valid until closed). */
    static void unlink (const std::string& name);

private:
    Region* region = nullptr;
    void* handle = nullptr;   // Windows mapping handle
    std::size_t bytes = 0;
};

/** A unique, non-zero id for one sender or reader instance. */
std::uint64_t makeInstanceId() noexcept;

// ---------------------------------------------------------------------------------- sender
class Sender
{
public:
    enum class Status { Unavailable, Sending, Busy, Off };   // Off: set by Siren Link, never by write()

    explicit Sender (Mapping& m) noexcept : map (m) {}
    ~Sender() { release(); }

    /** 1..4. Releases the old channel. Same thread as write() (the processor applies it
        on the audio thread). */
    void setChannel (int channel) noexcept;
    int getChannel() const noexcept { return channel; }
    void prepare (double sampleRate) noexcept { rate = (std::uint32_t) (sampleRate + 0.5); }

    /** Audio thread: publishes 0.5 * (L + R) (R may be null: mono). Claims the channel if
        it is free or its owner went silent; reports Busy if another live Siren Link has it. */
    Status write (const float* left, const float* right, int n, std::uint64_t now = nowNs()) noexcept;

    /** Sirens that read this channel within the last second. */
    int listeners (std::uint64_t now = nowNs()) const noexcept;

    /** Gives the channel up (another Siren Link may take it at once). */
    void release() noexcept;

private:
    Mapping& map;
    std::uint64_t id = makeInstanceId();
    int channel = 1;
    std::uint32_t rate = 48000;
};

// ---------------------------------------------------------------------------------- reader
class Reader
{
public:
    enum class Status { Unavailable, Off, NoSender, RateMismatch, Live };

    explicit Reader (Mapping& m) noexcept : map (m) {}

    /** 0 = off, 1..4. Same thread as read() (the processor applies it on the audio thread). */
    void setChannel (int c) noexcept { if (c != channel) { channel = c; synced = false; slot = -1; } }
    int getChannel() const noexcept { return channel; }
    void prepare (double sampleRate) noexcept { rate = (std::uint32_t) (sampleRate + 0.5); synced = false; }

    /** Audio thread. When Live, writes exactly n samples of the beat into `out` (the newest
        audio, paced to n per call; a late sender block leaves a short gap of zeros) and
        returns Live. Otherwise writes nothing. Keeps a bounded backlog (latency stays low). */
    Status read (float* out, int n, std::uint64_t now = nowNs()) noexcept;

    /** Audio thread: stays current without using the audio (the sidechain is in charge). */
    Status skip (int n, std::uint64_t now = nowNs()) noexcept;

    /** Sender's sample rate and peak (for the Host readout). */
    std::uint32_t senderRate() const noexcept;
    float senderPeak() const noexcept;

private:
    Status poll (std::uint64_t now, std::uint64_t& writeIndex) noexcept;
    void heartbeat (std::uint64_t now) noexcept;

    Mapping& map;
    std::uint64_t id = makeInstanceId();
    int channel = 1, slot = -1;
    std::uint32_t rate = 48000;
    std::uint64_t readIndex = 0;
    bool synced = false;
};
} // namespace siren::link
