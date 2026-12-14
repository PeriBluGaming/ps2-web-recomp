#include "run_log.hpp"

#include "ps2/files.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#define PIPE(fds) _pipe(fds, 65536, _O_BINARY)
#define DUP _dup
#define DUP2 _dup2
#define READ _read
#define WRITE _write
#define CLOSE _close
#else
#include <fcntl.h>
#include <unistd.h>
#define PIPE(fds) pipe(fds)
#define DUP dup
#define DUP2 dup2
#define READ read
#define WRITE write
#define CLOSE close
#endif

namespace run_log {

namespace {

namespace fs = std::filesystem;

struct State {
    bool on = false;
    int original = -1;  // stderr as it was (a terminal, a file, a pipe), or -1: there was none
    int read_end = -1;
    std::thread reader;
    std::mutex lock;
    std::FILE *file = nullptr;
    std::vector<char> early;  // caught before the file was opened
} g;

void pump() {
    char buffer[4096];
    for (;;) {
        const int n = static_cast<int>(READ(g.read_end, buffer, sizeof buffer));
        if (n <= 0) break;
        if (g.original >= 0) (void)!WRITE(g.original, buffer, static_cast<unsigned>(n));
        std::lock_guard<std::mutex> hold(g.lock);
        if (g.file) {
            std::fwrite(buffer, 1, static_cast<std::size_t>(n), g.file);
            std::fflush(g.file);
        } else if (g.early.size() < (1u << 20)) {
            g.early.insert(g.early.end(), buffer, buffer + n);
        }
    }
}

}

void start() {
    if (g.on) return;
    int fds[2];
    if (PIPE(fds) != 0) return;
    std::fflush(stderr);
    g.original = DUP(2);
    if (DUP2(fds[1], 2) == -1) {  // POSIX gives back the new descriptor, Windows 0
        CLOSE(fds[0]);
        CLOSE(fds[1]);
        if (g.original >= 0) CLOSE(g.original);
        g.original = -1;
        return;
    }
    CLOSE(fds[1]);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    g.read_end = fds[0];
    g.on = true;
    g.reader = std::thread(pump);
    std::atexit(stop);
}

std::string open(const std::string &folder, int keep) {
    if (!g.on || folder.empty()) return {};
    const fs::path dir = ps2::files::native(folder);
    std::error_code ec;
    fs::create_directories(dir, ec);
    // the oldest logs go, so that the newest `keep` remain with this one
    std::vector<fs::path> old;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = ps2::files::utf8(it->path().filename());
        if (name.rfind("ps2run-", 0) == 0 && it->path().extension() == ".log") old.push_back(it->path());
    }
    std::sort(old.begin(), old.end());
    for (std::size_t i = 0; keep > 0 && i + static_cast<std::size_t>(keep) <= old.size(); ++i) fs::remove(old[i], ec);
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char name[48];
    std::strftime(name, sizeof name, "ps2run-%Y%m%d-%H%M%S.log", &tm);
    const std::string path = ps2::files::utf8(dir / name);
    std::FILE *file = ps2::files::open(path, "wb");
    if (!file) {
        std::fprintf(stderr, "[log] cannot write %s\n", path.c_str());
        return {};
    }
    {
        std::lock_guard<std::mutex> hold(g.lock);
        std::fwrite(g.early.data(), 1, g.early.size(), file);
        std::fflush(file);
        g.early.clear();
        g.early.shrink_to_fit();
        g.file = file;
    }
    std::fprintf(stderr, "[log] %s\n", path.c_str());
    return path;
}

void stop() {
    if (!g.on) return;
    g.on = false;
    std::fflush(stderr);
    // stderr goes back to where it was; the pipe's last writer closes and the reader ends
    if (g.original >= 0) DUP2(g.original, 2);
    else {
#ifdef _WIN32
        const int null = _open("NUL", _O_WRONLY);
#else
        const int null = ::open("/dev/null", O_WRONLY);
#endif
        if (null >= 0) {
            DUP2(null, 2);
            CLOSE(null);
        }
    }
    if (g.reader.joinable()) g.reader.join();
    CLOSE(g.read_end);
    std::lock_guard<std::mutex> hold(g.lock);
    if (g.file) std::fclose(g.file);
    g.file = nullptr;
}

}
