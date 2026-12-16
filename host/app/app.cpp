#include "app.hpp"

#include "config.hpp"
#include "effects.hpp"
#include "manifest.hpp"
#include "mods.hpp"
#include "paths.hpp"
#include "relaunch.hpp"
#include "run_log.hpp"
#include "save_states.hpp"

#include "../window.hpp"

#include "ps2/disc_check.hpp"
#include "ps2/files.hpp"
#include "ps2/system.hpp"
#include "ps2ui/ps2ui.hpp"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

#ifndef PS2_VERSION
#define PS2_VERSION "unknown"
#endif

namespace app {

namespace {

namespace dc = ps2::disc_check;

struct App {
    Manifest manifest;
    Storage storage;
    Config config;
    ConfigLoad config_load;
    std::string disc_path;  // the selection the menu shows
    dc::Report report;
    std::vector<std::string> notices;  // things the player should know (configuration, storage)
    MenuArgs args;
    int running_scale = 1;  // the renderer's resolution in this run
    bool scale_locked = false;
    mods::Found mods;       // the mods found at the start
    mods::Found cheats;     // the cheats found when the game starts (patch group n + 1: cheats.mods[n])
    std::uint64_t cheats_on = 0;
    bool dialog_failed = false;  // the system's file dialog failed once: the UI's own browser from then on
};

std::string file_name(const std::string &path) {
    const std::string name = ps2::files::utf8(ps2::files::native(path).filename());
    return name.empty() ? path : name;
}

std::string parent_folder(const std::string &path) {
    if (path.empty()) return {};
    std::error_code ec;
    const std::filesystem::path parent = ps2::files::native(path).parent_path();
    return std::filesystem::is_directory(parent, ec) ? ps2::files::utf8(parent) : std::string();
}

// Why Start game cannot be used, or empty when it can.
std::string start_problem(const App &a) {
    if (!a.manifest.boot_from_disc) return "This build starts only from the command line: its boot program is not the disc's own.";
    if (a.manifest.programs.empty()) return "This build lists no program to check a disc image against. Start it from the command line.";
    if (!a.storage.writable) return "Cannot save: " + a.storage.error;
    if (a.disc_path.empty()) return "Choose the game's disc image first.";
    if (a.report.result != dc::Result::ok) return "The disc image cannot be used. Choose another one.";
    return {};
}

void refresh(App &a) {
    ps2ui::MainMenuState s;
    s.native_dialog = ps2ui::native_dialog_available() && !a.dialog_failed;
    s.disc_name = a.disc_path.empty() ? "none" : file_name(a.disc_path);
    if (a.disc_path.empty()) {
        s.disc_message = "No disc image chosen yet. Choose the game's disc image (.iso) or drop it onto this window.";
    } else {
        s.disc_message = dc::describe(a.report, a.manifest.programs) + "\n" + a.disc_path;
    }
    s.start_hint = start_problem(a);
    s.can_play = s.start_hint.empty();
    ps2ui::update_main_menu(s);
}

bool save(App &a) {
    if (!a.storage.writable || !a.config_load.writable) return false;
    const WindowState w = window_state();
    if (w.width > 0 && w.height > 0) {
        a.config.window_width = w.width;
        a.config.window_height = w.height;
    }
    a.config.fullscreen = w.fullscreen;
    std::string error;
    if (!save_config(a.storage.config_file, a.manifest.game_id, a.config, error)) {
        std::fprintf(stderr, "[app] configuration not saved: %s\n", error.c_str());
        return false;
    }
    std::fprintf(stderr, "[app] configuration saved: %s\n", a.storage.config_file.c_str());
    return true;
}

// ---- settings

ps2ui::Settings current_settings(const App &a) {
    ps2ui::Settings s;
    s.render_scale = a.config.render_scale;
    s.widescreen = a.args.widescreen || a.config.widescreen;
    s.fullscreen = window_state().fullscreen;
    s.volume = a.config.volume;
    s.mute = a.config.mute;
    s.vsync = a.config.vsync;
    s.effects = a.config.effects;
    s.audio_device = a.config.audio_device;
    s.menu_dim = a.config.menu_dim;
    s.menu_opacity = a.config.menu_opacity;
    s.menu_theme = a.config.menu_theme;
    s.deadzone_left = a.config.deadzone_left;
    s.deadzone_right = a.config.deadzone_right;
    s.rumble = a.config.rumble;
    return s;
}

// The saved bindings over the defaults, with the deadzones and the vibration.
void apply_input(const Config &c) {
    input::Map map = input::defaults();
    input::read_names(map, c.keyboard, c.controller);
    map.deadzone[0] = c.deadzone_left;
    map.deadzone[1] = c.deadzone_right;
    map.rumble = c.rumble;
    set_input_map(map);
}

// The slider's percent on a squared curve: the steps sound more even than on a straight line.
void apply_volume(const Config &c) {
    const float v = static_cast<float>(c.volume) / 100.0f;
    set_audio_volume(c.mute ? 0.0f : v * v);
}

void change_settings(App &a, const ps2ui::Settings &s) {
    if (s.fullscreen != window_state().fullscreen) set_fullscreen(s.fullscreen);
    if (!a.scale_locked) a.config.render_scale = std::clamp(s.render_scale, 1, kMaxRenderScale);
    if (!a.args.widescreen) {
        a.config.widescreen = s.widescreen;
        // before the game starts it takes the value at once; a running game keeps the one it started with
        if (ps2ui::main_menu_visible()) ps2::g_options.widescreen = s.widescreen;
    }
    a.config.volume = s.volume;
    a.config.mute = s.mute;
    a.config.vsync = s.vsync;
    ps2::set_vsync(s.vsync);
    a.config.effects = s.effects;
    ps2::set_effect_level(s.effects);
    a.config.audio_device = s.audio_device;
    set_audio_device(s.audio_device);
    a.config.menu_dim = s.menu_dim;
    a.config.menu_opacity = s.menu_opacity;
    a.config.menu_theme = s.menu_theme;
    a.config.deadzone_left = std::clamp(s.deadzone_left, 0, kMaxDeadzone);
    a.config.deadzone_right = std::clamp(s.deadzone_right, 0, kMaxDeadzone);
    a.config.rumble = std::clamp(s.rumble, 0, 100);
    input::Map map = input_map();
    map.deadzone[0] = a.config.deadzone_left;
    map.deadzone[1] = a.config.deadzone_right;
    map.rumble = a.config.rumble;
    set_input_map(map);
    apply_volume(a.config);
    save(a);
}

// Command-line options the program passes on when it starts itself again.
std::vector<std::string> restart_args(const App &a, bool play) {
    std::vector<std::string> args{"--menu"};
    if (a.args.widescreen) args.push_back("--widescreen");
    if (play) args.push_back("--play");
    if (!a.args.disc.empty()) {  // the launcher's disc image, or what the player chose instead since
        args.push_back("--disc");
        args.push_back(a.disc_path);
    }
    return args;
}

// A disc image the player chose (dialog, typed path, dropped file). A good one becomes the selection
// and is saved; a bad one is explained, and a good earlier selection stays.
void choose(App &a, const std::string &path) {
    if (path.empty()) return;
    dc::Report r = dc::inspect(path, a.manifest.programs);
    std::fprintf(stderr, "[app] disc image %s: %s\n", path.c_str(), dc::describe(r, a.manifest.programs).c_str());
    if (r.result != dc::Result::ok && a.report.result == dc::Result::ok && !a.disc_path.empty()) {
        ps2ui::notify("This disc image cannot be used", dc::describe(r, a.manifest.programs) + "\nThe previous disc image stays selected.", 9000);
        return;
    }
    a.disc_path = path;
    a.report = std::move(r);
    if (a.report.result == dc::Result::ok) {
        a.config.disc_path = path;
        save(a);
    } else {
        ps2ui::notify("This disc image cannot be used", dc::describe(a.report, a.manifest.programs), 9000);
    }
    refresh(a);
}

// The system's file dialog where there is one; otherwise, or once it failed (a Linux system without
// the desktop portal's file chooser, such as the Steam Deck's game mode), the UI's own browser.
void browse(App &a) {
    if (!ps2ui::native_dialog_available() || a.dialog_failed) {
        ps2ui::open_file_browser(parent_folder(a.disc_path));
        return;
    }
    std::string path, error;
    switch (ps2ui::choose_disc_image(parent_folder(a.disc_path), path, error)) {
    case ps2ui::DialogResult::chosen: choose(a, path); break;
    case ps2ui::DialogResult::cancelled: break;  // the selection stays as it was
    case ps2ui::DialogResult::failed:
        std::fprintf(stderr, "[app] file dialog failed (%s): using the built-in browser from now on\n", error.c_str());
        a.dialog_failed = true;
        refresh(a);
        ps2ui::open_file_browser(parent_folder(a.disc_path));
        break;
    }
}

// ---- mods

std::string mods_folder(const App &a) { return ps2::files::utf8(ps2::files::native(a.storage.config_dir) / "mods"); }

bool mod_enabled(const App &a, const std::string &id) {
    return std::find(a.config.mods_enabled.begin(), a.config.mods_enabled.end(), id) != a.config.mods_enabled.end();
}

// What the Mods page says about a mod.
std::string mod_text(const mods::Mod &m) {
    std::string text = m.description;
    const auto add = [&](const std::string &part) { text += (text.empty() ? "" : " ") + part; };
    if (!m.author.empty()) add("By " + m.author + ".");
    if (m.code)
        add("It changes the game's code, which only takes effect in a port translated again with it (scripts/port.py --pnach), "
            "so it cannot be switched on here.");
    if (!m.skipped.empty())
        add(std::to_string(m.skipped.size()) + (m.skipped.size() == 1 ? " line" : " lines") + " left out (" + m.skipped.front() +
            (m.skipped.size() > 1 ? ", ..." : "") + ").");
    add(m.player ? "From your mods folder." : "Comes with this port.");
    return text;
}

// A file:// address for SDL_OpenURL, the path's bytes outside the plain ones written as %XX.
std::string file_url(const std::string &path) {
    std::string url = "file:///";
    static const char *const digits = "0123456789ABCDEF";
    for (unsigned char c : path) {
        if (c == '\\') c = '/';
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || std::strchr("/-_.~:", c)) url += static_cast<char>(c);
        else url += {'%', digits[c >> 4], digits[c & 15]};
    }
    if (url.compare(0, 9, "file:////") == 0) url.erase(7, 1);  // a POSIX path starts with its own /
    return url;
}

void find_mods(App &a) {
    std::uint32_t crc = 0;
    if (a.report.result == dc::Result::ok && !a.report.executable.empty()) crc = mods::program_crc(a.report.executable);
    a.mods = mods::scan({{ps2::files::utf8(ps2::files::native(executable_dir()) / "mods"), false}, {mods_folder(a), true}}, a.manifest.game_id, crc,
                        [](std::uint32_t address) { return ps2::translated_address(address); });
    std::size_t code = 0;
    for (const mods::Mod &m : a.mods.mods) code += m.code ? 1 : 0;
    std::fprintf(stderr, "[mods] %zu found (%zu change code), %zu files left out\n", a.mods.mods.size(), code, a.mods.problems.size());
    for (const std::string &p : a.mods.problems) std::fprintf(stderr, "[mods] left out: %s\n", p.c_str());

    ps2ui::ModsHost host;
    for (const mods::Mod &m : a.mods.mods) host.mods.push_back({m.id, m.name, mod_text(m), !m.code});
    host.folder = mods_folder(a);
    host.problems = a.mods.problems;
    App *self = &a;
    host.enabled = [self](const std::string &id) { return mod_enabled(*self, id); };
    host.set = [self](const std::string &id, bool on) {
        std::vector<std::string> &list = self->config.mods_enabled;
        list.erase(std::remove(list.begin(), list.end(), id), list.end());
        if (on) list.push_back(id);
        std::fprintf(stderr, "[mods] %s %s\n", id.c_str(), on ? "on" : "off");
        save(*self);
    };
    if (a.storage.writable)
        host.open_folder = [self] {
            const std::string folder = mods_folder(*self);
            std::error_code ec;
            std::filesystem::create_directories(ps2::files::native(folder), ec);
            if (ec || SDL_OpenURL(file_url(folder).c_str()) != 0)
                ps2ui::notify("Cannot open the mods folder", folder + (ec ? "\n" + ec.message() : std::string()), 8000);
        };
    ps2ui::set_mods_host(std::move(host));
}

// The patches of the mods switched on, for the game about to start.
void apply_mods(const App &a) {
    std::vector<ps2::Patch> patches = mods::runtime_patches(a.mods.mods, a.config.mods_enabled);
    std::size_t on = 0;
    for (const mods::Mod &m : a.mods.mods)
        if (!m.code && mod_enabled(a, m.id)) {
            ++on;
            std::fprintf(stderr, "[mods] on: %s (%zu patches)\n", m.id.c_str(), m.patches.size());
        }
    if (on) std::fprintf(stderr, "[mods] %zu mods on, %zu patches\n", on, patches.size());
    ps2::g_options.patches.insert(ps2::g_options.patches.end(), patches.begin(), patches.end());
}

std::string effects_folder() { return ps2::files::utf8(ps2::files::native(executable_dir()) / "effects"); }

// The game's picture effects (an effects file next to the program, host/app/effects.hpp): the
// draws that make them follow the Graphics menu's choice from the first frame.
void start_effects(App &a) {
    std::uint32_t crc = 0;
    if (a.report.result == dc::Result::ok && !a.report.executable.empty()) crc = mods::program_crc(a.report.executable);
    const effects::Effects e = effects::find(effects_folder(), a.manifest.game_id, crc);
    for (const std::string &p : e.problems) std::fprintf(stderr, "[effects] left out: %s\n", p.c_str());
    if (e.name.empty()) return;
    ps2::set_effect_rules(e.rules);
    ps2::set_effect_level(a.config.effects);
    std::fprintf(stderr, "[effects] %s: %zu draws, %s\n", e.name.c_str(), e.rules.size(), a.config.effects == 2 ? "off" : a.config.effects == 1 ? "reduced" : "original");
}

std::string cheats_folder(const App &a) { return ps2::files::utf8(ps2::files::native(a.storage.config_dir) / "cheats"); }

// Cheats: PCSX2 patch files in a cheats folder next to the program (the port's) and in the
// player's; each [section] is a switch on the in-game menu's Cheats page that works at once. Their
// patches go into the game's patch list as switchable groups, written every frame while on. Off
// when a game starts.
void start_cheats(App &a) {
    std::uint32_t crc = 0;
    if (a.report.result == dc::Result::ok && !a.report.executable.empty()) crc = mods::program_crc(a.report.executable);
    a.cheats = mods::scan({{ps2::files::utf8(ps2::files::native(executable_dir()) / "cheats"), false}, {cheats_folder(a), true}}, a.manifest.game_id,
                          crc, [](std::uint32_t address) { return ps2::translated_address(address); });
    a.cheats_on = 0;
    ps2::set_patch_groups(0);
    ps2ui::ModsHost host;
    std::size_t group = 0;
    for (mods::Mod &m : a.cheats.mods) {
        std::string text = m.description;
        const bool usable = !m.code && group < 64;
        if (m.code) text += std::string(text.empty() ? "" : " ") + "It changes the game's code, which takes effect only in a port translated again with it.";
        else if (!usable) text += std::string(text.empty() ? "" : " ") + "More than 64 cheats: this one is left out.";
        if (usable) {
            ++group;
            for (ps2::Patch p : m.patches) {
                p.group = static_cast<std::uint8_t>(group);
                p.place = 1;  // every frame while on, whatever the file says
                ps2::g_options.patches.push_back(p);
            }
        }
        host.mods.push_back({m.id, m.name, text, usable});
    }
    std::fprintf(stderr, "[cheats] %zu found, %zu switchable\n", a.cheats.mods.size(), group);
    for (const std::string &p : a.cheats.problems) std::fprintf(stderr, "[cheats] left out: %s\n", p.c_str());
    host.folder = cheats_folder(a);
    host.problems = a.cheats.problems;
    App *self = &a;
    // the cheat's group: its place among the switchable ones
    const auto group_of = [self](const std::string &id) {
        int n = 0;
        for (const mods::Mod &m : self->cheats.mods) {
            if (m.code) continue;
            if (m.id == id) return n < 64 ? n : -1;
            ++n;
        }
        return -1;
    };
    host.enabled = [self, group_of](const std::string &id) {
        const int n = group_of(id);
        return n >= 0 && (self->cheats_on >> n & 1);
    };
    host.set = [self, group_of](const std::string &id, bool on) {
        const int n = group_of(id);
        if (n < 0) return;
        if (on) self->cheats_on |= std::uint64_t{1} << n;
        else self->cheats_on &= ~(std::uint64_t{1} << n);
        ps2::set_patch_groups(self->cheats_on);
        std::fprintf(stderr, "[cheats] %s %s\n", id.c_str(), on ? "on" : "off");
    };
    if (a.storage.writable)
        host.open_folder = [self] {
            const std::string folder = cheats_folder(*self);
            std::error_code ec;
            std::filesystem::create_directories(ps2::files::native(folder), ec);
            if (ec || SDL_OpenURL(file_url(folder).c_str()) != 0)
                ps2ui::notify("Cannot open the cheats folder", folder + (ec ? "\n" + ec.message() : std::string()), 8000);
        };
    ps2ui::set_cheats_host(std::move(host));
}

// Save states sit beside the memory cards, in the player's game data.
void start_save_states(const App &a) {
    if (!a.storage.writable) return;
    save_states::start(ps2::files::utf8(ps2::files::native(a.storage.memcard_dir).parent_path() / "states"));
    ps2ui::SaveStatesHost host;
    host.slots = save_states::kSlots;
    host.quick_keys = "F5 saves, F8 loads";
    host.when = save_states::when;
    host.save = [](int slot) { save_states::save(slot); };
    host.load = [](int slot) { save_states::load(slot); };
    ps2ui::set_save_states_host(std::move(host));
    set_game_hooks(save_states::on_key, save_states::tick);
}

std::string memcard_path(const App &a) {
    const std::filesystem::path card = ps2::files::native(a.config.memcard_slot1);
    if (card.is_absolute()) return a.config.memcard_slot1;
    return ps2::files::utf8(ps2::files::native(a.storage.memcard_dir) / card);
}

void message_box(const std::string &title, const std::string &text) {
    std::fprintf(stderr, "[app] %s: %s\n", title.c_str(), text.c_str());
#ifdef PS2_TEST_HOOKS
    if (std::getenv("PS2_MENU_TEST")) return;  // automated tests: the log line is enough, nobody clicks
#endif
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), text.c_str(), nullptr);
}

