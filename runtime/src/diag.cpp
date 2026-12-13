#include "ps2/diag.hpp"

#ifdef PS2_DIAGNOSTICS

#include "ps2/files.hpp"
#include "ps2/system.hpp"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#else
#include <pthread.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#endif

namespace ps2::diag {

namespace {

// Thresholds of the event detection (documented in docs/runtime-stability/BASELINE.md).
constexpr double kStallMs = 50.0;         // one frame longer than three frame periods
constexpr double kSlow = 0.90;            // the last 60 frames below 90 % of the frame rate (54 fps at 60 Hz) ...
constexpr double kRecovered = 0.95;       // ... until they are back at 95 %
constexpr int kRollingFrames = 60;

// the game's frame rate: 50 for a PAL game, 60 for NTSC
double frame_rate() { return g_options.pal ? 50.0 : 60.0; }
constexpr int kContextFrames = 300;       // frames written before and after an event (5 s)
constexpr std::size_t kRingFrames = 3600; // last minute kept for the event windows
constexpr int kUnderrunMergeFrames = 30;  // underruns closer than this are one event
constexpr double kStartupMs = 5000.0;     // events this early are counted as start-up

std::atomic<bool> g_on{false};
std::chrono::steady_clock::time_point g_t0;
std::array<std::atomic<std::uint64_t>, kCounters> g_counters{};
std::array<std::atomic<std::uint64_t>, kPeaks> g_peaks{};

struct Record {
    std::uint64_t frame = 0;
    double t_ms = 0, dt_ms = 0;
    std::array<std::uint64_t, kCounters> d{};
    std::array<std::uint64_t, kPeaks> peaks{};
    double audio_ms = 0;
    std::uint64_t vu1_interpreted = 0;
    bool paused = false;
    bool pause_gap = false;  // the time before this frame includes a pause
    std::string mark;
};

std::string g_dir;
std::FILE *g_frames = nullptr, *g_events = nullptr, *g_seconds = nullptr;

// All files are written by a background thread from what the emulation thread hands over: frames in
// batches, events as a finished line plus the frames around them. Writing (and closing a new file,
// which a virus scanner may hold up for a second) never stalls the emulation.
struct EventJob {
    std::string line, file;
    std::vector<Record> records;
};
std::mutex g_write_mutex;
std::condition_variable g_write_cv;
std::vector<Record> g_pending;
std::vector<EventJob> g_event_jobs;
// seconds.csv lines: written by the writer thread too, never by the presenting thread (a write to a
// busy hard disk held a present up to 260 ms)
std::string g_second_lines;
bool g_stopping = false;
std::thread g_writer;

std::mutex g_mark_mutex;
std::string g_marks;  // labels since the last frame, separated by '|'

// emulation thread only
std::array<std::uint64_t, kCounters> g_last{};
std::uint64_t g_last_vu1 = 0;
double g_last_t = -1.0;
std::uint64_t g_frame = 0;
std::deque<Record> g_ring;
std::deque<double> g_rolling;
double g_rolling_sum = 0.0;

struct Event {
    int id = 0;
    std::string type;
    std::uint64_t first = 0, last = 0;
    double t_ms = 0, duration_ms = 0, worst_fps = 1e9, worst_dt = 0;
    std::uint64_t underrun = 0;
    bool open = true;
};
std::vector<Event> g_open;
int g_event_ids = 0;

// for summary.txt: totals over frames that were neither paused nor right after a pause
struct Totals {
    std::uint64_t frames = 0, underrun = 0, dropped = 0, produced = 0;
    double ms = 0, worst_dt = 0;
    std::uint64_t slow_seconds = 0;
    std::vector<std::string> events;  // "<type> <context>", one per written event
} g_totals;
bool g_slow = false;
std::uint64_t g_last_underrun_frame = 0;

struct Thread {
    std::string name;
#ifdef _WIN32
    HANDLE handle = nullptr;
#else
    clockid_t clock{};
#endif
    double last_s = 0;
};
std::mutex g_thread_mutex;
std::vector<Thread> g_threads;

double ms(std::uint64_t ns) { return static_cast<double>(ns) / 1e6; }

const char *const kCounterNames[kCounters] = {
    "emu_wait_present_ms", "emu_wait_vu_sync_ms", "emu_wait_ring_ms", "emu_wait_readback_ms", "emu_wait_pace_ms",
    "vu_idle_ms", "vu_wait_ring_ms", "render_idle_ms", "render_busy_ms", "presents", "gpu_acquire_ms", "gpu_present_ms", "gpu_wait_ms",
    "audio_in", "audio_dropped", "audio_out", "audio_underrun", "audio_callbacks", "disc_reads", "disc_bytes", "disc_ms", "ee_interpreted"};

bool is_time(int c) {
    return c <= render_busy || c == gpu_acquire || c == gpu_present || c == gpu_wait || c == disc_ns;
}

void write_frame(std::FILE *f, const Record &r) {
    std::uint64_t waits = 0;
    for (int c = emu_wait_present; c <= emu_wait_pace; ++c) waits += r.d[c];
    const double busy = std::max(0.0, r.dt_ms - ms(waits));
    std::fprintf(f, "%llu,%.3f,%.3f,%.3f", static_cast<unsigned long long>(r.frame), r.t_ms, r.dt_ms, busy);
    for (int c = 0; c < kCounters; ++c) {
        if (is_time(c)) std::fprintf(f, ",%.3f", ms(r.d[c]));
        else std::fprintf(f, ",%llu", static_cast<unsigned long long>(r.d[c]));
    }
    std::fprintf(f, ",%.3f,%.3f,%.1f,%llu,%d,%d,%s\n", ms(r.peaks[peak_emu_wait]), ms(r.peaks[peak_audio_gap]), r.audio_ms,
                 static_cast<unsigned long long>(r.vu1_interpreted), r.paused ? 1 : 0, r.pause_gap ? 1 : 0, r.mark.c_str());
}

void write_header(std::FILE *f) {
    std::fprintf(f, "frame,t_ms,dt_ms,emu_busy_ms");
    for (const char *n : kCounterNames) std::fprintf(f, ",%s", n);
    std::fprintf(f, ",peak_emu_wait_ms,peak_audio_gap_ms,audio_queued_ms,vu1_interpreted,paused,pause_gap,mark\n");
}

void writer_loop() {
    std::vector<Record> batch;
    std::vector<EventJob> jobs;
    std::string seconds;
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(g_write_mutex);
            g_write_cv.wait_for(lock, std::chrono::milliseconds(500), [] { return g_stopping; });
            batch.swap(g_pending);
            jobs.swap(g_event_jobs);
            seconds.swap(g_second_lines);
            if (batch.empty() && jobs.empty() && seconds.empty() && g_stopping) return;
        }
        if (!seconds.empty()) {
            std::fputs(seconds.c_str(), g_seconds);
            std::fflush(g_seconds);
            seconds.clear();
        }
        for (const Record &r : batch) write_frame(g_frames, r);
        std::fflush(g_frames);
        batch.clear();
        for (const EventJob &j : jobs) {
            std::fputs(j.line.c_str(), g_events);
            if (std::FILE *f = files::open(j.file, "w")) {
                write_header(f);
                for (const Record &r : j.records) write_frame(f, r);
                std::fclose(f);
            }
        }
        if (!jobs.empty()) std::fflush(g_events);
        jobs.clear();
    }
}

