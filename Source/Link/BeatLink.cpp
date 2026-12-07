#include "BeatLink.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <random>

#if defined(_WIN32)
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
#else
  #include <fcntl.h>
  #include <sys/mman.h>
  #include <sys/stat.h>
  #include <unistd.h>
#endif

namespace siren::link
{
// ------------------------------------------------------------------------------------ layout
// Every field is accessed through std::atomic_ref (lock-free on every target we build), so
// two processes may touch the same field at once. Zero = empty everywhere.
struct alignas (64) Channel
{
    std::uint64_t owner;        // sender instance id, 0 = free
    std::uint64_t heartbeat;    // sender's last write (nowNs)
    std::uint64_t writeIndex;   // samples written since the region was created
    std::uint32_t sampleRate;   // sender's rate (readers at another rate do not listen)
    std::uint32_t peakBits;     // sender's last block peak (float bits)
    std::uint64_t readerId[kReaders];
    std::uint64_t readerBeat[kReaders];
    float ring[kCapacity];
};

struct Region
{
    Channel ch[kChannels];
};

static_assert (std::atomic_ref<std::uint64_t>::is_always_lock_free, "Beat Link needs lock-free 64-bit atomics");
static_assert (std::atomic_ref<std::uint32_t>::is_always_lock_free);
static_assert (std::atomic_ref<float>::is_always_lock_free);
static_assert ((kCapacity & (kCapacity - 1)) == 0, "capacity must be a power of two");

namespace
{
constexpr std::uint64_t kMask = (std::uint64_t) kCapacity - 1;

template <typename T> T load (T& v, std::memory_order o = std::memory_order_relaxed) noexcept { return std::atomic_ref<T> (v).load (o); }
template <typename T> void store (T& v, T x, std::memory_order o = std::memory_order_relaxed) noexcept { std::atomic_ref<T> (v).store (x, o); }
template <typename T> bool cas (T& v, T expected, T desired) noexcept { return std::atomic_ref<T> (v).compare_exchange_strong (expected, desired); }

/** now - then, treating a `then` slightly in the future (another CPU's clock read) as 0. */
std::uint64_t age (std::uint64_t now, std::uint64_t then) noexcept { return now > then ? now - then : 0; }
} // namespace

std::uint64_t nowNs() noexcept
{
    return (std::uint64_t) std::chrono::duration_cast<std::chrono::nanoseconds> (
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string defaultRegionName()
{
#if defined(_WIN32)
    return "Local\\LowKeiSirenBeatLink.v1";
#else
    return "/lowkei-siren-beatlink-v1-" + std::to_string ((unsigned long) getuid());
#endif
}

std::uint64_t makeInstanceId() noexcept
{
    static std::atomic<std::uint64_t> counter { 0 };
    std::uint64_t x = nowNs() ^ (counter.fetch_add (1) * 0x9E3779B97F4A7C15ull);
    try { std::random_device rd; x ^= ((std::uint64_t) rd() << 32) ^ rd(); } catch (...) {}
    // splitmix64 finaliser
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    x ^= x >> 31;
    return x == 0 ? 1 : x;
}

// ------------------------------------------------------------------------------------ mapping
bool Mapping::open (const std::string& name)
{
    close();
    bytes = sizeof (Region);
#if defined(_WIN32)
    const std::wstring wname (name.begin(), name.end());
    HANDLE h = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                   (DWORD) ((std::uint64_t) bytes >> 32), (DWORD) (bytes & 0xffffffffu), wname.c_str());
    if (h == nullptr) return false;
    void* p = MapViewOfFile (h, FILE_MAP_ALL_ACCESS, 0, 0, bytes);
    if (p == nullptr) { CloseHandle (h); return false; }
    handle = h;
    region = static_cast<Region*> (p);
#else
    const int fd = shm_open (name.c_str(), O_CREAT | O_RDWR, 0600);
    if (fd < 0) return false;
    struct stat st {};
    if (fstat (fd, &st) != 0 || ((std::size_t) st.st_size < bytes && ftruncate (fd, (off_t) bytes) != 0))
    {
        ::close (fd);
        return false;
    }
    void* p = mmap (nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ::close (fd);
    if (p == MAP_FAILED) return false;
    region = static_cast<Region*> (p);
#endif
    return true;
}

void Mapping::close() noexcept
{
    if (region == nullptr) return;
#if defined(_WIN32)
    UnmapViewOfFile (region);
    CloseHandle ((HANDLE) handle);
    handle = nullptr;
#else
    munmap (region, bytes);
#endif
    region = nullptr;
}

void Mapping::unlink (const std::string& name)
{
#if !defined(_WIN32)
    shm_unlink (name.c_str());
#else
    (void) name;   // a Windows mapping goes away with its last handle
#endif
}

// ------------------------------------------------------------------------------------ sender
void Sender::setChannel (int c) noexcept
{
    c = std::clamp (c, 1, kChannels);
    if (c == channel) return;
    release();
    channel = c;
}

Sender::Status Sender::write (const float* left, const float* right, int n, std::uint64_t now) noexcept
{
    Region* r = map.get();
    if (r == nullptr) return Status::Unavailable;
    Channel& c = r->ch[channel - 1];

    // Claim: free, or its owner has been silent for a second (a removed or crashed Siren Link).
    const std::uint64_t owner = load (c.owner, std::memory_order_acquire);
    if (owner != id)
    {
        if (owner != 0 && age (now, load (c.heartbeat)) < kClaimTimeoutNs) return Status::Busy;
        if (! cas (c.owner, owner, id)) return Status::Busy;
    }

    std::uint64_t w = load (c.writeIndex);
    float peak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        // The engine's sidechain mono, bit for bit: 0.5 * (L + R), and L alone for mono.
        const float v = 0.5f * (left[i] + (right != nullptr ? right[i] : left[i]));
        store (c.ring[(w + (std::uint64_t) i) & kMask], v);
        peak = std::max (peak, std::abs (v));
    }
    w += (std::uint64_t) n;

    std::uint32_t bits;
    std::memcpy (&bits, &peak, sizeof bits);
    store (c.sampleRate, rate);
    store (c.peakBits, bits);
    store (c.writeIndex, w, std::memory_order_release);   // publishes the samples above
    store (c.heartbeat, now, std::memory_order_release);
    return Status::Sending;
}

int Sender::listeners (std::uint64_t now) const noexcept
{
    Region* r = map.get();
    if (r == nullptr) return 0;
    Channel& c = r->ch[channel - 1];
    int count = 0;
    for (int i = 0; i < kReaders; ++i)
        if (load (c.readerId[i]) != 0 && age (now, load (c.readerBeat[i])) < kReaderTimeoutNs) ++count;
    return count;
}

void Sender::release() noexcept
{
    if (Region* r = map.get())
        cas (r->ch[channel - 1].owner, id, (std::uint64_t) 0);
}

// ------------------------------------------------------------------------------------ reader
Reader::Status Reader::poll (std::uint64_t now, std::uint64_t& writeIndex) noexcept
{
    Region* r = map.get();
    if (r == nullptr) return Status::Unavailable;
    if (channel < 1 || channel > kChannels) { synced = false; return Status::Off; }
    Channel& c = r->ch[channel - 1];

    if (load (c.owner, std::memory_order_acquire) == 0
        || age (now, load (c.heartbeat, std::memory_order_acquire)) >= kSenderTimeoutNs)
    {
        synced = false;
        return Status::NoSender;
    }
    heartbeat (now);   // counted as listening whenever a sender is there
    if (load (c.sampleRate) != rate) { synced = false; return Status::RateMismatch; }
    writeIndex = load (c.writeIndex, std::memory_order_acquire);
    return Status::Live;
}

void Reader::heartbeat (std::uint64_t now) noexcept
{
    Channel& c = map.get()->ch[channel - 1];
    if (slot < 0 || load (c.readerId[slot]) != id)
    {
        slot = -1;
        for (int i = 0; i < kReaders && slot < 0; ++i)
        {
            const std::uint64_t other = load (c.readerId[i]);
            if (other == id) slot = i;
            else if ((other == 0 || age (now, load (c.readerBeat[i])) >= 2 * kReaderTimeoutNs) && cas (c.readerId[i], other, id))
                slot = i;
        }
        if (slot < 0) return;   // more than 8 Sirens: they still hear the beat, only uncounted
    }
    store (c.readerBeat[slot], now);
}

Reader::Status Reader::read (float* out, int n, std::uint64_t now) noexcept
{
    std::uint64_t w = 0;
    const Status s = poll (now, w);
    if (s != Status::Live) return s;

    // Latency stays bounded: never more than this much audio waits in the ring for us.
    const std::uint64_t maxBacklog = (std::uint64_t) n + (std::uint64_t) std::max (2048, 2 * n);
    if (! synced || w < readIndex || w - readIndex > maxBacklog)
    {
        readIndex = w >= (std::uint64_t) n ? w - (std::uint64_t) n : 0;
        synced = true;
    }

    // The newest audio ends where the block ends; a sender block that has not arrived yet
    // leaves zeros at the start (the next call catches up).
    const int take = (int) std::min<std::uint64_t> (w - readIndex, (std::uint64_t) n);
    const int gap = n - take;
    std::fill (out, out + gap, 0.0f);
    Channel& c = map.get()->ch[channel - 1];
    for (int i = 0; i < take; ++i)
        out[gap + i] = load (c.ring[(readIndex + (std::uint64_t) i) & kMask]);
    readIndex += (std::uint64_t) take;

    // Overwritten while we copied (only if this reader stalled for most of the ring): resync.
    if (load (c.writeIndex, std::memory_order_acquire) - (readIndex - (std::uint64_t) take) > (std::uint64_t) kCapacity)
        synced = false;
    return Status::Live;
}

Reader::Status Reader::skip (int n, std::uint64_t now) noexcept
{
    (void) n;
    std::uint64_t w = 0;
    const Status s = poll (now, w);
    if (s == Status::Live) { readIndex = w; synced = true; }
    return s;
}

std::uint32_t Reader::senderRate() const noexcept
{
    Region* r = map.get();
    return r != nullptr && channel >= 1 && channel <= kChannels ? load (r->ch[channel - 1].sampleRate) : 0;
}

float Reader::senderPeak() const noexcept
{
    Region* r = map.get();
    if (r == nullptr || channel < 1 || channel > kChannels) return 0.0f;
    const std::uint32_t bits = load (r->ch[channel - 1].peakBits);
    float f;
    std::memcpy (&f, &bits, sizeof f);
    return f;
}
} // namespace siren::link
