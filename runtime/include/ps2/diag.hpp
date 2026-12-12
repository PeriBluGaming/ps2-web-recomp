#pragma once

// Performance and audio diagnostics (build option PS2_DIAGNOSTICS, off by default).
//
// With the option, the runtime and the window host count where their threads spend time: the
// waits of the emulation thread (for the render thread, the VU thread, a full queue, readbacks,
// the audio pacing), the VU and render threads' idle and busy time, surface acquisition and
// presents, audio in and out, underruns, disc reads and interpreter fallbacks. Once per emulated
// frame the counters are sampled into one record; records go to CSV files in the folder that
// PS2_DIAG names, slow stretches, stalls and underruns are detected and written to events.csv,
// each with the frames around it. Without PS2_DIAG nothing is recorded.
//
// Without the build option every function here is an empty inline and costs nothing.

#include <cstdint>

namespace ps2::diag {

enum Counter : int {
    // emulation thread, nanoseconds spent waiting
    emu_wait_present,   // post_present: more than two frames ahead of the render thread
    emu_wait_vu_sync,   // sync_vu_thread: the VU thread to catch up
    emu_wait_ring,      // a full queue to the VU or render thread
    emu_wait_readback,  // a GS download or state read from the render thread
    emu_wait_pace,      // the frame pacing (audio queue or timer)
    // VU thread
    vu_idle,            // ns waiting for work
    vu_wait_ring,       // ns waiting for room in the render queue
    // render (main) thread
    render_idle,        // ns waiting for work
    render_busy,        // ns in render_pending
    render_presents,    // frames put on the window
    gpu_acquire,        // ns in wgpuSurfaceGetCurrentTexture
    gpu_present,        // ns in wgpuSurfacePresent
    gpu_wait,           // ns waiting for the GPU (readbacks, idle waits)
    // audio
    audio_in,           // sample frames the emulation produced
    audio_dropped,      // sample frames dropped because the host queue was full
    audio_out,          // sample frames handed to the device with sound
    audio_underrun,     // sample frames the device got as silence because nothing was queued
    audio_callbacks,    // device callbacks
    // emulation
    disc_reads,         // reads from the disc image
    disc_bytes,
    disc_ns,
    ee_interpreted,     // entries into the EE interpreter (code the translation lacks)
    kCounters
};

// largest single value per frame
enum Peak : int {
    peak_emu_wait,        // longest single wait of the emulation thread, ns
    peak_audio_gap,       // longest time between two audio callbacks, ns
    kPeaks
};

#ifdef PS2_DIAGNOSTICS

bool enabled();
std::uint64_t now_ns();
void add(Counter c, std::uint64_t v);
void peak(Peak p, std::uint64_t v);

// Adds the time from construction to destruction to a counter (and to the emulation wait peak
// when it is an emulation thread wait).
class Scope {
public:
    explicit Scope(Counter c) : c_(c), start_(enabled() ? now_ns() : 0) {}
    ~Scope() {
        if (!start_) return;
        const std::uint64_t ns = now_ns() - start_;
        add(c_, ns);
        if (c_ <= emu_wait_pace) peak(peak_emu_wait, ns);
    }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    Counter c_;
    std::uint64_t start_;
};

// Marks the current frame with the label when the time from construction to destruction is
// over 30 ms (PS2_DIAG_SLOW_MS), so a stall in events.csv names the step on another thread that took the time.
class SlowStep {
public:
    explicit SlowStep(const char *label) : label_(label), start_(enabled() ? now_ns() : 0) {}
    ~SlowStep();
    SlowStep(const SlowStep &) = delete;
    SlowStep &operator=(const SlowStep &) = delete;

private:
    const char *label_;
    std::uint64_t start_;
};
// A SlowStep for the rest of the block; without diagnostics nothing, not even the label.
#define PS2_DIAG_SLOW_STEP(name, label) const ::ps2::diag::SlowStep name(label)

// Starts recording into the folder PS2_DIAG names, if set; the host calls it once.
void start();
// Writes what is left and closes the files.
void stop();
// Once per emulated frame, on the emulation thread. audio_queued_ms: the host's audio queue.
void frame(double audio_queued_ms, bool paused);
// A labelled moment: user (manual mark), resize, fullscreen, move, focus, pause, resume, menu.
void mark(const char *label);
// Names the calling thread for the per-thread CPU times.
void register_thread(const char *name);
// Once per second on any thread: per-thread CPU, process CPU, memory, GPU.
void sample_second(double gpu_busy_ms);

#else

inline bool enabled() { return false; }
inline std::uint64_t now_ns() { return 0; }
inline void add(Counter, std::uint64_t) {}
inline void peak(Peak, std::uint64_t) {}
class Scope {
public:
    explicit Scope(Counter) {}
};
inline void start() {}
inline void stop() {}
inline void frame(double, bool) {}
inline void mark(const char *) {}
inline void register_thread(const char *) {}
inline void sample_second(double) {}
#define PS2_DIAG_SLOW_STEP(name, label) static_cast<void>(0)

#endif

}