// What the frames of an event spent their time on, and what was around them.
void finish_event(const Event &e) {
    std::uint64_t sums[kCounters] = {};
    double dt = 0;
    bool loading = false, paused = false, window = false, user = false;
    std::string marks;
    for (const Record &r : g_ring) {
        const bool inside = r.frame >= e.first && r.frame <= e.last;
        const bool around = r.frame + kRollingFrames >= e.first && r.frame <= e.last + kRollingFrames;
        if (inside) {
            for (int c = 0; c < kCounters; ++c) sums[c] += r.d[c];
            dt += r.dt_ms;
        }
        if (!around) continue;
        if (r.d[disc_reads]) loading = true;
        if (r.paused || r.pause_gap) paused = true;
        if (!r.mark.empty()) {
            for (const char *w : {"resize", "fullscreen", "move", "focus"})
                if (r.mark.find(w) != std::string::npos) window = true;
            if (r.mark.find("user") != std::string::npos) user = true;
            if (marks.size() < 200) marks += (marks.empty() ? "" : "|") + r.mark;
        }
    }
    std::uint64_t waits = 0;
    const char *dominant = "emu_busy";
    std::uint64_t most = 0;
    for (int c = emu_wait_present; c <= emu_wait_pace; ++c) {
        waits += sums[c];
        if (sums[c] > most) most = sums[c], dominant = kCounterNames[c];
    }
    const double busy = std::max(0.0, dt - ms(waits));
    if (busy > ms(most)) dominant = "emu_busy";
    std::string context = e.t_ms < kStartupMs ? "startup" : paused ? "pause" : window ? "window" : loading ? "loading" : "gameplay";
    if (user) context += "+user_mark";
    g_totals.events.push_back(e.type + " " + context);
    EventJob job;
    char line[1024];
    std::snprintf(line, sizeof line, "%d,%s,%llu,%llu,%.1f,%.1f,%.1f,%.1f,%llu,%s,%s,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%.1f,%s\n", e.id, e.type.c_str(),
                 static_cast<unsigned long long>(e.first), static_cast<unsigned long long>(e.last), e.t_ms, e.duration_ms,
                 e.worst_fps >= 1e9 ? 0.0 : e.worst_fps, e.worst_dt, static_cast<unsigned long long>(e.underrun), context.c_str(), dominant, busy,
                 ms(sums[emu_wait_present]), ms(sums[emu_wait_vu_sync]), ms(sums[emu_wait_ring]), ms(sums[emu_wait_readback]), ms(sums[emu_wait_pace]),
                 ms(sums[disc_ns]), marks.c_str());
    job.line = line;
    // the frames around it, from the ring
    char name[64];
    std::snprintf(name, sizeof name, "/event_%04d_%s.csv", e.id, e.type.c_str());
    job.file = g_dir + name;
    for (const Record &r : g_ring)
        if (r.frame + kContextFrames >= e.first && r.frame <= e.last + kContextFrames) job.records.push_back(r);
    std::lock_guard<std::mutex> lock(g_write_mutex);
    g_event_jobs.push_back(std::move(job));
}

