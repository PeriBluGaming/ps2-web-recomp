#include "paths.hpp"

#include "ps2/files.hpp"

#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#elif defined(__APPLE__)
#include <climits>
#include <cstdlib>
#include <mach-o/dyld.h>
#else
#include <climits>
#include <unistd.h>
#endif

namespace app {

namespace fs = std::filesystem;

namespace {

constexpr const char *kVendorFolder = "ps2-recomp";

std::string env(const char *name) {
    const char *v = std::getenv(name);
    return v ? v : "";
}

// Creates the folder and proves that a file can be written into it.
bool ensure_writable(const std::string &dir, std::string &error) {
    std::error_code ec;
    fs::create_directories(ps2::files::native(dir), ec);
    if (ec) {
        error = "cannot create the folder " + dir + ": " + ec.message();
        return false;
    }
    const std::string probe_utf8 = ps2::files::utf8(ps2::files::native(dir) / ".write-test");
    std::string why;
    if (!ps2::files::write_atomic(probe_utf8, "ok", 2, &why)) {
        error = "cannot write into " + dir + " (" + why + ")";
        return false;
    }
    fs::remove(ps2::files::native(probe_utf8), ec);
    return true;
}

std::string join(const std::string &a, const std::string &b) { return ps2::files::utf8(ps2::files::native(a) / ps2::files::native(b)); }

}

std::string executable_path() {
#ifdef _WIN32
    std::vector<wchar_t> buffer(512);
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (n == 0) return {};
        if (n < buffer.size()) return ps2::files::utf8(fs::path(std::wstring(buffer.data(), n)));
        if (buffer.size() >= 32768) return {};
        buffer.resize(buffer.size() * 2);
    }
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size + 1);
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) return {};
    char resolved[PATH_MAX];
    return realpath(buffer.data(), resolved) ? resolved : buffer.data();
#else
    std::vector<char> buffer(PATH_MAX);
    for (;;) {
        const ssize_t n = readlink("/proc/self/exe", buffer.data(), buffer.size());
        if (n < 0) return {};
        if (static_cast<std::size_t>(n) < buffer.size()) return std::string(buffer.data(), static_cast<std::size_t>(n));
        buffer.resize(buffer.size() * 2);
    }
#endif
}

std::string executable_dir() {
    const std::string exe = executable_path();
    return exe.empty() ? std::string() : ps2::files::utf8(ps2::files::native(exe).parent_path());
}

std::string folder_name(const std::string &game_id) {
    std::string out;
    for (char c : game_id) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        out += ok ? c : '_';
    }
    if (out.empty() || out == "." || out == "..") out = "game";
    return out;
}

Storage find_storage(const std::string &game_id) {
    Storage s;
    const std::string id = folder_name(game_id);
    const std::string exe_dir = executable_dir();
    std::error_code ec;
    if (const std::string launcher = env("RECOMPLAUNCHER_DATA"); !launcher.empty()) {
        // started by RecompLauncher: everything the program writes belongs in the folder it names
        s.portable = true;
        s.config_dir = join(join(launcher, "userdata"), id);
        s.memcard_dir = join(s.config_dir, "memcards");
    } else if (!exe_dir.empty() && fs::is_regular_file(ps2::files::native(join(exe_dir, "portable.txt")), ec)) {
        s.portable = true;
        s.config_dir = join(join(exe_dir, "userdata"), id);
        s.memcard_dir = join(s.config_dir, "memcards");
    } else {
        std::string config_base, data_base;
#ifdef _WIN32
        PWSTR folder = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &folder))) {
            config_base = data_base = ps2::files::utf8(fs::path(folder));
        }
        CoTaskMemFree(folder);
#elif defined(__APPLE__)
        if (!env("HOME").empty()) config_base = data_base = env("HOME") + "/Library/Application Support";
#else
        config_base = env("XDG_CONFIG_HOME");
        data_base = env("XDG_DATA_HOME");
        // the XDG rules: relative values do not count
        if (config_base.empty() || config_base[0] != '/') config_base = env("HOME").empty() ? "" : env("HOME") + "/.config";
        if (data_base.empty() || data_base[0] != '/') data_base = env("HOME").empty() ? "" : env("HOME") + "/.local/share";
#endif
        if (config_base.empty() || data_base.empty()) {
            s.error = "the system names no folder for application data";
            return s;
        }
        s.config_dir = join(join(config_base, kVendorFolder), id);
        s.memcard_dir = join(join(join(data_base, kVendorFolder), id), "memcards");
    }
    s.config_file = join(s.config_dir, "config.json");
    std::string error;
    s.writable = ensure_writable(s.config_dir, error) && ensure_writable(s.memcard_dir, error);
    if (!s.writable) {
        s.error = error;
        while (!s.error.empty() && (s.error.back() == '.' || s.error.back() == ' ')) s.error.pop_back();
        if (s.portable) s.error += ". Portable mode keeps everything in a userdata folder next to the program, which needs write access there.";
    }
    return s;
}

}
