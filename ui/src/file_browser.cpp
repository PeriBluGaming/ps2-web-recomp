#include "file_browser.hpp"

#include "ps2/files.hpp"

#include <SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace ps2ui::browser {

namespace {

namespace fs = std::filesystem;

enum class Kind { places, parent, place, folder, file };
enum class Move { none, up, down, page_up, page_down, first, last, accept, back, cancel };

struct Entry {
    Kind kind;
    std::string label;
    fs::path path;
};

struct State {
    bool open = false;
    bool places = false;  // the list of places (home, drives, removable media) instead of a folder
    fs::path folder;
    std::vector<Entry> entries;
    std::string problem;  // why the folder could not be read, for a person
    int selected = 0;
    bool scroll = false;  // bring the selection into view on the next frame
    Move move = Move::none;
    int stick = 0;        // the left stick's last direction (-1 up, 1 down), so a push moves once
} g;

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

fs::path home() {
#ifdef _WIN32
    const char *h = std::getenv("USERPROFILE");
#else
    const char *h = std::getenv("HOME");
#endif
    return h && *h ? ps2::files::native(h) : fs::path("/");
}

#ifndef _WIN32
void add_folders(std::vector<Entry> &out, const fs::path &dir) {
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_directory(ec)) out.push_back({Kind::place, ps2::files::utf8(it->path()), it->path()});
}
#endif

void list_places() {
    g.places = true;
    g.problem.clear();
    g.entries.clear();
    g.entries.push_back({Kind::place, "Home (" + ps2::files::utf8(home()) + ")", home()});
#ifdef _WIN32
    for (char d = 'A'; d <= 'Z'; ++d) {
        const std::string root = std::string(1, d) + ":\\";
        std::error_code ec;
        if (fs::exists(fs::path(root), ec)) g.entries.push_back({Kind::place, "Drive " + std::string(1, d) + ":", fs::path(root)});
    }
#else
    // removable media: the Steam Deck mounts its SD card under /run/media (directly or per user)
    std::vector<Entry> media;
    std::error_code ec;
    for (fs::directory_iterator it("/run/media", ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        std::vector<Entry> inner;
        add_folders(inner, it->path());
        // a user's folder holds the media; a medium itself holds files or folders of its own
        const bool user_folder = !inner.empty() && std::all_of(inner.begin(), inner.end(), [](const Entry &e) {
            std::error_code e2;
            return fs::is_directory(e.path, e2);
        }) && fs::path(it->path()).filename() != "mmcblk0p1";
        if (user_folder) media.insert(media.end(), inner.begin(), inner.end());
        else media.push_back({Kind::place, ps2::files::utf8(it->path()), it->path()});
    }
    add_folders(media, "/media");
    for (Entry &m : media) m.label = "Media: " + m.label;
    g.entries.insert(g.entries.end(), media.begin(), media.end());
    g.entries.push_back({Kind::place, "Whole system (/)", fs::path("/")});
#endif
    g.selected = 0;
    g.scroll = true;
}

void list(const fs::path &where) {
    // one kind of separator on Windows (a configured path may use '/', the folders found '\\')
    const fs::path folder = fs::path(where).make_preferred();
    g.places = false;
    g.folder = folder;
    g.problem.clear();
    g.entries.clear();
    g.entries.push_back({Kind::places, "Places", {}});
    const fs::path parent = folder.parent_path();
    if (!parent.empty() && parent != folder) g.entries.push_back({Kind::parent, ".. (up one folder)", parent});
    std::vector<Entry> folders, files;
    std::error_code ec;
    for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = ps2::files::utf8(it->path().filename());
        if (name.empty() || name[0] == '.') continue;  // hidden on Linux and macOS
        std::error_code e2;
        if (it->is_directory(e2)) folders.push_back({Kind::folder, name, it->path()});
        else if (lower(it->path().extension().string()) == ".iso") files.push_back({Kind::file, name, it->path()});
    }
    if (ec) g.problem = "This folder cannot be read: " + ec.message();
    const auto by_name = [](const Entry &a, const Entry &b) { return lower(a.label) < lower(b.label); };
    std::sort(folders.begin(), folders.end(), by_name);
    std::sort(files.begin(), files.end(), by_name);
    for (Entry &f : folders) f.label += "/";
    g.entries.insert(g.entries.end(), folders.begin(), folders.end());
    g.entries.insert(g.entries.end(), files.begin(), files.end());
    // the first folder or disc image, not the way out
    g.selected = std::min<int>(static_cast<int>(g.entries.size()) - 1, parent.empty() || parent == folder ? 1 : 2);
    if (g.selected < 0) g.selected = 0;
    g.scroll = true;
    std::fprintf(stderr, "[ui] file browser: %s (%zu folders, %zu disc images)\n", ps2::files::utf8(folder).c_str(), folders.size(), files.size());
}