Event &open_event(const char *type, const Record &r) {
    Event e;
    e.id = ++g_event_ids;
    e.type = type;
    e.first = e.last = r.frame;
    e.t_ms = r.t_ms;
    g_open.push_back(e);
    return g_open.back();
}

void detect(const Record &r) {
    if (!r.pause_gap && !r.paused && r.frame) {
        ++g_totals.frames;
        g_totals.ms += r.dt_ms;
        g_totals.worst_dt = std::max(g_totals.worst_dt, r.dt_ms);
        g_totals.underrun += r.d[audio_underrun];
        g_totals.dropped += r.d[audio_dropped];
        g_totals.produced += r.d[audio_in];
    }
    if (r.pause_gap || r.paused) {
        // a pause is no slowdown; the rolling window starts again after it
        g_rolling.clear();
        g_rolling_sum = 0;
        return;
    }
    g_rolling.push_back(r.dt_ms);
    g_rolling_sum += r.dt_ms;
    if (g_rolling.size() > kRollingFrames) {
        g_rolling_sum -= g_rolling.front();
        g_rolling.pop_front();
    }
    const double rate = frame_rate();
    const double fps = g_rolling.size() == kRollingFrames ? 1000.0 * kRollingFrames / g_rolling_sum : rate;
    if (r.dt_ms > kStallMs) {
        Event &e = open_event("stall", r);
        e.duration_ms = e.worst_dt = r.dt_ms;
        e.worst_fps = 1000.0 / r.dt_ms;
        e.open = false;
    }
    if (!g_slow && fps < kSlow * rate) {
        g_slow = true;
        Event &e = open_event("slow", r);
        e.first = r.frame >= kRollingFrames ? r.frame - kRollingFrames + 1 : 0;
    }
    if (g_slow) {
        for (Event &e : g_open)
            if (e.type == "slow" && e.open) {
                e.last = r.frame;
                e.worst_fps = std::min(e.worst_fps, fps);
                e.worst_dt = std::max(e.worst_dt, r.dt_ms);
                e.duration_ms = r.t_ms - e.t_ms;
                if (fps >= kRecovered * rate) e.open = false;
            }
        if (fps >= kRecovered * rate) g_slow = false;
    }
    if (r.d[audio_underrun]) {
        Event *merge = nullptr;
        for (Event &e : g_open)
            if (e.type == "underrun" && e.open) merge = &e;
        if (!merge) merge = &open_event("underrun", r);
        merge->last = r.frame;
        merge->underrun += r.d[audio_underrun];
        merge->duration_ms = r.t_ms - merge->t_ms;
        g_last_underrun_frame = r.frame;
    }
    for (Event &e : g_open)
        if (e.type == "underrun" && e.open && r.frame > g_last_underrun_frame + kUnderrunMergeFrames) e.open = false;
    // closed events are written once the frames after them are in the ring
    for (auto it = g_open.begin(); it != g_open.end();) {
        if (!it->open && r.frame >= it->last + kContextFrames) {
            finish_event(*it);
            it = g_open.erase(it);
        } else {
            ++it;
        }
    }
}

