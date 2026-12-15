#include "mods.hpp"

#include "ps2/files.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace app::mods {

namespace {

constexpr std::uintmax_t kMaxFile = 1u << 20;  // patch files are text of a few kilobytes
constexpr std::size_t kMaxFiles = 256;

std::string trim(const std::string &s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool hex(const std::string &s, unsigned long long &out) {
    if (s.empty() || s.size() > 16) return false;
    out = 0;
    for (char c : s) {
        const int d = std::isdigit(static_cast<unsigned char>(c)) ? c - '0'
                      : (c >= 'a' && c <= 'f')                    ? c - 'a' + 10
                      : (c >= 'A' && c <= 'F')                    ? c - 'A' + 10
                                                                  : -1;
        if (d < 0) return false;
        out = out << 4 | static_cast<unsigned>(d);
    }
    return true;
}

// "key=value" of a metadata line, case of the key ignored
bool key_value(const std::string &line, const char *key, std::string &value) {
    const auto eq = line.find('=');
    if (eq == std::string::npos || lower(trim(line.substr(0, eq))) != key) return false;
    value = trim(line.substr(eq + 1));
    return true;
}

// One patch= line the way scripts/pnach.py reads it; false with `why` when it is left out.
bool read_patch(const std::string &fields_text, ps2::Patch &p, std::string &why) {
    std::vector<std::string> f;
    std::stringstream in(fields_text);
    for (std::string field; std::getline(in, field, ',');) f.push_back(trim(field));
    if (f.size() != 5) return why = "not a patch line", false;
    unsigned long long place = 0, address = 0, value = 0;
    if (!std::all_of(f[0].begin(), f[0].end(), [](char c) { return c >= '0' && c <= '9'; }) || f[0].empty() || f[0].size() > 2)
        return why = "not a patch line", false;
    place = std::stoull(f[0]);
    if (lower(f[1]) != "ee") return why = f[1] + " patch (only EE patches are supported)", false;
    if (!hex(f[2], address) || !hex(f[4], value)) return why = "not a patch line", false;
    const std::string kind = lower(f[3]);
    unsigned bytes = 0;
    if (kind == "extended") {
        const unsigned type = static_cast<unsigned>(address >> 28) & 0xFu;
        // conditions on a halfword: "Daaaaaaa 00t0vvvv" governs the next line,
        // "E0nnvvvv taaaaaaa" the next nn lines; t 0: equal, 1: not equal
        if (type == 0xD || type == 0xE) {
            const unsigned test = static_cast<unsigned>(type == 0xD ? value >> 20 : value >> 28) & 0xFu;
            if (test > 1) return why = "extended condition " + std::to_string(test) + " (only equal and not equal are supported)", false;
            p.place = static_cast<std::uint8_t>(place);
            p.test = static_cast<std::uint8_t>(test + 1);
            p.bytes = static_cast<std::uint8_t>(type == 0xD ? 1 : (address >> 16) & 0xFFu);
            p.address = static_cast<std::uint32_t>(type == 0xD ? address : value) & 0x0FFFFFFEu;
            p.value = type == 0xD ? value & 0xFFFFu : address & 0xFFFFu;
            return true;
        }
        // a write through a pointer, "6aaaaaaa vvvvvvvv" and then "000nbbbb oooooooo": the word at
        // aaaaaaa plus oooooooo gets vvvvvvvv, n 0 a byte, 1 a halfword, 2 a word; bbbb pointers
        // deep, of which one is supported. The second line completes it (see parse).
        if (type == 6) {
            p.place = static_cast<std::uint8_t>(place);
            p.pointer = 1;
            p.bytes = 0;
            p.address = static_cast<std::uint32_t>(address) & 0x0FFFFFFCu;
            p.value = value & 0xFFFFFFFFu;
            return true;
        }
        if (type > 2) return why = "extended code type " + std::string(1, "0123456789ABCDEF"[type]) + " (not supported)", false;
        bytes = 1u << type;
        address &= 0x0FFFFFFFu;
    } else if (kind == "byte") bytes = 1;
    else if (kind == "short" || kind == "beshort") bytes = 2;
    else if (kind == "word" || kind == "beword") bytes = 4;
    else if (kind == "double" || kind == "bedouble") bytes = 8;
    else return why = kind + " patch (not supported)", false;
    if (bytes < 8) value &= (1ull << (8 * bytes)) - 1;
    if (kind.rfind("be", 0) == 0) {
        unsigned long long swapped = 0;
        for (unsigned k = 0; k < bytes; ++k) swapped |= ((value >> (8 * k)) & 0xFFu) << (8 * (bytes - 1 - k));
        value = swapped;
    }
    p.place = static_cast<std::uint8_t>(place);
    p.bytes = static_cast<std::uint8_t>(bytes);
    p.address = static_cast<std::uint32_t>(address) & 0x1FFFFFFFu;
    p.value = value;
    return true;
}

// The second line of a pointer write, "000nbbbb oooooooo"; false with `why` when it is left out.
bool read_pointer_end(const std::string &fields_text, ps2::Patch &p, std::string &why) {
    std::vector<std::string> f;
    std::stringstream in(fields_text);
    for (std::string field; std::getline(in, field, ',');) f.push_back(trim(field));
    unsigned long long head = 0, offset = 0;
    if (f.size() != 5 || lower(f[3]) != "extended" || !hex(f[2], head) || !hex(f[4], offset) || head > 0xFFFFFFFFu)
        return why = "pointer code without its second line", false;
    const unsigned size = static_cast<unsigned>(head >> 16) & 0xFu, depth = static_cast<unsigned>(head & 0xFFFFu);
    if ((head >> 20) != 0 || size > 2) return why = "pointer code with an unknown size", false;
    if (depth != 1) return why = "pointer code " + std::to_string(depth) + " pointers deep (only one is supported)", false;
    p.bytes = static_cast<std::uint8_t>(1u << size);
    if (p.bytes < 4) p.value &= (1ull << (8 * p.bytes)) - 1;
    p.offset = static_cast<std::uint32_t>(offset);
    return true;
}

std::string file_name_of(const std::filesystem::path &path) { return ps2::files::utf8(path.filename()); }

}

std::vector<Mod> parse(const std::string &text, const std::string &file_name) {
    std::vector<Mod> mods;
    Mod loose;  // patch lines before any section
    loose.id = file_name;
    std::string title;
    Mod *current = &loose;
    // a pointer code whose second line has not come
    const auto finish = [](Mod &m) {
        if (!m.patches.empty() && m.patches.back().pointer && !m.patches.back().bytes) {
            m.patches.pop_back();
            m.skipped.push_back("pointer code without its second line");
        }
    };
    std::istringstream in(text);
    std::string raw;
    for (int number = 1; std::getline(in, raw); ++number) {
        if (number == 1 && raw.rfind("\xEF\xBB\xBF", 0) == 0) raw.erase(0, 3);
        const std::string line = trim(raw.substr(0, raw.find("//")));
        if (line.empty()) continue;
        if (line.front() == '[' && line.back() == ']') {
            finish(*current);
            Mod m;
            m.name = trim(line.substr(1, line.size() - 2));
            m.id = file_name + "/" + m.name;
            mods.push_back(std::move(m));
            current = &mods.back();
            continue;
        }
        std::string value;
        if (key_value(line, "gametitle", value)) {
            if (current == &loose) title = value;
            continue;
        }
        if (key_value(line, "author", value)) {
            current->author = value;
            continue;
        }
        if (key_value(line, "description", value) || key_value(line, "comment", value)) {
            current->description += (current->description.empty() ? "" : " ") + value;
            continue;
        }
        if (key_value(line, "restore", value)) {
            current->restore = lower(value) == "on" || value == "1";
            continue;
        }
        if (!key_value(line, "patch", value)) continue;  // gsaspectratio= and other settings PCSX2 knows
        std::string why;
        if (!current->patches.empty() && current->patches.back().pointer && !current->patches.back().bytes) {
            if (!read_pointer_end(value, current->patches.back(), why)) {
                current->patches.pop_back();
                current->skipped.push_back("line " + std::to_string(number) + ": " + why);
            }
            continue;
        }
        ps2::Patch p{};
        if (read_patch(value, p, why)) current->patches.push_back(p);
        else current->skipped.push_back("line " + std::to_string(number) + ": " + why);
    }
    finish(*current);
    const auto mark = [](Mod &m) {
        for (ps2::Patch &p : m.patches) p.restore = m.restore ? 1 : 0;
    };
    mark(loose);
    for (Mod &m : mods) mark(m);
    // a section's own description stays; the file's loose patches are named after it
    if (!loose.patches.empty() || !loose.skipped.empty()) {
        loose.name = !title.empty() ? title : std::filesystem::path(file_name).stem().string();
        mods.insert(mods.begin(), std::move(loose));
    }
    mods.erase(std::remove_if(mods.begin(), mods.end(), [](const Mod &m) { return m.patches.empty() && m.skipped.empty(); }), mods.end());
    return mods;
}

void classify(Mod &mod, const std::function<bool(std::uint32_t)> &is_code) {
    mod.code = false;
    for (const ps2::Patch &p : mod.patches)
        for (std::uint32_t k = 0; !p.test && !p.pointer && k < p.bytes && !mod.code; ++k)
            if (is_code(p.address + k)) mod.code = true;
}

std::uint32_t program_crc(const std::vector<std::uint8_t> &elf) {
    std::uint32_t crc = 0;
    for (std::size_t k = 0; k + 4 <= elf.size(); k += 4)
        crc ^= static_cast<std::uint32_t>(elf[k]) | static_cast<std::uint32_t>(elf[k + 1]) << 8 | static_cast<std::uint32_t>(elf[k + 2]) << 16 |
               static_cast<std::uint32_t>(elf[k + 3]) << 24;
    return crc;
}

bool made_for(const std::string &file_name, const std::string &game_id, std::uint32_t crc, std::string &why) {
    std::string stem = std::filesystem::path(file_name).stem().string();
    // "SLES-54027_..." or "SLES_540.27_..."
    if (const auto underscore = stem.rfind('_'); underscore != std::string::npos && underscore > 0) {
        std::string serial = stem.substr(0, underscore);
        stem = stem.substr(underscore + 1);
        std::string id;
        for (char c : serial)
            if (std::isalnum(static_cast<unsigned char>(c))) id += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        std::string want;
        for (char c : game_id)
            if (std::isalnum(static_cast<unsigned char>(c))) want += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const bool looks_like_serial = id.size() == 9 && std::all_of(id.begin(), id.begin() + 4, [](char c) { return std::isalpha(static_cast<unsigned char>(c)); }) &&
                                       std::all_of(id.begin() + 4, id.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
        if (looks_like_serial && !want.empty() && id != want) return why = "made for another game (" + serial + ")", false;
    }
    unsigned long long named = 0;
    if (crc && stem.size() == 8 && hex(stem, named) && static_cast<std::uint32_t>(named) != crc) {
        char text[128];
        std::snprintf(text, sizeof text, "made for another version of the game (CRC %08llX, this one %08X)", named, crc);
        return why = text, false;
    }
    return true;
}

Found scan(const std::vector<Folder> &folders, const std::string &game_id, std::uint32_t crc, const std::function<bool(std::uint32_t)> &is_code) {
    Found found;
    std::size_t files = 0;
    for (const Folder &folder : folders) {
        std::error_code ec;
        const std::filesystem::path dir = ps2::files::native(folder.path);
        if (!std::filesystem::is_directory(dir, ec)) continue;
        std::vector<std::filesystem::path> paths;
        for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec) && lower(it->path().extension().string()) == ".pnach") paths.push_back(it->path());
        std::sort(paths.begin(), paths.end());
        for (const std::filesystem::path &path : paths) {
            const std::string name = file_name_of(path);
            if (++files > kMaxFiles) {
                found.problems.push_back(name + ": more than " + std::to_string(kMaxFiles) + " patch files, the rest are left out");
                break;
            }
            std::string why;
            if (!made_for(name, game_id, crc, why)) {
                found.problems.push_back(name + ": " + why);
                continue;
            }
            if (std::filesystem::file_size(path, ec) > kMaxFile || ec) {
                found.problems.push_back(name + ": not readable or larger than 1 MB");
                continue;
            }
            std::ifstream in(path, std::ios::binary);
            const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            if (!in && !in.eof()) {
                found.problems.push_back(name + ": not readable");
                continue;
            }
            std::vector<Mod> mods = parse(text, name);
            if (mods.empty()) {
                found.problems.push_back(name + ": no patches in it");
                continue;
            }
            // the player's file of the same name takes the build's place
            found.mods.erase(std::remove_if(found.mods.begin(), found.mods.end(),
                                            [&](const Mod &m) { return m.id == name || m.id.rfind(name + "/", 0) == 0; }),
                             found.mods.end());
            for (Mod &m : mods) {
                m.file = ps2::files::utf8(path);
                m.player = folder.player;
                classify(m, is_code);
                found.mods.push_back(std::move(m));
            }
        }
    }
    return found;
}

std::vector<ps2::Patch> runtime_patches(const std::vector<Mod> &mods, const std::vector<std::string> &enabled) {
    std::vector<ps2::Patch> out;
    for (const Mod &m : mods) {
        if (m.code || std::find(enabled.begin(), enabled.end(), m.id) == enabled.end()) continue;
        out.insert(out.end(), m.patches.begin(), m.patches.end());
    }
    return out;
}

}
