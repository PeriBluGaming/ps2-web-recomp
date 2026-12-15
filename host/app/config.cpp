#include "config.hpp"

#include "ps2/files.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <system_error>

namespace app {

namespace {

constexpr std::size_t kMaxConfigBytes = 4u << 20;

std::string timestamp() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y%m%d-%H%M%S", &tm);
    return text;
}

// Reads the known values; a value of the wrong type or out of range keeps its default.
void read_values(const nlohmann::json &doc, Config &c, ConfigLoad &r) {
    const auto object = [&](const char *key) -> const nlohmann::json * {
        const auto it = doc.find(key);
        if (it == doc.end()) return nullptr;
        if (!it->is_object()) {
            r.defaulted.push_back(key);
            return nullptr;
        }
        return &*it;
    };
    if (const nlohmann::json *disc = object("disc")) {
        const auto it = disc->find("path");
        if (it != disc->end()) {
            if (it->is_string() && it->get_ref<const std::string &>().find('\0') == std::string::npos) c.disc_path = it->get<std::string>();
            else r.defaulted.push_back("disc.path");
        }
    }
    if (const nlohmann::json *cards = object("memcards")) {
        const auto it = cards->find("slot1");
        if (it != cards->end()) {
            if (it->is_string() && !it->get_ref<const std::string &>().empty() && it->get_ref<const std::string &>().find('\0') == std::string::npos)
                c.memcard_slot1 = it->get<std::string>();
            else r.defaulted.push_back("memcards.slot1");
        }
    }
    if (const nlohmann::json *window = object("window")) {
        const auto size = [&](const char *key, int &out) {
            const auto it = window->find(key);
            if (it == window->end()) return;
            if (it->is_number_integer() && it->get<long long>() >= 320 && it->get<long long>() <= 16384) out = it->get<int>();
            else r.defaulted.push_back(std::string("window.") + key);
        };
        size("width", c.window_width);
        size("height", c.window_height);
        if (!c.window_width || !c.window_height) c.window_width = c.window_height = 0;
        const auto it = window->find("fullscreen");
        if (it != window->end()) {
            if (it->is_boolean()) c.fullscreen = it->get<bool>();
            else r.defaulted.push_back("window.fullscreen");
        }
    }
    const auto number = [&](const nlohmann::json &group, const char *name, const char *key, int lo, int hi, int &out) {
        const auto it = group.find(key);
        if (it == group.end()) return;
        if (it->is_number_integer() && it->get<long long>() >= lo && it->get<long long>() <= hi) out = it->get<int>();
        else r.defaulted.push_back(std::string(name) + "." + key);
    };
    const auto flag = [&](const nlohmann::json &group, const char *name, const char *key, bool &out) {
        const auto it = group.find(key);
        if (it == group.end()) return;
        if (it->is_boolean()) out = it->get<bool>();
        else r.defaulted.push_back(std::string(name) + "." + key);
    };
    if (const nlohmann::json *graphics = object("graphics")) {
        number(*graphics, "graphics", "render_scale", 1, kMaxRenderScale, c.render_scale);
        flag(*graphics, "graphics", "widescreen", c.widescreen);
        flag(*graphics, "graphics", "vsync", c.vsync);
        if (const auto it = graphics->find("effects"); it != graphics->end()) {
            const std::string level = it->is_string() ? it->get<std::string>() : std::string();
            if (level == "original") c.effects = 0;
            else if (level == "reduced") c.effects = 1;
            else if (level == "off") c.effects = 2;
            else r.defaulted.push_back("graphics.effects");
        }
    }
    if (const nlohmann::json *audio = object("audio")) {
        number(*audio, "audio", "volume", 0, 100, c.volume);
        flag(*audio, "audio", "mute", c.mute);
        if (const auto it = audio->find("device"); it != audio->end()) {
            if (it->is_string() && it->get_ref<const std::string &>().find('\0') == std::string::npos) c.audio_device = it->get<std::string>();
            else r.defaulted.push_back("audio.device");
        }
    }
    if (const nlohmann::json *menu = object("menu")) {
        number(*menu, "menu", "dim", 0, 100, c.menu_dim);
        number(*menu, "menu", "opacity", 0, 100, c.menu_opacity);
        if (const auto it = menu->find("theme"); it != menu->end()) {
            const bool ok = it->is_string() && it->get_ref<const std::string &>().size() < 32 &&
                            std::all_of(it->get_ref<const std::string &>().begin(), it->get_ref<const std::string &>().end(),
                                        [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'); });
            if (ok) c.menu_theme = it->get<std::string>();
            else r.defaulted.push_back("menu.theme");
        }
    }
    if (const nlohmann::json *mods = object("mods")) {
        if (const auto it = mods->find("enabled"); it != mods->end()) {
            bool ok = it->is_array();
            std::vector<std::string> ids;
            if (ok)
                for (const nlohmann::json &id : *it) {
                    if (!id.is_string() || id.get_ref<const std::string &>().empty() || id.get_ref<const std::string &>().size() > 512 ||
                        id.get_ref<const std::string &>().find('\0') != std::string::npos)
                        ok = false;
                    else if (std::find(ids.begin(), ids.end(), id.get<std::string>()) == ids.end())
                        ids.push_back(id.get<std::string>());
                }
            if (ok) c.mods_enabled = std::move(ids);
            else r.defaulted.push_back("mods.enabled");
        }
    }
    if (const nlohmann::json *in = object("input")) {
        number(*in, "input", "deadzone_left", 0, kMaxDeadzone, c.deadzone_left);
        number(*in, "input", "deadzone_right", 0, kMaxDeadzone, c.deadzone_right);
        number(*in, "input", "rumble", 0, 100, c.rumble);
        const auto group = [&](const char *key) -> const nlohmann::json * {
            const auto it = in->find(key);
            if (it == in->end()) return nullptr;
            if (it->is_object()) return &*it;
            r.defaulted.push_back(std::string("input.") + key);
            return nullptr;
        };
        if (const nlohmann::json *keys = group("keyboard")) {
            for (const auto &[control, value] : keys->items()) {
                std::vector<std::string> names;
                bool ok = value.is_array() || value.is_string();
                if (value.is_string()) names.push_back(value.get<std::string>());
                else if (value.is_array())
                    for (const nlohmann::json &name : value) {
                        if (!name.is_string()) ok = false;
                        else names.push_back(name.get<std::string>());
                    }
                if (ok) c.keyboard[control] = std::move(names);
                else r.defaulted.push_back("input.keyboard." + control);
            }
        }
        if (const nlohmann::json *pad = group("controller")) {
            for (const auto &[control, value] : pad->items()) {
                if (value.is_string()) c.controller[control] = value.get<std::string>();
                else r.defaulted.push_back("input.controller." + control);
            }
        }
    }
}

}

ConfigLoad load_config(const std::string &file, const std::string &game_id, Config &c) {
    ConfigLoad r;
    c = Config{};
    if (!ps2::files::exists(file)) {
        r.status = ConfigStatus::missing;
        return r;
    }
    std::vector<std::uint8_t> bytes;
    std::string error;
    if (!ps2::files::read_all(file, bytes, kMaxConfigBytes, &error)) {
        // too large is as broken as unreadable; a file that cannot be read is left alone
        if (error == "file too large") {
            r.status = ConfigStatus::corrupt;
        } else {
            r.status = ConfigStatus::unreadable;
            r.writable = false;
            r.notice = "The configuration file cannot be read (" + error + "). Defaults are used and the file is left as it is.";
            return r;
        }
    }
    nlohmann::json doc;
    if (r.status != ConfigStatus::corrupt) {
        doc = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, /*allow_exceptions=*/false);
        if (doc.is_discarded() || !doc.is_object()) r.status = ConfigStatus::corrupt;
    }
    if (r.status == ConfigStatus::corrupt) {
        // never over an earlier copy: rename replaces an existing file on some systems
        std::string aside = file + ".bad-" + timestamp();
        for (int n = 2; ps2::files::exists(aside) && n < 1000; ++n) aside = file + ".bad-" + timestamp() + "-" + std::to_string(n);
        std::error_code ec;
        std::filesystem::rename(ps2::files::native(file), ps2::files::native(aside), ec);
        if (ec) {
            r.writable = false;
            r.notice = "The configuration file is damaged and could not be set aside (" + ec.message() + "). Defaults are used.";
        } else {
            r.notice = "The configuration file was damaged. It was kept as " + ps2::files::utf8(ps2::files::native(aside).filename()) +
                       " and the defaults are used.";
        }
        std::fprintf(stderr, "[config] %s\n", r.notice.c_str());
        return r;
    }
    const auto version = doc.find("format_version");
    if (version == doc.end() || !version->is_number_integer() || version->get<long long>() < 1) {
        // no usable version: treat it as this version, the values are still checked one by one
        r.defaulted.push_back("format_version");
    } else if (version->get<long long>() > kConfigFormat) {
        r.status = ConfigStatus::newer_format;
        r.writable = false;
        r.notice = "The configuration was written by a newer version of this program. It is used where possible but not changed.";
    }
    const auto id = doc.find("game_id");
    if (id != doc.end() && (!id->is_string() || id->get<std::string>() != game_id)) {
        r.status = ConfigStatus::wrong_game;
        r.writable = false;
        r.notice = "The configuration file belongs to another game. Defaults are used and the file is left as it is.";
        return r;
    }
    read_values(doc, c, r);
    c.document = std::move(doc);
    if (r.status != ConfigStatus::newer_format) r.status = ConfigStatus::loaded;
    if (!r.defaulted.empty()) {
        std::string keys;
        for (const std::string &k : r.defaulted) keys += (keys.empty() ? "" : ", ") + k;
        std::fprintf(stderr, "[config] unusable values replaced by defaults: %s\n", keys.c_str());
    }
    return r;
}

bool save_config(const std::string &file, const std::string &game_id, Config &c, std::string &error) {
    nlohmann::json doc = c.document.is_object() ? c.document : nlohmann::json::object();
    doc["format_version"] = kConfigFormat;
    doc["game_id"] = game_id;
    if (!doc["disc"].is_object()) doc["disc"] = nlohmann::json::object();
    doc["disc"]["path"] = c.disc_path;
    if (!doc["memcards"].is_object()) doc["memcards"] = nlohmann::json::object();
    doc["memcards"]["slot1"] = c.memcard_slot1;
    if (!doc["window"].is_object()) doc["window"] = nlohmann::json::object();
    if (c.window_width && c.window_height) {
        doc["window"]["width"] = c.window_width;
        doc["window"]["height"] = c.window_height;
    }
    doc["window"]["fullscreen"] = c.fullscreen;
    for (const char *group : {"graphics", "audio", "menu", "input"})
        if (!doc[group].is_object()) doc[group] = nlohmann::json::object();
    doc["graphics"]["render_scale"] = c.render_scale;
    doc["graphics"]["widescreen"] = c.widescreen;
    doc["audio"]["volume"] = c.volume;
    doc["audio"]["mute"] = c.mute;
    doc["audio"]["device"] = c.audio_device;
    doc["graphics"]["vsync"] = c.vsync;
    doc["graphics"]["effects"] = c.effects == 2 ? "off" : c.effects == 1 ? "reduced" : "original";
    doc["menu"]["dim"] = c.menu_dim;
    doc["menu"]["opacity"] = c.menu_opacity;
    doc["menu"]["theme"] = c.menu_theme;
    doc["input"]["deadzone_left"] = c.deadzone_left;
    doc["input"]["deadzone_right"] = c.deadzone_right;
    doc["input"]["rumble"] = c.rumble;
    // empty: every control has its default, and nothing unusable stays behind
    if (c.keyboard.empty()) doc["input"].erase("keyboard");
    else {
        nlohmann::json keys = nlohmann::json::object();
        for (const auto &[control, names] : c.keyboard) keys[control] = names;
        doc["input"]["keyboard"] = std::move(keys);
    }
    if (c.controller.empty()) doc["input"].erase("controller");
    else {
        nlohmann::json pad = nlohmann::json::object();
        for (const auto &[control, name] : c.controller) pad[control] = name;
        doc["input"]["controller"] = std::move(pad);
    }
    if (!doc["mods"].is_object()) doc["mods"] = nlohmann::json::object();
    doc["mods"]["enabled"] = c.mods_enabled;
    // invalid UTF-8 in a path must not throw: replace it in the file instead
    const std::string text = doc.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) + "\n";
    if (!ps2::files::write_atomic(file, text.data(), text.size(), &error)) return false;
    c.document = std::move(doc);
    return true;
}

}