double thread_cpu_s(const Thread &t) {
#ifdef _WIN32
    FILETIME created, exited, kernel, user;
    if (!GetThreadTimes(t.handle, &created, &exited, &kernel, &user)) return 0;
    const auto s = [](const FILETIME &f) { return static_cast<double>((static_cast<std::uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 1e7; };
    return s(kernel) + s(user);
#else
    timespec ts{};
    if (clock_gettime(t.clock, &ts) != 0) return 0;
    return static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) / 1e9;
#endif
}

double process_cpu_s() {
#ifdef _WIN32
    FILETIME created, exited, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return 0;
    const auto s = [](const FILETIME &f) { return static_cast<double>((static_cast<std::uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 1e7; };
    return s(kernel) + s(user);
#else
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
    return static_cast<double>(u.ru_utime.tv_sec + u.ru_stime.tv_sec) + static_cast<double>(u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6;
#endif
}

double resident_mb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS c{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c)) return 0;
    return static_cast<double>(c.WorkingSetSize) / 1048576.0;
#elif defined(__linux__)
    long pages = 0, resident = 0;
    if (std::FILE *f = std::fopen("/proc/self/statm", "r")) {
        if (std::fscanf(f, "%ld %ld", &pages, &resident) != 2) resident = 0;
        std::fclose(f);
    }
    return static_cast<double>(resident) * static_cast<double>(sysconf(_SC_PAGESIZE)) / 1048576.0;
#else
    return 0;
#endif
}

}

// A short plain-text overview next to the CSV files, readable without any tools.
static void write_summary() {
    std::FILE *f = files::open(g_dir + "/summary.txt", "w");
    if (!f) return;
    const Totals &t = g_totals;
    const double seconds = t.ms / 1000.0;
    std::fprintf(f, "PS2 runtime diagnostics\n\n");
    std::fprintf(f, "frames recorded (without pauses): %llu over %.1f s\n", static_cast<unsigned long long>(t.frames), seconds);
    if (seconds > 0) {
        std::fprintf(f, "average speed: %.2f fps (%.3f x real time)\n", static_cast<double>(t.frames) / seconds, static_cast<double>(t.frames) / frame_rate() / seconds);
        std::fprintf(f, "audio produced: %.0f sample frames per second (48000 is full speed)\n", static_cast<double>(t.produced) / seconds);
        std::fprintf(f, "audio silence from underruns: %.1f ms per minute\n", static_cast<double>(t.underrun) / 48.0 / (seconds / 60.0));
    }
    std::fprintf(f, "audio dropped (queue full): %llu sample frames\n", static_cast<unsigned long long>(t.dropped));
    std::fprintf(f, "longest frame: %.1f ms\n\n", t.worst_dt);
    std::fprintf(f, "events (details in events.csv and event_*.csv):\n");
    std::vector<std::pair<std::string, int>> counts;
    for (const std::string &e : t.events) {
        auto it = std::find_if(counts.begin(), counts.end(), [&](const auto &c) { return c.first == e; });
        if (it == counts.end()) counts.emplace_back(e, 1);
        else ++it->second;
    }
    if (counts.empty()) std::fprintf(f, "  none\n");
    for (const auto &c : counts) std::fprintf(f, "  %-36s %d\n", c.first.c_str(), c.second);
    std::fprintf(f, "\nstall: a frame over %.0f ms; slow: the last %d frames below %.0f fps; underrun: the sound device got silence.\n"
                    "Context: startup (first %.0f s), pause, window (resize, fullscreen, move or focus), loading (disc reads nearby), gameplay;\n"
                    "+user_mark: F9 was pressed nearby.\n",
                 kStallMs, kRollingFrames, kSlow * frame_rate(), kStartupMs / 1000.0);
    std::fclose(f);
}

bool enabled() { return g_on.load(std::memory_order_relaxed); }

std::uint64_t now_ns() {
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

void add(Counter c, std::uint64_t v) {
    if (enabled()) g_counters[c].fetch_add(v, std::memory_order_relaxed);
}

void peak(Peak p, std::uint64_t v) {
    if (!enabled()) return;
    std::uint64_t seen = g_peaks[p].load(std::memory_order_relaxed);
    while (v > seen && !g_peaks[p].compare_exchange_weak(seen, v, std::memory_order_relaxed)) {
    }
}

void start() {
    const char *dir = std::getenv("PS2_DIAG");
    if (!dir || !*dir || g_on.load()) return;
    // one folder per run: <PS2_DIAG>/<date>-<time>
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tm);
    g_dir = std::string(dir) + "/" + stamp;
    std::error_code ec;
    std::filesystem::create_directories(files::native(g_dir), ec);
    g_frames = files::open(g_dir + "/frames.csv", "w");
    g_events = files::open(g_dir + "/events.csv", "w");
    g_seconds = files::open(g_dir + "/seconds.csv", "w");
    if (!g_frames || !g_events || !g_seconds) {
        std::fprintf(stderr, "[diag] cannot write into %s\n", g_dir.c_str());
        return;
    }
    write_header(g_frames);
    std::fprintf(g_events,
                 "id,type,first_frame,last_frame,t_ms,duration_ms,worst_fps,worst_dt_ms,underrun_frames,context,dominant,emu_busy_ms,"
                 "emu_wait_present_ms,emu_wait_vu_sync_ms,emu_wait_ring_ms,emu_wait_readback_ms,emu_wait_pace_ms,disc_ms,marks\n");
    std::fprintf(g_seconds, "t_s,process_cpu_pct,gpu_busy_pct,resident_mb");
    g_t0 = std::chrono::steady_clock::now();
    g_on.store(true);
    g_writer = std::thread(writer_loop);
    std::fprintf(stderr, "[diag] recording into %s\n", g_dir.c_str());
}

void stop() {
    if (!g_on.exchange(false)) return;
    for (Event &e : g_open) {
        e.open = false;
        finish_event(e);
    }
    g_open.clear();
    {
        std::lock_guard<std::mutex> lock(g_write_mutex);
        g_stopping = true;
    }
    g_write_cv.notify_all();
    if (g_writer.joinable()) g_writer.join();
    std::fclose(g_frames);
    std::fclose(g_events);
    std::fclose(g_seconds);
    g_frames = g_events = g_seconds = nullptr;
    write_summary();
    std::fprintf(stderr, "[diag] %llu frames and %d events written to %s\n", static_cast<unsigned long long>(g_frame), g_event_ids, g_dir.c_str());
}

void frame(double audio_queued_ms, bool paused) {
    if (!enabled()) return;
    Record r;
    r.frame = g_frame++;
    r.t_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_t0).count();
    r.dt_ms = g_last_t < 0 ? 0.0 : r.t_ms - g_last_t;
    g_last_t = r.t_ms;
    for (int c = 0; c < kCounters; ++c) {
        const std::uint64_t v = g_counters[c].load(std::memory_order_relaxed);
        r.d[c] = v - g_last[c];
        g_last[c] = v;
    }
    for (int p = 0; p < kPeaks; ++p) r.peaks[p] = g_peaks[p].exchange(0, std::memory_order_relaxed);
    const std::uint64_t vu1 = vu1_interpreted_calls();
    r.vu1_interpreted = vu1 - g_last_vu1;
    g_last_vu1 = vu1;
    r.audio_ms = audio_queued_ms;
    r.paused = paused;
    {
        std::lock_guard<std::mutex> lock(g_mark_mutex);
        r.mark.swap(g_marks);
    }
    r.pause_gap = r.mark.find("resume") != std::string::npos;
    g_ring.push_back(r);
    if (g_ring.size() > kRingFrames) g_ring.pop_front();
    detect(r);
    {
        std::lock_guard<std::mutex> lock(g_write_mutex);
        g_pending.push_back(std::move(r));
    }
}

