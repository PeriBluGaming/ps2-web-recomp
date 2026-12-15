#include "effects.hpp"

#include "mods.hpp"
#include "ps2/files.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace app::effects {

namespace {

constexpr std::uintmax_t kMaxFile = 64u << 10;  // a few lines of text
constexpr std::size_t kMaxRules = 64;

std::string trim(const std::string &s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool hex(const std::string &s, int limit, int &out) {
    if (s.empty() || s.size() > 8) return false;
    char *end = nullptr;
    const unsigned long v = std::strtoul(s.c_str(), &end, 16);
    if (*end || v > static_cast<unsigned long>(limit)) return false;
    out = static_cast<int>(v);
    return true;
}

int prim_type(const std::string &name) {
    static const char *const names[] = {"point", "line", "linestrip", "triangle", "tristrip", "trifan", "sprite"};
    for (int i = 0; i < 7; ++i)
        if (name == names[i]) return i;
    return -1;
}

int format(const std::string &name) {
    static const struct {
        const char *name;
        int psm;
    } formats[] = {{"ct32", 0x00}, {"ct24", 0x01}, {"ct16", 0x02}, {"ct16s", 0x0A}, {"t8", 0x13}, {"t4", 0x14}, {"t8h", 0x1B},
                   {"t4hl", 0x24}, {"t4hh", 0x2C}, {"z32", 0x30}, {"z24", 0x31}, {"z16", 0x32}, {"z16s", 0x3A}};
    for (const auto &f : formats)
        if (name == f.name) return f.psm;
    return -1;
}

// One draw line's fields; false with `why` when one is not understood.
bool rule(const std::string &fields, ps2::EffectRule &r, std::string &why) {
    std::istringstream in(fields);
    std::string field;
    bool any = false;
    while (in >> field) {
        const auto eq = field.find('=');
        const std::string key = lower(eq == std::string::npos ? field : field.substr(0, eq)), value = eq == std::string::npos ? "" : field.substr(eq + 1);
        bool ok = true;
        if (eq == std::string::npos) ok = (r.prim = prim_type(key)) >= 0;
        else if (key == "frame") ok = hex(value, 0x1FF, r.frame);
        else if (key == "width") ok = hex(value, 0x3F, r.frame_width);
        else if (key == "texture") ok = hex(value, 0x3FFF, r.texture);
        else if (key == "format") ok = (r.texture_format = format(lower(value))) >= 0;
        else if (key == "blend") ok = hex(value, 0xFF, r.blend);
        else ok = false;
        if (!ok) return why = "\"" + field + "\" is not understood", false;
        any = true;
    }
    if (!any) return why = "the draw names nothing to match", false;
    return true;
}

}

Effects parse(const std::string &text, const std::string &file_name) {
    Effects e;
    std::istringstream in(text);
    std::string line;
    for (int number = 1; std::getline(in, line); ++number) {
        line = trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        const auto eq = line.find('=');
        const std::string key = eq == std::string::npos ? std::string() : lower(trim(line.substr(0, eq)));
        const std::string value = eq == std::string::npos ? std::string() : trim(line.substr(eq + 1));
        const std::string where = file_name + " line " + std::to_string(number) + ": ";
        if (key == "name") e.name = value;
        else if (key == "description") e.description = value;
        else if (key == "draw") {
            ps2::EffectRule r;
            std::string why;
            if (e.rules.size() >= kMaxRules) e.problems.push_back(where + "more than " + std::to_string(kMaxRules) + " draws, left out");
            else if (rule(value, r, why)) e.rules.push_back(r);
            else e.problems.push_back(where + why);
        } else {
            e.problems.push_back(where + "not understood");
        }
    }
    if (e.rules.empty()) {
        e.problems.push_back(file_name + ": no draws in it");
        e.name.clear();
    } else if (e.name.empty()) {
        e.name = "Picture effects";
    }
    return e;
}

Effects find(const std::string &folder, const std::string &game_id, std::uint32_t crc) {
    Effects none;
    std::error_code ec;
    const std::filesystem::path dir = ps2::files::native(folder);
    if (!std::filesystem::is_directory(dir, ec)) return none;
    std::vector<std::filesystem::path> paths;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && lower(it->path().extension().string()) == ".ini") paths.push_back(it->path());
    std::sort(paths.begin(), paths.end());
    for (const std::filesystem::path &path : paths) {
        const std::string name = ps2::files::utf8(path.filename());
        std::string why;
        if (!mods::made_for(name, game_id, crc, why)) {
            none.problems.push_back(name + ": " + why);
            continue;
        }
        if (std::filesystem::file_size(path, ec) > kMaxFile || ec) {
            none.problems.push_back(name + ": not readable or larger than 64 KB");
            continue;
        }
        std::ifstream in(path, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Effects e = parse(text, name);
        e.problems.insert(e.problems.begin(), none.problems.begin(), none.problems.end());
        if (!e.name.empty()) return e;
        none.problems = e.problems;
    }
    return none;
}

}