#ifdef PS2_TEST_HOOKS
// PS2_MENU_TEST=<menu ms>,<game ms>,<cycles>: starts the game from the main menu after <menu ms>,
// the window host returns to the main menu after <game ms>, <cycles> times; then it quits.
// PS2_MENU_TEST_DONE counts the cycles across the restarts. PS2_MENU_TEST_CHOOSE=<path> chooses a
// disc image at the start the way the file dialog, drag and drop or the path field do. When Play is
// refused, the test quits instead of trying again. PS2_MENU_TEST_SET="<name>=<value> ..." changes
// settings at the start the way the menu rows do (render_scale, widescreen, fullscreen, volume, mute).
struct MenuTest {
    int menu_ms = 0, game_ms = 0, cycles = 0, done = 0;
    std::string choose;
    std::uint64_t start = 0;
    bool on = false;
    void parse() {
        const char *spec = std::getenv("PS2_MENU_TEST");
        on = spec && std::sscanf(spec, "%d,%d,%d", &menu_ms, &game_ms, &cycles) == 3;
        if (const char *d = std::getenv("PS2_MENU_TEST_DONE")) done = std::atoi(d);
        if (const char *c = std::getenv("PS2_MENU_TEST_CHOOSE")) choose = c;
        start = SDL_GetTicks64();
    }
    ps2ui::Action step() const {
        if (!on || SDL_GetTicks64() - start < static_cast<std::uint64_t>(menu_ms)) return ps2ui::Action::none;
        return done < cycles ? ps2ui::Action::play : ps2ui::Action::quit;
    }
};
#endif

}