void mark(const char *label) {
    if (!enabled()) return;
    std::lock_guard<std::mutex> lock(g_mark_mutex);
    if (!g_marks.empty()) g_marks += '|';
    g_marks += label;
}

SlowStep::~SlowStep() {
    // PS2_DIAG_SLOW_MS overrides the 30 ms threshold
    static const std::uint64_t threshold = [] {
        const char *ms = std::getenv("PS2_DIAG_SLOW_MS");
        const double v = ms ? std::atof(ms) : 0.0;
        return static_cast<std::uint64_t>((v > 0.0 ? v : 30.0) * 1e6);
    }();
    if (start_ && now_ns() - start_ > threshold) mark(label_);
}

void register_thread(const char *name) {
    Thread t;
    t.name = name;
#ifdef _WIN32
    t.handle = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentThreadId());
    if (!t.handle) return;
#else
    if (pthread_getcpuclockid(pthread_self(), &t.clock) != 0) return;
#endif
    std::lock_guard<std::mutex> lock(g_thread_mutex);
    for (const Thread &o : g_threads)
        if (o.name == name) return;
    g_threads.push_back(t);
}

void sample_second(double gpu_busy_ms) {
    if (!enabled()) return;
    static double last_t = -1, last_cpu = 0, last_gpu = 0;
    static std::size_t columns = 0;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_t0).count();
    const double cpu = process_cpu_s();
    std::lock_guard<std::mutex> lock(g_thread_mutex);
    if (last_t < 0) {
        last_t = t;
        last_cpu = cpu;
        last_gpu = gpu_busy_ms;
        for (Thread &th : g_threads) th.last_s = thread_cpu_s(th);
        return;
    }
    const double span = t - last_t;
    if (span <= 0) return;
    // a thread registered later gets its column when the header is still unwritten
    std::string line;
    char cell[64];
    if (!columns) {
        for (const Thread &th : g_threads) line += ",cpu_" + th.name + "_pct";
        line += "\n";
        columns = g_threads.size();
    }
    std::snprintf(cell, sizeof cell, "%.2f,%.1f,%.1f,%.0f", t, (cpu - last_cpu) / span * 100.0, (gpu_busy_ms - last_gpu) / (span * 10.0), resident_mb());
    line += cell;
    for (std::size_t i = 0; i < columns && i < g_threads.size(); ++i) {
        const double s = thread_cpu_s(g_threads[i]);
        std::snprintf(cell, sizeof cell, ",%.1f", (s - g_threads[i].last_s) / span * 100.0);
        line += cell;
        g_threads[i].last_s = s;
    }
    line += "\n";
    {
        std::lock_guard<std::mutex> lock(g_write_mutex);
        g_second_lines += line;
    }
    last_t = t;
    last_cpu = cpu;
    last_gpu = gpu_busy_ms;
}

}

#endif
