#include "theme_file.hpp"

#include "ps2/files.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>

namespace ps2ui::theme {
namespace {

std::string trim(const std::string &s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

// A value without its comment: ';' anywhere, or '#' after a space (a colour starts with '#').
std::string value_of(const std::string &raw) {
    std::string v = trim(raw);
    for (std::size_t i = 1; i < v.size(); ++i)
        if (v[i] == ';' || (v[i] == '#' && std::isspace(static_cast<unsigned char>(v[i - 1])))) {
            v = trim(v.substr(0, i));
            break;
        }
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
    return v;
}

bool percent(const std::string &v, int &out) {
    if (v.empty() || v.size() > 3 || !std::all_of(v.begin(), v.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) return false;
    const int n = std::atoi(v.c_str());
    if (n > 100) return false;
    out = n;
    return true;
}

}

void read(const std::string &text, const std::string &path, Look &look) {
    const std::filesystem::path folder = ps2::files::native(path).parent_path();
    const auto picture = [&](const std::string &v) {
        if (v.empty()) return std::string();
        std::filesystem::path p = ps2::files::native(v);
        p = p.is_absolute() ? p : folder / p;
        return ps2::files::utf8(p.make_preferred());
    };
    std::string section;
    std::size_t at = 0;
    int line_no = 0;
    while (at <= text.size()) {
        std::size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = trim(text.substr(at, nl - at));
        at = nl + 1;
        ++line_no;
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[') {
            section = line.back() == ']' ? trim(line.substr(1, line.size() - 2)) : std::string();
            continue;
        }
        const std::size_t eq = line.find('=');
        const std::string key = eq == std::string::npos ? std::string() : trim(line.substr(0, eq));
        const std::string value = eq == std::string::npos ? std::string() : value_of(line.substr(eq + 1));
        bool ok = !key.empty();
        if (ok && section == "colors") {
            look.colors += key + " = " + value + "\n";  // recomp-ui checks the colours themselves
        } else if (ok && section == "theme") {
            if (key == "base") look.base = value;
            else if (key == "background") look.background = picture(value);
            else if (key == "logo") look.logo = picture(value);
            else if (key == "background_dim") ok = percent(value, look.background_dim);
            else if (key == "menu_opacity") ok = percent(value, look.menu_opacity);
            else ok = false;
        } else {
            ok = false;
        }
        if (!ok) look.problems.push_back(path + ":" + std::to_string(line_no) + ": skipped \"" + line + "\"");
    }
}

Look load(const std::vector<std::string> &paths) {
    Look look;
    for (const std::string &path : paths) {
        if (path.empty() || !ps2::files::exists(path)) continue;
        std::vector<std::uint8_t> bytes;
        std::string error;
        if (!ps2::files::read_all(path, bytes, 64 * 1024, &error)) {
            look.problems.push_back(path + ": " + error);
            continue;
        }
        read(std::string(bytes.begin(), bytes.end()), path, look);
        look.files.push_back(path);
    }
    if (!look.colors.empty()) look.colors = "[colors]\n" + look.colors;
    return look;
}

const std::vector<Choice> &choices() {
    static const std::vector<Choice> list = {
        {"ps2", "PlayStation 2"}, {"psx", "PlayStation"}, {"psp", "PSP"},           {"xbox", "Xbox"},
        {"gamecube", "GameCube"}, {"dreamcast", "Dreamcast"}, {"saturn", "Saturn"}, {"n64", "Nintendo 64"},
        {"default", "recomp (violet)"},
    };
    return list;
}

}