// Opens a folder or place, or returns the chosen file. True: chosen.
bool enter(const Entry &e, std::string &chosen) {
    switch (e.kind) {
    case Kind::places: list_places(); return false;
    case Kind::file:
        chosen = ps2::files::utf8(e.path);
        std::fprintf(stderr, "[ui] file browser: chosen %s\n", chosen.c_str());
        close();
        return true;
    default: list(e.path); return false;
    }
}

void back() {
    if (g.places) {
        close();
        return;
    }
    const fs::path parent = g.folder.parent_path();
    if (parent.empty() || parent == g.folder) {
        list_places();
        return;
    }
    const fs::path left = g.folder;
    list(parent);
    // keep the folder just left selected
    for (std::size_t i = 0; i < g.entries.size(); ++i)
        if (g.entries[i].path == left) g.selected = static_cast<int>(i);
}

}

void open(const std::string &folder) {
    g = State{};
    g.open = true;
    std::error_code ec;
    const fs::path start = folder.empty() ? fs::path() : ps2::files::native(folder);
    if (!start.empty() && fs::is_directory(start, ec)) list(start);
    else if (fs::is_directory(home(), ec)) list(home());
    else list_places();
    ImGui::GetIO().ClearInputKeys();
}

bool is_open() { return g.open; }

void close() {
    if (!g.open) return;
    g.open = false;
    ImGui::GetIO().ClearInputKeys();
}

bool handle_event(const SDL_Event &e) {
    if (!g.open) return false;
    Move m = Move::none;
    if (e.type == SDL_KEYDOWN) {
        switch (e.key.keysym.scancode) {
        case SDL_SCANCODE_UP: m = Move::up; break;
        case SDL_SCANCODE_DOWN: m = Move::down; break;
        case SDL_SCANCODE_PAGEUP: m = Move::page_up; break;
        case SDL_SCANCODE_PAGEDOWN: m = Move::page_down; break;
        case SDL_SCANCODE_HOME: m = Move::first; break;
        case SDL_SCANCODE_END: m = Move::last; break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
        case SDL_SCANCODE_RIGHT: m = e.key.repeat ? Move::none : Move::accept; break;
        case SDL_SCANCODE_BACKSPACE:
        case SDL_SCANCODE_LEFT: m = e.key.repeat ? Move::none : Move::back; break;
        case SDL_SCANCODE_ESCAPE: m = Move::cancel; break;
        case SDL_SCANCODE_F11: return false;  // the window's own key (fullscreen)
        default: break;
        }
    } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
        switch (e.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: m = Move::up; break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: m = Move::down; break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: m = Move::page_up; break;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: m = Move::page_down; break;
        case SDL_CONTROLLER_BUTTON_A:
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: m = Move::accept; break;
        case SDL_CONTROLLER_BUTTON_B:
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: m = Move::back; break;
        case SDL_CONTROLLER_BUTTON_Y:
        case SDL_CONTROLLER_BUTTON_BACK: m = Move::cancel; break;
        default: break;
        }
    } else if (e.type == SDL_CONTROLLERAXISMOTION && e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
        const int dir = e.caxis.value < -20000 ? -1 : e.caxis.value > 20000 ? 1 : 0;
        if (dir != g.stick && dir) m = dir < 0 ? Move::up : Move::down;
        if (dir != g.stick) g.stick = dir;
    }
    if (m != Move::none) g.move = m;
    return e.type == SDL_KEYDOWN || e.type == SDL_KEYUP || e.type == SDL_TEXTINPUT || e.type == SDL_TEXTEDITING || e.type == SDL_CONTROLLERBUTTONDOWN ||
           e.type == SDL_CONTROLLERBUTTONUP || e.type == SDL_CONTROLLERAXISMOTION;
}

