#include "save_states.hpp"

#include "ps2/files.hpp"
#include "ps2/state_request.hpp"
#include "ps2ui/ps2ui.hpp"

#include <SDL.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <system_error>

namespace save_states {

namespace {

std::string g_folder;
int g_slot = 0;  // the slot of the operation under way (UI thread)
// 0: nothing to report; else 1 + loading * 2 + success (set on the emulation thread)
std::atomic<int> g_outcome{0};

std::string slot_name(int slot) { return slot == 0 ? std::string("Quick slot") : "Slot " + std::to_string(slot); }

bool request(bool loading, int slot) {
    if (g_folder.empty() || slot < 0 || slot > kSlots) return false;
    if (loading && when(slot).empty()) {
        ps2ui::notify("Nothing to load", slot_name(slot) + " is empty. F5 saves to the quick slot.", 4000);
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(ps2::files::native(g_folder), ec);
    if (ec) {
        ps2ui::notify("Cannot save the state", g_folder + "\n" + ec.message(), 8000);
        return false;
    }
    const std::string file = slot_file(slot);
    // the runtime copies the path; the callback runs on the emulation thread
    if (!ps2::request_state_operation(loading, file.c_str(), [](bool load, bool success) { g_outcome.store(1 + (load ? 2 : 0) + (success ? 1 : 0)); }))
        return false;
    g_slot = slot;
    std::fprintf(stderr, "[states] %s %s\n", loading ? "loading" : "saving", file.c_str());
    return true;
}

}

void start(const std::string &folder) {
    g_folder = folder;
    g_outcome.store(0);
}

std::string slot_file(int slot) {
    if (g_folder.empty()) return {};
    const std::string name = slot == 0 ? "quick.state" : "slot" + std::to_string(slot) + ".state";
    return ps2::files::utf8(ps2::files::native(g_folder) / name);
}

std::string when(int slot) {
    const std::string file = slot_file(slot);
    if (file.empty()) return {};
    std::error_code ec;
    const auto written = std::filesystem::last_write_time(ps2::files::native(file), ec);
    if (ec) return {};
    // file clock to system clock without C++20's clock_cast (not in every standard library)
    const auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(written - std::filesystem::file_time_type::clock::now() +
                                                                                          std::chrono::system_clock::now());
    const std::time_t t = std::chrono::system_clock::to_time_t(system);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &t);
#else
    localtime_r(&t, &local);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%d.%m.%Y %H:%M", &local);
    return text;
}

bool save(int slot) { return request(false, slot); }
bool load(int slot) { return request(true, slot); }

void on_key(int scancode) {
    if (scancode == SDL_SCANCODE_F5) save(0);
    else if (scancode == SDL_SCANCODE_F8) load(0);
}

void tick() {
    const int outcome = g_outcome.exchange(0);
    if (!outcome) return;
    const bool loading = (outcome - 1) & 2, success = (outcome - 1) & 1;
    const std::string slot = slot_name(g_slot);
    if (success) ps2ui::notify(loading ? "State loaded" : "State saved", slot, 2500);
    else if (loading) ps2ui::notify("Cannot load the state", slot + ": the file is damaged or from another version. The game goes on unchanged.", 8000);
    else ps2ui::notify("Cannot save the state", slot + ": the file could not be written.", 8000);
}

}
