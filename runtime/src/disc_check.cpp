#include "ps2/disc_check.hpp"

#include "ps2/files.hpp"
#include "ps2/sha256.hpp"

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace ps2::disc_check {

namespace {

constexpr std::uint64_t kSector = 2048;
constexpr std::uint32_t kMaxDirectory = 1u << 20;   // far more than any disc's folder needs
constexpr std::uint32_t kMaxSystemCnf = 64u << 10;
constexpr std::uint32_t kMaxProgram = 32u << 20;    // the EE has 32 MB of RAM

std::string upper(std::string s) {
    for (char &c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::uint32_t u32(const std::uint8_t *p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

struct Image {
    std::FILE *file = nullptr;
    std::uint64_t size = 0;
    ~Image() {
        if (file) std::fclose(file);
    }
    // false when the range is not wholly inside the image or cannot be read
    bool read(std::uint64_t offset, void *out, std::size_t bytes) {
        if (offset > size || bytes > size - offset) return false;
#ifdef _WIN32
        if (_fseeki64(file, static_cast<long long>(offset), SEEK_SET) != 0) return false;
#else
        if (fseeko(file, static_cast<off_t>(offset), SEEK_SET) != 0) return false;
#endif
        return std::fread(out, 1, bytes, file) == bytes;
    }
};

struct Found {
    std::uint32_t sector = 0, size = 0;
    bool directory = false;
};

enum class Lookup { found, missing, damaged };

// Looks for `name` (upper case, without ";1") in a directory's records.
Lookup find_in(Image &img, std::uint32_t sector, std::uint32_t size, const std::string &name, Found &out, std::string &detail) {
    if (size > kMaxDirectory || static_cast<std::uint64_t>(sector) * kSector + size > img.size) {
        detail = "a folder at sector " + std::to_string(sector) + " lies outside the image";
        return Lookup::damaged;
    }
    std::vector<std::uint8_t> data(size);
    if (!img.read(static_cast<std::uint64_t>(sector) * kSector, data.data(), size)) {
        detail = "cannot read sector " + std::to_string(sector);
        return Lookup::damaged;
    }
    std::size_t off = 0;
    while (off < size) {
        const std::uint8_t length = data[off];
        if (!length) {  // records do not cross sectors: the rest of this one is padding
            off = (off / kSector + 1) * kSector;
            continue;
        }
        if (length < 34 || off + length > size) {
            detail = "a broken folder record at sector " + std::to_string(sector + off / kSector);
            return Lookup::damaged;
        }
        const std::uint8_t *rec = &data[off];
        const std::uint8_t name_len = rec[32];
        if (33u + name_len > length) {
            detail = "a broken file name at sector " + std::to_string(sector + off / kSector);
            return Lookup::damaged;
        }
        std::string entry(reinterpret_cast<const char *>(rec + 33), name_len);
        if (const auto semi = entry.find(';'); semi != std::string::npos) entry.resize(semi);
        if (upper(entry) == name) {
            out.sector = u32(rec + 2);
            out.size = u32(rec + 10);
            out.directory = rec[25] & 2;
            return Lookup::found;
        }
        off += length;
    }
    return Lookup::missing;
}

// Follows a path of folders from the root; components separated by '/'.
Lookup find_path(Image &img, const Found &root, const std::string &path, Found &out, std::string &detail) {
    Found at = root;
    std::size_t start = 0;
    for (int depth = 0; depth < 16; ++depth) {
        const std::size_t slash = path.find('/', start);
        const std::string part = upper(path.substr(start, slash == std::string::npos ? std::string::npos : slash - start));
        if (!at.directory) return Lookup::missing;
        const Lookup r = find_in(img, at.sector, at.size, part, at, detail);
        if (r != Lookup::found) return r;
        if (slash == std::string::npos) {
            out = at;
            return Lookup::found;
        }
        start = slash + 1;
    }
    return Lookup::missing;
}

bool read_file(Image &img, const Found &f, std::uint32_t limit, std::vector<std::uint8_t> &out, std::string &detail) {
    if (f.size > limit) {
        detail = "a file of " + std::to_string(f.size) + " bytes, more than expected";
        return false;
    }
    if (static_cast<std::uint64_t>(f.sector) * kSector + f.size > img.size) {
        detail = "a file at sector " + std::to_string(f.sector) + " reaches past the end of the image";
        return false;
    }
    out.resize(f.size);
    if (!img.read(static_cast<std::uint64_t>(f.sector) * kSector, out.data(), f.size)) {
        detail = "cannot read sector " + std::to_string(f.sector);
        return false;
    }
    return true;
}

std::string mb(std::uint64_t bytes) {
    char text[32];
    const double m = static_cast<double>(bytes) / (1024.0 * 1024.0);
    if (bytes < 1024 * 1024) std::snprintf(text, sizeof text, "%llu KB", static_cast<unsigned long long>((bytes + 1023) / 1024));
    else std::snprintf(text, sizeof text, m < 10 ? "%.1f MB" : "%.0f MB", m);
    return text;
}

}

std::string boot_line(const std::string &text) {
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find_first_of("\r\n", start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const auto trim = [](std::string s) {
            const std::size_t a = s.find_first_not_of(" \t");
            if (a == std::string::npos) return std::string();
            return s.substr(a, s.find_last_not_of(" \t") - a + 1);
        };
        if (upper(trim(line.substr(0, eq))) == "BOOT2") return trim(line.substr(eq + 1));
    }
    return {};
}

std::string program_of(const std::string &boot) {
    std::string p = boot.substr(boot.find(':') == std::string::npos ? 0 : boot.find(':') + 1);
    for (char &c : p)
        if (c == '\\') c = '/';
    while (!p.empty() && p.front() == '/') p.erase(p.begin());
    if (const auto semi = p.find(';'); semi != std::string::npos) p.resize(semi);
    return p;
}

std::string serial_of(const std::string &program) {
    const std::string name = upper(program.substr(program.find_last_of('/') == std::string::npos ? 0 : program.find_last_of('/') + 1));
    // AAAA_123.45
    if (name.size() != 11 || name[4] != '_' || name[8] != '.') return {};
    for (int i = 0; i < 4; ++i)
        if (!std::isalpha(static_cast<unsigned char>(name[i]))) return {};
    for (int i : {5, 6, 7, 9, 10})
        if (!std::isdigit(static_cast<unsigned char>(name[i]))) return {};
    return name.substr(0, 4) + "-" + name.substr(5, 3) + name.substr(9, 2);
}

std::string region_of(const std::string &serial) {
    const std::string p = upper(serial.substr(0, 4));
    if (p == "SLUS" || p == "SCUS") return "NTSC-U/C";
    if (p == "SLES" || p == "SCES" || p == "SLED" || p == "SCED") return "PAL";
    if (p == "SLPS" || p == "SLPM" || p == "SCPS" || p == "SCPM" || p == "PAPX" || p == "PCPX") return "NTSC-J";
    if (p == "SLKA" || p == "SCKA") return "NTSC-K";
    if (p == "SLAJ" || p == "SCAJ") return "NTSC (Asia)";
    return {};
}

Report inspect(const std::string &path, const std::vector<Expected> &expected) {
    Report r;
    if (path.empty() || !files::exists(path)) {
        r.result = Result::not_found;
        return r;
    }
    std::error_code ec;
    if (std::filesystem::is_directory(files::native(path), ec)) {
        r.result = Result::unreadable;
        r.detail = "this is a folder, not a file";
        return r;
    }
    Image img;
    img.file = files::open(path, "rb");
    if (!img.file) {
        r.result = Result::unreadable;
        r.detail = std::strerror(errno);
        return r;
    }
#ifdef _WIN32
    _fseeki64(img.file, 0, SEEK_END);
    const long long end = _ftelli64(img.file);
#else
    fseeko(img.file, 0, SEEK_END);
    const long long end = static_cast<long long>(ftello(img.file));
#endif
    if (end < 0) {
        r.result = Result::unreadable;
        r.detail = "cannot tell the file's size";
        return r;
    }
    img.size = static_cast<std::uint64_t>(end);

    std::uint8_t pvd[kSector];
    if (!img.read(16 * kSector, pvd, sizeof pvd) || std::memcmp(pvd, "\x01" "CD001", 6) != 0) {
        std::uint8_t raw[8];
        // a BIN keeps whole 2352-byte sectors: the volume descriptor's id sits 16 + 1 bytes into sector 16
        if (img.read(16 * 2352 + 16 + 1, raw, 5) && std::memcmp(raw, "CD001", 5) == 0) r.result = Result::raw_sectors;
        else r.result = Result::not_iso;
        r.detail = "image of " + std::to_string(img.size) + " bytes";
        return r;
    }
    const std::uint64_t volume = static_cast<std::uint64_t>(u32(pvd + 80)) * kSector;
    if (img.size < volume) {
        r.result = Result::incomplete;
        r.detail = mb(img.size) + " of " + mb(volume);
        return r;
    }
    Found root;
    root.sector = u32(pvd + 158);
    root.size = u32(pvd + 166);
    root.directory = true;

    Found cnf;
    switch (find_path(img, root, "SYSTEM.CNF", cnf, r.detail)) {
    case Lookup::damaged: r.result = Result::damaged; return r;
    case Lookup::missing: r.result = Result::no_system_cnf; return r;
    case Lookup::found: break;
    }
    std::vector<std::uint8_t> text;
    if (cnf.directory || !read_file(img, cnf, kMaxSystemCnf, text, r.detail)) {
        r.result = Result::damaged;
        return r;
    }
    r.boot = boot_line(std::string(text.begin(), text.end()));
    if (r.boot.empty()) {
        r.result = Result::no_boot2;
        return r;
    }
    r.program = program_of(r.boot);
    r.serial = serial_of(r.program);
    r.region = region_of(r.serial);

    Found exe;
    switch (find_path(img, root, r.program, exe, r.detail)) {
    case Lookup::damaged: r.result = Result::damaged; return r;
    case Lookup::missing: r.result = Result::program_missing; return r;
    case Lookup::found: break;
    }
    std::vector<std::uint8_t> bytes;
    if (exe.directory || !read_file(img, exe, kMaxProgram, bytes, r.detail)) {
        r.result = Result::damaged;
        return r;
    }
    r.sha256 = sha256_hex(bytes.data(), bytes.size());

    bool name_matched = false;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (upper(program_of(expected[i].program)) != upper(r.program)) continue;
        name_matched = true;
        if (expected[i].sha256.empty() || upper(expected[i].sha256) == upper(r.sha256)) {
            r.match = static_cast<int>(i);
            r.result = Result::ok;
            r.executable = std::move(bytes);
            return r;
        }
    }
    r.result = name_matched ? Result::wrong_revision : Result::wrong_game;
    return r;
}

std::string describe(const Report &r, const std::vector<Expected> &expected) {
    const auto wanted = [&] {
        std::string list;
        for (const Expected &e : expected) {
            const std::string id = e.serial.empty() ? e.program : e.serial;
            const std::string region = region_of(e.serial);
            if (!list.empty()) list += ", ";
            list += region.empty() ? id : id + " (" + region + ")";
        }
        return list.empty() ? std::string("another game") : list;
    };
    const std::string found = r.serial.empty() ? r.program : r.serial + (r.region.empty() ? "" : " (" + r.region + ")");
    switch (r.result) {
    case Result::ok: return "Disc image verified: " + found + ".";
    case Result::not_found: return "The disc image was not found. It may have been moved, renamed or deleted.";
    case Result::unreadable: return "The disc image cannot be read" + (r.detail.empty() ? std::string(".") : ": " + r.detail + ".");
    case Result::not_iso: return "This file is not a PS2 DVD image (ISO). Choose an .iso file of the game disc.";
    case Result::raw_sectors: return "This is a raw CD image (BIN/IMG with 2352-byte sectors). Only ISO images with 2048-byte sectors are supported.";
    case Result::incomplete: return "The disc image is incomplete (" + r.detail + "). It may be damaged or still being copied.";
    case Result::damaged: return "The disc image is damaged: " + r.detail + ".";
    case Result::no_system_cnf: return "This image has no SYSTEM.CNF, so it is not a PS2 game disc.";
    case Result::no_boot2: return "The disc's SYSTEM.CNF names no PS2 program to start.";
    case Result::program_missing: return "The program the disc names (" + r.program + ") is missing from the image. The image may be damaged.";
    case Result::wrong_game:
        return "This disc is " + found + ", but this build was made for " + wanted() + ". Choose the disc this build belongs to.";
    case Result::wrong_revision:
        return "This disc is " + found + " in a different revision than this build was made for. Its program differs from the one this build translated.";
    }
    return "Unknown result.";
}

}