bool draw(std::string &chosen) {
    if (!g.open) return false;
    const ImGuiIO &io = ImGui::GetIO();
    const float w = std::min(io.DisplaySize.x - 40.0f, 1000.0f), h = std::max(200.0f, io.DisplaySize.y * 0.8f);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
    ImGui::SetNextWindowFocus();
    bool done = false;
    const int count = static_cast<int>(g.entries.size());
    // what the keys and buttons asked for since the last frame
    const Move m = g.move;
    g.move = Move::none;
    const int page = std::max(1, static_cast<int>((h - 160.0f) / std::max(1.0f, ImGui::GetTextLineHeightWithSpacing())));
    switch (m) {
    case Move::up: g.selected = std::max(0, g.selected - 1); g.scroll = true; break;
    case Move::down: g.selected = std::min(count - 1, g.selected + 1); g.scroll = true; break;
    case Move::page_up: g.selected = std::max(0, g.selected - page); g.scroll = true; break;
    case Move::page_down: g.selected = std::min(count - 1, g.selected + page); g.scroll = true; break;
    case Move::first: g.selected = 0; g.scroll = true; break;
    case Move::last: g.selected = count - 1; g.scroll = true; break;
    case Move::accept:
        if (g.selected >= 0 && g.selected < count) done = enter(Entry(g.entries[static_cast<std::size_t>(g.selected)]), chosen);
        break;
    case Move::back: back(); break;
    case Move::cancel:
        std::fprintf(stderr, "[ui] file browser cancelled\n");
        close();
        break;
    default: break;
    }
    if (done || !g.open) return done;
    if (ImGui::Begin("Choose disc image", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("%s", g.places ? "Places" : ps2::files::utf8(g.folder).c_str());
        if (!g.problem.empty()) ImGui::TextWrapped("%s", g.problem.c_str());
        ImGui::Separator();
        const float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
        if (ImGui::BeginChild("##entries", ImVec2(0, -footer))) {
            // the list may change while it is drawn (a click opens a folder): draw a copy
            const std::vector<Entry> entries = g.entries;
            for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
                const Entry &e = entries[static_cast<std::size_t>(i)];
                ImGui::PushID(i);
                if (e.kind == Kind::file) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.85f, 0.45f, 1.0f));
                const bool clicked = ImGui::Selectable(e.label.c_str(), i == g.selected, ImGuiSelectableFlags_AllowDoubleClick);
                if (e.kind == Kind::file) ImGui::PopStyleColor();
                if (i == g.selected && g.scroll) {
                    ImGui::SetScrollHereY(0.5f);
                    g.scroll = false;
                }
                ImGui::PopID();
                if (clicked) {
                    g.selected = i;
                    // folders open with one click, a disc image is chosen with a double click
                    if (e.kind != Kind::file || ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                        done = enter(e, chosen);
                        break;
                    }
                }
            }
            if (!g.places && g.entries.size() <= 2 && g.problem.empty()) ImGui::TextDisabled("No folders or disc images (.iso) here.");
        }
        ImGui::EndChild();
        if (!done && g.open) {
            if (ImGui::Button("Cancel")) {
                std::fprintf(stderr, "[ui] file browser cancelled\n");
                close();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("Enter / A: open or choose   Backspace / B: up   Esc / Y: cancel   L1 / R1: page");
        }
    }
    ImGui::End();
    return done;
}

}
