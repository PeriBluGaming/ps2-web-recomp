#include "ps2/disc.hpp"

#include "ps2/diag.hpp"
#include "ps2/files.hpp"

#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace ps2::disc {

namespace {

std::FILE *g_file = nullptr;
Reader g_reader;
Probe g_probe;
std::uint64_t g_size = 0;
std::uint32_t g_layer1 = 0;
std::map<std::string, Entry> g_index;

std::size_t read_at(std::FILE *file, std::uint64_t offset, void *out, std::size_t bytes) {
#if defined(_WIN32)
    _fseeki64(file, static_cast<long long>(offset), SEEK_SET);
#else
    fseeko(file, static_cast<off_t>(offset), SEEK_SET);
#endif
    return std::fread(out, 1, bytes, file);
}

// Reads the ranges the drive announces (ready()) on a thread of its own, with its own handle, so a
// slow drive (a hard disk seeking, 100-200 ms) stalls neither the game nor its sound: until a range
// is in, the read waits in emulated time, as on the console. Ranges no one announced are read at
// once, as before.
class Background {
public:
    explicit Background(std::FILE *file) : file_(file), worker_([this] { run(); }) {}
    ~Background() {
        {
            std::lock_guard<std::mutex> lock(m_);
            stop_ = true;
        }
        cv_.notify_one();
        worker_.join();
        std::fclose(file_);
    }
    // true: the range is in; false: it is being read
    bool probe(std::uint64_t offset, std::size_t size) {
        std::lock_guard<std::mutex> lock(m_);
        for (const Range &r : done_)
            if (r.offset == offset && r.size == size) return true;
        const auto same = [&](const Request &q) { return q.offset == offset && q.size == size; };
        if ((busy_ && same(current_)) || std::any_of(queue_.begin(), queue_.end(), same)) return false;
        queue_.push_back({offset, size});
        cv_.notify_one();
        return false;
    }
    // the range if it is in (and gone from here then); 0 bytes: read it yourself
    std::size_t take(std::uint64_t offset, void *out, std::size_t size) {
        std::lock_guard<std::mutex> lock(m_);
        for (auto it = done_.begin(); it != done_.end(); ++it) {
            if (it->offset != offset || it->size != size) continue;
            const std::size_t got = std::min(size, it->data.size());
            std::memcpy(out, it->data.data(), got);
            done_.erase(it);
            return got ? got : size + 1;  // read, but past the end: nothing to copy
        }
        return 0;
    }

private:
    struct Request {
        std::uint64_t offset;
        std::size_t size;
    };
    struct Range {
        std::uint64_t offset;
        std::size_t size;
        std::vector<std::uint8_t> data;
    };
    static constexpr std::size_t kKeep = 32;  // ranges read and not yet taken; the oldest go first

