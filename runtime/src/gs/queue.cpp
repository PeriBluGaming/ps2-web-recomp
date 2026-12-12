#include "queue.hpp"

#include "ps2/diag.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstring>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/threading.h>
#elif defined(__linux__)
#include <ctime>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>
#else
#include <chrono>
#include <thread>
#endif

namespace ps2::gs::queue {

namespace {

constexpr std::uint64_t align16(std::uint64_t n) { return (n + 15) & ~15ull; }

Ring g_render, g_vu;
thread_local Role g_role = Role::Emulation;
std::atomic<std::uint64_t> g_waited_us[3] = {};

struct WaitTimer {
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    ~WaitTimer() {
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
        g_waited_us[static_cast<int>(g_role)].fetch_add(static_cast<std::uint64_t>(us), std::memory_order_relaxed);
    }
};

#if defined(__linux__) && !defined(__EMSCRIPTEN__)
void futex_wait(std::atomic<std::uint32_t> &word, std::uint32_t seen, int timeout_ms) {
    timespec limit{timeout_ms / 1000, static_cast<long>(timeout_ms % 1000) * 1000000L};
    syscall(SYS_futex, reinterpret_cast<std::uint32_t *>(&word), FUTEX_WAIT_PRIVATE, seen, timeout_ms < 0 ? nullptr : &limit, nullptr, 0);
}

void futex_wake(std::atomic<std::uint32_t> &word) { syscall(SYS_futex, reinterpret_cast<std::uint32_t *>(&word), FUTEX_WAKE_PRIVATE, INT_MAX, nullptr, nullptr, 0); }
#endif

}

#ifdef __EMSCRIPTEN__
EM_ASYNC_JS(void, ps2_wait_async, (std::atomic<std::uint32_t> *word, std::uint32_t seen, int timeout_ms), {
    const result = Atomics.waitAsync(HEAP32, word >> 2, seen, timeout_ms);
    if (result.async) await result.value;
});
#endif

double waited_ms(Role role) { return static_cast<double>(g_waited_us[static_cast<int>(role)].load(std::memory_order_relaxed)) / 1000.0; }

void wait(std::atomic<std::uint32_t> &value, std::uint32_t seen) {
    const WaitTimer timer;
#ifdef __EMSCRIPTEN__
    emscripten_futex_wait(&value, seen, INFINITY);
#elif defined(__linux__)
    futex_wait(value, seen, -1);
#else
    value.wait(seen);
#endif
}

void notify(std::atomic<std::uint32_t> &value) {
#ifdef __EMSCRIPTEN__
    emscripten_futex_wake(&value, INT_MAX);
#elif defined(__linux__)
    futex_wake(value);
#else
    value.notify_all();
#endif
}

Ring &render() { return g_render; }
Ring &vu() { return g_vu; }
Role &role() { return g_role; }

Ring &outbox() {
    if (g_role == Role::Emulation && g_vu.active()) return g_vu;
    return g_render;
}

bool active() { return g_render.active(); }
bool vu_active() { return g_vu.active(); }

void post(Type type, std::uint32_t arg0, std::uint32_t arg1, const void *data, std::uint32_t bytes) { outbox().post(type, arg0, arg1, data, bytes); }

void Ring::start(std::size_t capacity) {
    buffer_ = std::make_unique<std::uint8_t[]>(capacity);
    capacity_ = capacity;
}

void Ring::post(Type type, std::uint32_t arg0, std::uint32_t arg1, const void *data, std::uint32_t bytes) {
    const std::uint64_t need = sizeof(Header) + align16(bytes);
    if (need > capacity_) {
        std::fprintf(stderr, "[queue] an entry of %llu bytes does not fit a ring of %llu\n", static_cast<unsigned long long>(need),
                     static_cast<unsigned long long>(capacity_));
        std::abort();
    }
    std::uint64_t head = head_.load(std::memory_order_relaxed);
    bool waited = false;
    for (;;) {
        const std::uint64_t pos = head % capacity_;
        const std::uint32_t seen = freed_.load(std::memory_order_acquire);
        // An entry that does not fit before the end of the buffer goes to its start. The wrap marker is
        // published on its own as soon as it fits: waiting until the whole entry fits counted the skipped
        // end as used, and an entry larger than the space before the write position never fitted, not
        // even in an empty ring, so producer and consumer waited for each other forever.
        const bool wraps = pos + need > capacity_;
        const auto room = [&] { return head + (wraps ? sizeof(Header) : need) - tail_.load(std::memory_order_acquire) <= capacity_; };
        if (room()) {
            if (!wraps) break;
            const Header wrap{kWrap, 0, 0, 0};
            std::memcpy(buffer_.get() + pos, &wrap, sizeof wrap);
            head += capacity_ - pos;
            head_.store(head, std::memory_order_release);
            posted_.fetch_add(1);
            wake_consumer();
            continue;
        }
        producer_waiting_.store(1);
        waited = true;
        if (!room()) {
            const diag::Scope timer(g_role == Role::Vu ? diag::vu_wait_ring : diag::emu_wait_ring);
            wait(freed_, seen);
        }
    }
    if (waited) producer_waiting_.store(0);
    std::uint8_t *at = buffer_.get() + head % capacity_;
    const Header h{type, bytes, arg0, arg1};
    std::memcpy(at, &h, sizeof h);
    if (bytes) std::memcpy(at + sizeof h, data, bytes);
    head_.store(head + need, std::memory_order_release);
    posted_.fetch_add(1);
    wake_consumer();
}

bool Ring::peek(Header &header, const std::uint8_t *&payload) {
    std::uint64_t tail = tail_.load(std::memory_order_relaxed);
    const std::uint64_t head = head_.load(std::memory_order_acquire);
    while (tail != head) {
        const std::uint64_t pos = tail % capacity_;
        std::memcpy(&header, buffer_.get() + pos, sizeof header);
        if (header.type != kWrap) {
            payload = buffer_.get() + pos + sizeof header;
            return true;
        }
        tail += capacity_ - pos;
        tail_.store(tail, std::memory_order_release);
        // skipping the end frees it too: a producer may wait for that room
        freed_.fetch_add(1);
        if (producer_waiting_.load()) notify(freed_);
    }
    return false;
}

void Ring::pop(const Header &header) {
    tail_.store(tail_.load(std::memory_order_relaxed) + sizeof(Header) + align16(header.bytes), std::memory_order_release);
    freed_.fetch_add(1);
    // The flag is only read here and cleared by the producer once it has room: clearing it here
    // could swallow the flag the producer had just set again before its next wait, and nothing
    // woke it after that.
    if (producer_waiting_.load()) notify(freed_);
}

void Ring::wake() {
    posted_.fetch_add(1);
    wake_consumer();
}

// Wakes a consumer sleeping in wait_for_work the same way it sleeps there: on the futex where there
// is one, otherwise on the condition variable. A post must take this path too, or a consumer that
// sleeps on the condition variable only notices new work when its timeout runs out.
void Ring::wake_consumer() {
    if (!consumer_waiting_.exchange(0)) return;
#if !defined(__EMSCRIPTEN__) && !defined(__linux__)
    std::lock_guard<std::mutex> lock(wake_mutex_);
    wake_cv_.notify_all();
#else
    notify(posted_);
#endif
}

void Ring::wait_for_work(int timeout_ms) {
    const std::uint32_t seen = posted_.load();
    consumer_waiting_.store(1);
    if (head_.load() != tail_.load()) {
        consumer_waiting_.store(0);
        return;
    }
    const WaitTimer timer;
    const diag::Scope idle(g_role == Role::Vu ? diag::vu_idle : diag::render_idle);
#ifdef __EMSCRIPTEN__
    if (emscripten_is_main_browser_thread()) ps2_wait_async(&posted_, seen, timeout_ms);
    else emscripten_futex_wait(&posted_, seen, timeout_ms);
#elif defined(__linux__)
    futex_wait(posted_, seen, timeout_ms);
#else
    std::unique_lock<std::mutex> lock(wake_mutex_);
    const auto woken = [&] { return posted_.load() != seen || head_.load() != tail_.load(); };
    if (timeout_ms < 0) wake_cv_.wait(lock, woken);
    else wake_cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms), woken);
    consumer_waiting_.store(0);
#endif
}

}
