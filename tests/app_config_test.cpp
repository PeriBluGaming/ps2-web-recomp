#include "app/config.hpp"
#include "app/manifest.hpp"
#include "app/paths.hpp"
#include "theme_file.hpp"

#include "ps2/files.hpp"

#include <cstdio>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

// The main menu's configuration, manifest and storage folders, on files made here: the first start
// without a configuration, a valid one, a damaged one (set aside, never lost), one of another game
// or a newer format (never overwritten), unusable values, keys of later versions (kept), paths with
// spaces and non-ASCII characters, and portable mode next to the test executable.

namespace fs = std::filesystem;
namespace files = ps2::files;

namespace {

void remove_tree(const fs::path &dir) {
    std::error_code ec;
#ifdef _WIN32
    fs::remove_all(fs::path(L"\\\\?\\" + fs::absolute(dir, ec).native()), ec);
#else
    fs::remove_all(dir, ec);
#endif
}

bool write_text(const std::string &path, const std::string &text) { return files::write_atomic(path, text.data(), text.size()); }

std::string read_text(const std::string &path) {
    std::vector<std::uint8_t> bytes;
    if (!files::read_all(path, bytes, 1u << 20)) return {};
    return {bytes.begin(), bytes.end()};
}

int count_aside(const std::string &dir) {
    int n = 0;
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(files::native(dir), ec))
        if (files::utf8(e.path().filename()).rfind("config.json.bad-", 0) == 0) ++n;
    return n;
}

}

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const char *message) {
        if (!ok) {
            std::fprintf(stderr, "FAIL: %s\n", message);
            ++failures;
        }
    };

    std::error_code ec;
    const fs::path base = fs::temp_directory_path() / ("ps2 app config " + std::to_string(std::random_device{}()));
    const std::string dir = files::utf8(base) + "/Spielst\xC3\xA4nde \xE3\x82\xB2\xE3\x83\xBC\xE3\x83\xA0";
    fs::create_directories(files::native(dir), ec);
    check(!ec, "test folder created");
    const std::string file = dir + "/config.json";
    const std::string id = "SLUS-12345";

    // first start: no file
    app::Config c;
    app::ConfigLoad r = app::load_config(file, id, c);
    check(r.status == app::ConfigStatus::missing && r.writable && r.notice.empty(), "a missing configuration is no error");
    check(c.disc_path.empty() && c.memcard_slot1 == "slot1.ps2" && c.window_width == 0 && !c.fullscreen, "defaults");

    // save and load again, with a path holding spaces and non-ASCII characters
    const std::string disc = "D:\\Spiele\\PS2 Sammlung\\\xC3\x9C" "ber \xE6\xB8\xAC\xE8\xA9\xA6\\game disc.iso";
    c.disc_path = disc;
    c.window_width = 1600;
    c.window_height = 900;
    c.fullscreen = true;
    std::string error;
    check(app::save_config(file, id, c, error), "the configuration is saved");
    check(!files::exists(file + ".tmp"), "no temporary file is left");
    app::Config again;
    r = app::load_config(file, id, again);
    check(r.status == app::ConfigStatus::loaded && r.defaulted.empty(), "it loads again");
    check(again.disc_path == disc && again.window_width == 1600 && again.window_height == 900 && again.fullscreen, "with every value");
    const std::string saved = read_text(file);
    check(saved.find("\"format_version\": 1") != std::string::npos && saved.find("\"game_id\": \"SLUS-12345\"") != std::string::npos,
          "the file names its format and game");

    // keys of a later, fuller configuration are kept when this version writes the file
    write_text(file, R"({"format_version": 1, "game_id": "SLUS-12345", "disc": {"path": "a.iso", "recent": ["b.iso"]},
                         "graphics": {"upscale": 3}, "window": {"width": 1280, "height": 720, "vsync": false}})");
    r = app::load_config(file, id, c);
    check(r.status == app::ConfigStatus::loaded && c.disc_path == "a.iso" && c.window_width == 1280, "a file with unknown keys loads");
    c.disc_path = "c.iso";
    check(app::save_config(file, id, c, error), "and is saved");
    const std::string kept = read_text(file);
    check(kept.find("\"upscale\": 3") != std::string::npos && kept.find("\"recent\"") != std::string::npos && kept.find("\"vsync\": false") != std::string::npos,
          "unknown keys are kept");
    check(kept.find("c.iso") != std::string::npos, "the changed value is written");

    // the settings of the menus: graphics, audio and the in-game menu's backdrop
    r = app::load_config(file, id, c);
    check(c.render_scale == 1 && !c.widescreen && c.volume == 100 && !c.mute && c.menu_dim == 60 && c.menu_opacity == 100, "settings default when absent");
    c.render_scale = 2;
    c.widescreen = true;
    c.volume = 35;
    c.mute = true;
    c.menu_dim = 80;
    c.menu_opacity = 90;
    check(app::save_config(file, id, c, error), "settings are saved");
    r = app::load_config(file, id, again);
    check(r.defaulted.empty() && again.render_scale == 2 && again.widescreen && again.volume == 35 && again.mute && again.menu_dim == 80 && again.menu_opacity == 90,
          "and load again");
    check(read_text(file).find("\"upscale\": 3") != std::string::npos, "next to the unknown keys of their group");
    write_text(file, R"({"format_version": 1, "game_id": "SLUS-12345", "graphics": {"render_scale": 4, "widescreen": 1},
                         "audio": {"volume": -5, "mute": "no"}, "menu": {"dim": 101, "opacity": 2.5}})");
    r = app::load_config(file, id, c);
    check(r.defaulted.size() == 6 && c.render_scale == 1 && !c.widescreen && c.volume == 100 && !c.mute && c.menu_dim == 60 && c.menu_opacity == 100,
          "unusable settings fall back one by one");

    // the input bindings: absent means the defaults, listed controls are kept as written
    r = app::load_config(file, id, c);
    check(c.keyboard.empty() && c.controller.empty() && c.deadzone_left == 0 && c.deadzone_right == 0 && c.rumble == 100, "input defaults when absent");
    c.keyboard["cross"] = {"Space", "Z"};
    c.keyboard["circle"] = {};
    c.controller["cross"] = "b";
    c.controller["l2"] = "lefttrigger";
    c.deadzone_left = 15;
    c.deadzone_right = 50;
    c.rumble = 40;
    check(app::save_config(file, id, c, error), "bindings are saved");
    r = app::load_config(file, id, again);
    check(r.defaulted.empty() && again.keyboard == c.keyboard && again.controller == c.controller && again.deadzone_left == 15 &&
              again.deadzone_right == 50 && again.rumble == 40,
          "and load again");
    write_text(file, R"({"format_version": 1, "game_id": "SLUS-12345", "input": {"keyboard": {"cross": "X", "circle": [1], "square": 5},
                         "controller": {"cross": 3, "circle": "a"}, "deadzone_left": 51, "deadzone_right": -1, "rumble": "full"}})");
    r = app::load_config(file, id, c);
    check(r.defaulted.size() == 6 && c.keyboard.size() == 1 && c.keyboard["cross"] == std::vector<std::string>{"X"} && c.controller.size() == 1 &&
              c.deadzone_left == 0 && c.deadzone_right == 0 && c.rumble == 100,
          "unusable bindings fall back one by one");
    write_text(file, R"({"format_version": 1, "game_id": "SLUS-12345", "input": {"keyboard": [], "controller": "a"}})");
    r = app::load_config(file, id, c);
    check(r.defaulted.size() == 2 && c.keyboard.empty() && c.controller.empty(), "binding groups of the wrong type");

    // VSync and the audio device
    r = app::load_config(file, id, c);
    check(!c.vsync && c.audio_device.empty(), "vsync off and the default device when absent");
    c.vsync = true;
    c.audio_device = "Speakers (Test Device)";
    check(app::save_config(file, id, c, error), "vsync and device are saved");
    r = app::load_config(file, id, again);
    check(r.defaulted.empty() && again.vsync && again.audio_device == "Speakers (Test Device)", "and load again");
    write_text(file, R"({"format_version": 1, "game_id": "SLUS-12345", "graphics": {"vsync": "yes"}, "audio": {"device": 3}})");
    r = app::load_config(file, id, c);
    check(r.defaulted.size() == 2 && !c.vsync && c.audio_device.empty(), "unusable vsync and device fall back");

    // the menus' theme: the player's choice in config.json, the look in theme.ini files
    r = app::load_config(file, id, c);
    check(c.menu_theme.empty(), "the game's own theme when absent");
    c.menu_theme = "xbox";
    check(app::save_config(file, id, c, error), "a theme choice is saved");
    r = app::load_config(file, id, again);
    check(r.defaulted.empty() && again.menu_theme == "xbox", "and loads again");
    write_text(file, R"({"format_version": 1, "game_id": "SLUS-12345", "menu": {"theme": "../evil"}})");
    r = app::load_config(file, id, c);
    check(r.defaulted.size() == 1 && c.menu_theme.empty(), "a theme name that is not a plain word falls back");
    {
        const std::string game = files::utf8(fs::path(files::native(dir)) / "build" / "theme.ini");
        const std::string player = files::utf8(fs::path(files::native(dir)) / "player" / "theme.ini");
        fs::create_directories(files::native(dir) / "build");
        fs::create_directories(files::native(dir) / "player");
        write_text(game, "; the build's\n[theme]\nbase = ps2\nbackground = pics/bg.png ; under the file\nbackground_dim = 35\n"
                         "menu_opacity = 150\nwhat = 1\n[colors]\naccent = #F05A28\ntext = #F1F1F3\n");
        write_text(player, "[theme]\nlogo = \"logo.png\"\n[colors]\naccent = #2EC4B6\n");
        const ps2ui::theme::Look look = ps2ui::theme::load({game, files::utf8(fs::path(files::native(dir)) / "missing.ini"), player});
        check(look.files.size() == 2 && look.base == "ps2" && look.background_dim == 35 && look.menu_opacity == -1, "theme files are read in order");
        const auto same = [](const std::string &a, const fs::path &b) { return files::native(a).lexically_normal() == b.lexically_normal(); };
        check(same(look.background, files::native(dir) / "build" / "pics" / "bg.png") && same(look.logo, files::native(dir) / "player" / "logo.png"),
              "pictures are found next to the file that names them");
        check(look.colors == "[colors]\naccent = #F05A28\ntext = #F1F1F3\naccent = #2EC4B6\n", "colours follow each other, the player's last");
        check(look.problems.size() == 2, "unusable lines are named");
    }

    // unusable values fall back to their defaults, one by one
    write_text(file, R"({"format_version": 1, "game_id": "SLUS-12345", "disc": {"path": 42},
                         "memcards": {"slot1": ""}, "window": {"width": 99999, "height": "big", "fullscreen": "yes"}})");
    r = app::load_config(file, id, c);
    check(r.status == app::ConfigStatus::loaded && r.writable, "a file with unusable values still loads");
    check(c.disc_path.empty() && c.memcard_slot1 == "slot1.ps2" && c.window_width == 0 && c.window_height == 0 && !c.fullscreen, "with defaults instead");
    check(r.defaulted.size() == 5, "every unusable value is named");
    write_text(file, R"({"disc": "not an object", "window": [1, 2]})");
    r = app::load_config(file, id, c);
    check(r.status == app::ConfigStatus::loaded && r.defaulted.size() == 3, "wrong types and a missing version");

    // a damaged file is set aside, not lost, and the next save starts fresh
    for (const char *broken : {"{\"format_version\": 1, \"disc\": {", "\xFF\xFE garbage", "[1, 2, 3]", ""}) {
        const int before = count_aside(dir);
        write_text(file, broken);
        r = app::load_config(file, id, c);
        check(r.status == app::ConfigStatus::corrupt && r.writable && !r.notice.empty(), "a damaged file is reported");
        check(!files::exists(file), "and moved out of the way");
        check(count_aside(dir) == before + 1, "into config.json.bad-<time>");
        check(app::save_config(file, id, c, error), "a fresh file can be written");
    }
    {
        std::string huge = "{\"pad\": \"";
        huge.append(5u << 20, 'x');
        huge += "\"}";
        write_text(file, huge);
        r = app::load_config(file, id, c);
        check(r.status == app::ConfigStatus::corrupt && count_aside(dir) == 5, "a file larger than 4 MB counts as damaged, and no copy replaced another");
    }

    // another game's file and a newer format are used where possible but never overwritten
    const std::string other = R"({"format_version": 1, "game_id": "SLES-50001", "disc": {"path": "pal.iso"}})";
    write_text(file, other);
    r = app::load_config(file, id, c);
    check(r.status == app::ConfigStatus::wrong_game && !r.writable && c.disc_path.empty(), "another game's file");
    const std::string newer = R"({"format_version": 7, "game_id": "SLUS-12345", "disc": {"path": "new.iso"}})";
    write_text(file, newer);
    r = app::load_config(file, id, c);
    check(r.status == app::ConfigStatus::newer_format && !r.writable && c.disc_path == "new.iso", "a newer format is read, not written");
    check(read_text(file) == newer, "the newer file is untouched");

    // a folder where the file should be: unreadable, left alone
    remove_tree(base);
    fs::create_directories(files::native(file + "/inside"), ec);
    r = app::load_config(file, id, c);
    check(r.status == app::ConfigStatus::unreadable && !r.writable, "an unreadable configuration");
    check(!app::save_config(file, id, c, error) && !error.empty(), "saving over it fails with a reason");

    // manifest
    app::Manifest m = app::parse_manifest(R"({"format_version": 1, "title": "Test Game", "game_id": "TEST-1", "boot": "disc", "theme": "ps2",
        "programs": [{"program": "SLUS_123.45", "serial": "SLUS-12345", "sha256": "ab", "role": "boot"}, {"program": "MODULE.ELF"}, {"serial": "x"}],
        "branding": {"subtitle": "Sub", "accent_color": "#123456"}})");
    check(m.embedded && m.problem.empty() && m.title == "Test Game" && m.game_id == "TEST-1" && m.boot_from_disc, "a manifest");
    check(m.programs.size() == 2 && m.programs[0].sha256 == "ab" && m.programs[1].program == "MODULE.ELF", "its programs");
    check(m.subtitle == "Sub" && m.accent_color == "#123456", "its branding");
    m = app::parse_manifest(R"({"format_version": 1, "boot": "external", "programs": [{"program": "SLUS_123.45", "serial": "SLUS-12345"}]})");
    check(!m.boot_from_disc && m.game_id == "SLUS-12345" && m.title == "PS2 Recomp", "an external boot and a game id from the serial");
    check(!app::parse_manifest("{nope").embedded, "a broken manifest");
    check(!app::parse_manifest(R"({"format_version": 2, "programs": []})").problem.empty(), "an unknown manifest format");
    check(!app::parse_manifest(R"({"format_version": 1, "programs": []})").problem.empty(), "a manifest without programs");

    // storage
    check(app::folder_name("SLUS-12345") == "SLUS-12345" && app::folder_name("../a b") == ".._a_b" && app::folder_name("..") == "game", "folder names");
    const std::string exe_dir = app::executable_dir();
    check(!exe_dir.empty() && files::exists(app::executable_path()), "the executable is found");
    const std::string marker = files::utf8(files::native(exe_dir) / "portable.txt");
    const std::string userdata = files::utf8(files::native(exe_dir) / "userdata");
    if (files::exists(marker) || files::exists(userdata)) {
        std::puts("skipping portable mode: portable.txt or userdata already next to the test");
    } else {
        write_text(marker, "");
        app::Storage s = app::find_storage("TEST-ID");
        check(s.portable && s.writable, "portable mode next to the executable");
        check(s.config_dir.rfind(userdata, 0) == 0 && s.memcard_dir.rfind(userdata, 0) == 0, "keeps everything in userdata");
        check(fs::is_directory(files::native(s.memcard_dir), ec), "and creates the folders");
        remove_tree(files::native(userdata));
        // a userdata that cannot be a folder: an understandable error, no crash
        write_text(userdata, "in the way");
        s = app::find_storage("TEST-ID");
        check(s.portable && !s.writable && s.error.find("Portable mode") != std::string::npos, "an unwritable portable folder is explained");
        fs::remove(files::native(userdata), ec);
        fs::remove(files::native(marker), ec);
    }

    remove_tree(base);
    if (failures) return 1;
    std::puts("app config PASS");
    return 0;
}