    void run() {
        std::unique_lock<std::mutex> lock(m_);
        for (;;) {
            cv_.wait(lock, [this] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            current_ = queue_.front();
            queue_.pop_front();
            busy_ = true;
            lock.unlock();
            std::vector<std::uint8_t> data(current_.size);
            data.resize(read_at(file_, current_.offset, data.data(), data.size()));
            lock.lock();
            busy_ = false;
            done_.push_back({current_.offset, current_.size, std::move(data)});
            if (done_.size() > kKeep) done_.pop_front();
        }
    }

    std::FILE *file_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<Request> queue_;
    std::deque<Range> done_;
    Request current_{};
    bool busy_ = false, stop_ = false;
    std::thread worker_;  // last: starts once everything above is set up
};

std::uint32_t u32(const std::uint8_t *p) {
    std::uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

std::string upper(std::string s) {
    for (char &c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

void walk(std::uint32_t base, std::uint32_t lba, std::uint32_t size, const std::string &prefix, int depth) {
    // a damaged image must not send the walk outside the image or into a huge allocation
    if (depth > 16 || size > (8u << 20) || (static_cast<std::uint64_t>(base) + lba) * kSector + size > g_size) return;
    std::vector<std::uint8_t> data((size + kSector - 1) / kSector * kSector);
    if (!read(base + lba, static_cast<std::uint32_t>(data.size() / kSector), data.data())) return;
    std::size_t off = 0;
    while (off < size) {
        const std::uint8_t length = data[off];
        if (!length) {
            off = (off / kSector + 1) * kSector;
            continue;
        }
        if (length < 34 || off + length > data.size()) return;
        const std::uint8_t *rec = &data[off];
        off += length;
        const std::uint8_t name_len = rec[32];
        if (33u + name_len > length) return;
        std::string name(reinterpret_cast<const char *>(rec + 33), name_len);
        if (name_len == 1 && (name[0] == 0 || name[0] == 1)) continue;
        const auto semi = name.find(';');
        if (semi != std::string::npos) name = name.substr(0, semi);
        const std::string path = prefix + upper(name);
        const bool dir = rec[25] & 2;
        const Entry entry{base + u32(rec + 2), u32(rec + 10), dir};
        g_index[path] = entry;
        if (dir) walk(base, u32(rec + 2), u32(rec + 10), path + "/", depth + 1);
    }
}

void index_layer(std::uint32_t pvd_sector, std::uint32_t base) {
    std::uint8_t pvd[kSector];
    if (!read(pvd_sector, 1, pvd) || std::memcmp(pvd, "\x01" "CD001", 6) != 0) return;
    walk(base, u32(pvd + 158), u32(pvd + 166), "", 0);
}

}

bool open(const std::string &path, bool background) {
    // opening another image (or the same one again) lets go of the previous file
    g_reader = nullptr;
    g_probe = nullptr;
    if (g_file) std::fclose(g_file);
    g_file = files::open(path, "rb");
    if (!g_file) return false;
#if defined(_WIN32)
    _fseeki64(g_file, 0, SEEK_END);
    const std::uint64_t size = static_cast<std::uint64_t>(_ftelli64(g_file));
#else
    fseeko(g_file, 0, SEEK_END);
    const std::uint64_t size = static_cast<std::uint64_t>(ftello(g_file));
#endif
    std::FILE *file = g_file;
    std::shared_ptr<Background> ahead;
    if (background) {
        if (std::FILE *own = files::open(path, "rb")) ahead = std::make_shared<Background>(own);
        else std::fprintf(stderr, "[disc] no second handle for reading ahead; reading at once\n");
    }
    Reader reader = [file, ahead](std::uint64_t offset, void *out, std::size_t bytes) {
        if (ahead)
            if (const std::size_t got = ahead->take(offset, out, bytes)) return got > bytes ? std::size_t{0} : got;
        return read_at(file, offset, out, bytes);
    };
    Probe probe;
    if (ahead) probe = [ahead](std::uint64_t offset, std::size_t bytes) { return ahead->probe(offset, bytes); };
    // the index is read at once: the background starts with the game's own reads
    const bool ok = open(path, size, reader);
    g_probe = std::move(probe);
    if (ahead) std::fprintf(stderr, "[disc] reading ahead on a thread of its own\n");
    return ok;
}

bool open(const std::string &name, std::uint64_t size, Reader reader, Probe probe) {
    g_reader = std::move(reader);
    g_probe = std::move(probe);
    g_size = size;
    g_index.clear();
    index_layer(16, 0);
    std::uint8_t pvd[kSector];
    read(16, 1, pvd);
    const std::uint32_t layer0 = u32(pvd + 80);
    for (std::uint32_t s = layer0; s < layer0 + 64 && static_cast<std::uint64_t>(s) * kSector < g_size; ++s) {
        std::uint8_t probe[kSector];
        if (read(s, 1, probe) && std::memcmp(probe, "\x01" "CD001", 6) == 0) {
            g_layer1 = s - 16;
            index_layer(s, g_layer1);
            break;
        }
    }
    std::fprintf(stderr, "[disc] %s: %zu files, %llu sectors, layer 1 at %u\n", name.c_str(), g_index.size(),
                 static_cast<unsigned long long>(g_size / kSector), g_layer1);
    return true;
}

bool is_open() { return static_cast<bool>(g_reader); }

bool read(std::uint32_t sector, std::uint32_t count, void *out) {
    if (!g_reader) return false;
    const std::size_t want = static_cast<std::size_t>(count) * kSector;
    const diag::Scope timer(diag::disc_ns);
    diag::add(diag::disc_reads, 1);
    diag::add(diag::disc_bytes, want);
    const std::size_t got = g_reader(static_cast<std::uint64_t>(sector) * kSector, out, want);
    if (got < want) std::memset(static_cast<std::uint8_t *>(out) + got, 0, want - got);
    return got > 0 || !count;
}

bool ready(std::uint32_t sector, std::uint32_t count) {
    return !g_probe || g_probe(static_cast<std::uint64_t>(sector) * kSector, static_cast<std::size_t>(count) * kSector);
}

std::optional<Entry> find(const std::string &raw) {
    std::string path = raw;
    const auto colon = path.find(':');
    if (colon != std::string::npos) path = path.substr(colon + 1);
    std::replace(path.begin(), path.end(), '\\', '/');
    const auto semi = path.find(';');
    if (semi != std::string::npos) path = path.substr(0, semi);
    while (!path.empty() && path.front() == '/') path.erase(path.begin());
    auto it = g_index.find(upper(path));
    if (it == g_index.end()) return std::nullopt;
    return it->second;
}

std::uint32_t layer1_start() { return g_layer1; }
std::uint64_t sector_count() { return g_size / kSector; }

}