int run_main_menu(const MenuArgs &args) {
    // a launcher (Steam, a shortcut) shows no stderr: it goes into a log file in the storage folder too
    run_log::start();
    App a;
    a.manifest = load_manifest();
    a.storage = find_storage(a.manifest.game_id);
    if (a.storage.writable) {
        const std::string logs = ps2::files::utf8(ps2::files::native(a.storage.config_dir) / "logs");
        run_log::open(logs);
#ifdef PS2_DIAGNOSTICS
        // a diagnostics build records by itself, next to the logs (PS2_DIAG names another folder)
        if (const char *diag = std::getenv("PS2_DIAG"); !diag || !*diag) {
            const std::string where = ps2::files::utf8(ps2::files::native(logs) / "diag");
#ifdef _WIN32
            _putenv_s("PS2_DIAG", where.c_str());
#else
            setenv("PS2_DIAG", where.c_str(), 1);
#endif
        }
#endif
    }
    std::fprintf(stderr, "[app] %s (%s), %s storage: %s\n", a.manifest.title.c_str(), a.manifest.game_id.c_str(), a.storage.portable ? "portable" : "standard",
                 a.storage.config_dir.c_str());
    if (!a.storage.writable) a.notices.push_back(a.storage.error);
    if (!a.storage.config_file.empty() && a.storage.writable) {
        a.config_load = load_config(a.storage.config_file, a.manifest.game_id, a.config);
        if (!a.config_load.notice.empty()) a.notices.push_back(a.config_load.notice);
    }
    // what graphics and the game read when they start
    a.args = args;
    ps2::g_options.widescreen = args.widescreen || a.config.widescreen;
    std::string scale_lock, widescreen_lock;
    if (const char *env = std::getenv("PS2_SCALE"); env && *env) {
        a.scale_locked = true;
        a.running_scale = std::clamp(std::atoi(env), 1, kMaxRenderScale);
        scale_lock = "Set to " + std::to_string(a.running_scale) + "x by the variable PS2_SCALE for this run. Without it, the choice here applies.";
    } else {
        a.running_scale = a.config.render_scale;
        ps2::g_options.render_scale = static_cast<std::uint32_t>(a.config.render_scale);
    }
    if (args.widescreen) widescreen_lock = "Turned on by --widescreen on the command line for this run.";
    set_audio_device(a.config.audio_device);
    ps2::set_vsync(a.config.vsync);
    if (!open_window(a.config.fullscreen, a.config.window_width, a.config.window_height)) return 1;
    apply_volume(a.config);
    apply_input(a.config);
    if (!start_window() || !ps2ui::active()) {
        message_box(a.manifest.title, "The main menu needs WebGPU (Vulkan, Direct3D 12 or Metal), which is not available here. "
                                      "The game can still be started from the command line.");
        close_window();
        return 1;
    }
    set_window_title(a.manifest.title);
    {
        ps2ui::SettingsHost host;
        App *self = &a;
        host.get = [self] { return current_settings(*self); };
        host.set = [self](const ps2ui::Settings &s) { change_settings(*self, s); };
        host.running_scale = a.running_scale;
        host.audio_devices = audio_devices();
        host.scale_lock = scale_lock;
        host.widescreen_lock = widescreen_lock;
        // the row's name before a disc is chosen: the file's game id is enough for that
        const effects::Effects e = effects::find(effects_folder(), a.manifest.game_id, 0);
        host.effects_name = e.name;
        host.effects_description = e.description;
        ps2ui::set_settings_host(std::move(host));
        // the Controls pages change the window's bindings; each change is saved
        set_ui_input_host([self] {
            input::write_names(input_map(), self->config.keyboard, self->config.controller);
            save(*self);
        });
    }

    ps2ui::AppInfo info;
    info.title = a.manifest.title;
    info.subtitle = a.manifest.subtitle;
    info.game_id = a.manifest.game_id;
    if (!a.manifest.programs.empty()) info.region = dc::region_of(a.manifest.programs[0].serial);
    info.version = PS2_VERSION;
    info.theme = a.manifest.theme;
    // the build's look next to the program, then the player's in the game's folder
    info.theme_files = {ps2::files::utf8(ps2::files::native(executable_dir()) / "theme" / "theme.ini"),
                        ps2::files::utf8(ps2::files::native(a.storage.config_dir) / "theme" / "theme.ini")};
    info.storage = std::string(a.storage.portable ? "Portable mode: " : "User folder: ") + a.storage.config_dir;
    ps2ui::set_app_info(info);
    if (!args.disc.empty() || !a.config.disc_path.empty()) {
        // a launcher's disc image counts for this run; the menu's own choice stays in the configuration
        a.disc_path = args.disc.empty() ? a.config.disc_path : args.disc;
        a.report = dc::inspect(a.disc_path, a.manifest.programs);
        std::fprintf(stderr, "[app] disc image from %s %s: %s\n", args.disc.empty() ? "the configuration" : "the command line", a.disc_path.c_str(), dc::describe(a.report, a.manifest.programs).c_str());
    }
    // the program's CRC (from the disc, when it is there) tells patch files of another version
    find_mods(a);
    ps2ui::show_main_menu();
    refresh(a);
    if (!a.notices.empty()) {
        std::string body;
        for (const std::string &n : a.notices) {
            std::fprintf(stderr, "[app] notice: %s\n", n.c_str());
            body += (body.empty() ? "" : "\n") + n;
        }
        ps2ui::notify("Please note", body, 12000);
    }

#ifdef PS2_TEST_HOOKS
    MenuTest test;
    test.parse();
    if (test.on && !test.choose.empty()) choose(a, test.choose);
    if (const char *list = std::getenv("PS2_MENU_TEST_SET"); test.on && list) {
        ps2ui::Settings s = current_settings(a);
        std::istringstream specs(list);
        std::string spec;
        while (specs >> spec) {
            const auto eq = spec.find('=');
            const std::string name = spec.substr(0, eq);
            const int value = eq == std::string::npos ? 1 : std::atoi(spec.c_str() + eq + 1);
            if (name == "render_scale") s.render_scale = value;
            else if (name == "widescreen") s.widescreen = value != 0;
            else if (name == "fullscreen") s.fullscreen = value != 0;
            else if (name == "volume") s.volume = value;
            else if (name == "mute") s.mute = value != 0;
            else if (name == "vsync") s.vsync = value != 0;
            else if (name == "effects") s.effects = value;
            else std::fprintf(stderr, "[app] PS2_MENU_TEST_SET: unknown setting %s\n", name.c_str());
        }
        change_settings(a, s);
        std::fprintf(stderr, "[app] menu test: settings scale %d widescreen %d fullscreen %d volume %d mute %d vsync %d effects %d\n", a.config.render_scale,
                     a.config.widescreen ? 1 : 0, window_state().fullscreen ? 1 : 0, a.config.volume, a.config.mute ? 1 : 0, a.config.vsync ? 1 : 0, a.config.effects);
    }
#endif
    // --play: the restart that applied a new resolution goes straight on into the game
    bool play = args.play && start_problem(a).empty();
    if (args.play && !play) std::fprintf(stderr, "[app] cannot start at once: %s\n", start_problem(a).c_str());
    while (!play && menu_frame()) {
        if (std::string dropped = take_dropped_file(); !dropped.empty()) choose(a, dropped);
        ps2ui::Action action = ps2ui::take_action();
#ifdef PS2_TEST_HOOKS
        if (action == ps2ui::Action::none) action = test.step();
#endif
        switch (action) {
        case ps2ui::Action::play: {
            const std::string problem = start_problem(a);
            play = problem.empty();
            if (!play) std::fprintf(stderr, "[app] cannot start: %s\n", problem.c_str());
#ifdef PS2_TEST_HOOKS
            if (!play && test.on) {
                save(a);
                close_window();
                std::fprintf(stderr, "[app] menu test: quit after the refused start\n");
                return 0;
            }
#endif
            break;
        }
        case ps2ui::Action::browse: browse(a); break;
        case ps2ui::Action::enter_path: choose(a, ps2ui::take_path()); break;
        case ps2ui::Action::quit:
            save(a);
            close_window();
            std::fprintf(stderr, "[app] quit from the main menu\n");
            return 0;
        default: break;
        }
    }
    if (!play) {  // the window was closed
        save(a);
        close_window();
        std::fprintf(stderr, "[app] window closed in the main menu\n");
        return 0;
    }

    // a new resolution needs fresh graphics: the program starts again and goes straight into the game
    if (!a.scale_locked && a.config.render_scale != a.running_scale) {
        save(a);
        close_window();
        std::string error;
        std::fprintf(stderr, "[app] restarting for the internal resolution %dx\n", a.config.render_scale);
        if (relaunch(restart_args(a, true), error)) return 0;
        message_box(a.manifest.title, "The program could not start again with the new resolution: " + error + "\nPlease start it again.");
        return 1;
    }

    // ---- the game, in the same window and on the same device
    save(a);
    ps2::g_options.disc_path = a.disc_path;
    ps2::g_options.memcard_path = memcard_path(a);
    // code the translation lacks runs in the interpreter instead of stopping the game; nothing is
    // written next to the player's disc image (the command line's learning mode stays off)
    ps2::g_options.interpret = true;
    // a slow drive must not stall picture or sound (host/main.cpp; not with a frame limit)
    ps2::g_options.background_disc = !ps2::g_options.max_frames;
    apply_mods(a);
    start_cheats(a);
    start_effects(a);
    start_save_states(a);
    ps2ui::hide_main_menu();
    set_window_title(a.manifest.title);
#ifdef PS2_TEST_HOOKS
    // PS2_MENU_TEST_PRESSES="<frame>:<buttons>[:<frames>] ...": what --press gives the command line, for
    // timing a game started from the main menu with the same input
    if (const char *list = std::getenv("PS2_MENU_TEST_PRESSES")) {
        std::istringstream specs(list);
        std::string spec;
        while (specs >> spec) {
            ps2::Press press;
            if (ps2::parse_press(spec, press)) ps2::g_options.presses.push_back(press);
            else std::fprintf(stderr, "[app] PS2_MENU_TEST_PRESSES: cannot read %s\n", spec.c_str());
        }
    }
    if (test.on) {
        const std::string done = std::to_string(test.done + 1);
#ifdef _WIN32
        _putenv_s("PS2_MENU_TEST_DONE", done.c_str());
#else
        setenv("PS2_MENU_TEST_DONE", done.c_str(), 1);
#endif
    }
#endif
    App *self = &a;
    set_game_exit_hooks(
        [self](bool) { save(*self); },
        [self](bool to_menu) {
            if (!to_menu) return;
            std::string error;
            if (!relaunch(restart_args(*self, false), error))
                message_box("Cannot return to the main menu", "The game was closed, but the program could not start again: " + error +
                                                                  "\nYour memory card and settings were saved. Please start the program again.");
        });
    const std::vector<std::uint8_t> executable = std::move(a.report.executable);
    const std::string boot = a.report.boot;
    std::fprintf(stderr, "[app] starting %s from %s\n", boot.c_str(), a.disc_path.c_str());
    return run_game([executable, boot]() -> int {
        std::uint32_t entry = 0;
        if (!ps2::load_elf_data(executable, entry)) {
            std::fprintf(stderr, "[app] the disc's program is not an executable\n");
            return 1;
        }
        ps2::boot(entry, {boot});
        return ps2::run();
    });
}

}
