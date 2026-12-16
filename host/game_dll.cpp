// PS2_GAME_DLL_HOST: a program without translated game code. The code is built on the player's
// machine from the player's own disc (recomp/prepare.cpp) into a library, which this file loads
// before the game starts; the program itself contains no game code and can be shipped.
//
// Where the library is looked for, first match wins:
//   PS2_GAME_LIBRARY             the file itself
//   RECOMPLAUNCHER_DATA/game/    the data folder RecompLauncher gives a game
//   <program folder>/recompdata/game/
//
// "<program> --prepare <arguments>" runs ps2prepare from the program's folder with the same
// arguments, so a launcher has a single program to start for both steps.

#include "game_dll.hpp"

#include "ps2/files.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
constexpr const char *kLibrary = "game.dll";
#else
constexpr const char *kLibrary = "game.so";
#endif

fs::path program_folder() {
#ifdef _WIN32
    wchar_t buffer[32768];
    const DWORD n = GetModuleFileNameW(nullptr, buffer, 32768);
    return fs::path(std::wstring(buffer, n)).parent_path();
#else
    std::error_code ec;
    return fs::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

fs::path library_path() {
    if (const char *own = std::getenv("PS2_GAME_LIBRARY"); own && *own) return ps2::files::native(own);
    if (const char *data = std::getenv("RECOMPLAUNCHER_DATA"); data && *data) return ps2::files::native(data) / "game" / kLibrary;
    return program_folder() / "recompdata" / "game" / kLibrary;
}

using RegisterFn = void (*)();
RegisterFn g_code = nullptr, g_vu = nullptr;

void load() {
    static bool tried = false;
    if (tried) return;
    tried = true;
    const fs::path path = library_path();
#ifdef _WIN32
    HMODULE module = LoadLibraryW(path.wstring().c_str());
    if (!module) {
        std::fprintf(stderr, "[game] cannot load %s (error %lu). Prepare the game first: %s --prepare --disc <image> --data <folder>\n",
                     ps2::files::utf8(path).c_str(), GetLastError(), "the program");
        std::exit(3);
    }
    g_code = reinterpret_cast<RegisterFn>(reinterpret_cast<void *>(GetProcAddress(module, "ps2_register_generated_code")));
    g_vu = reinterpret_cast<RegisterFn>(reinterpret_cast<void *>(GetProcAddress(module, "ps2_register_generated_vu")));
#else
    void *module = dlopen(path.c_str(), RTLD_NOW);
    if (!module) {
        std::fprintf(stderr, "[game] cannot load %s: %s\n", path.c_str(), dlerror());
        std::exit(3);
    }
    g_code = reinterpret_cast<RegisterFn>(dlsym(module, "ps2_register_generated_code"));
    g_vu = reinterpret_cast<RegisterFn>(dlsym(module, "ps2_register_generated_vu"));
#endif
    if (!g_code) {
        std::fprintf(stderr, "[game] %s has no translated code\n", ps2::files::utf8(path).c_str());
        std::exit(3);
    }
    std::fprintf(stderr, "[game] translated code from %s\n", ps2::files::utf8(path).c_str());
}

}  // namespace

void register_generated_code() {
    load();
    g_code();
}

void register_generated_vu() {
    load();
    if (g_vu) g_vu();
}

namespace game_dll {

int prepare(int argc, char **argv) {
#ifdef _WIN32
    std::string line = "\"\"" + ps2::files::utf8(program_folder() / "ps2prepare.exe") + "\"";
#else
    std::string line = "\"" + ps2::files::utf8(program_folder() / "ps2prepare") + "\"";
#endif
    for (int i = 2; i < argc; ++i) line += std::string(" \"") + argv[i] + "\"";
#ifdef _WIN32
    line += "\"";
#endif
    const int code = std::system(line.c_str());
#ifdef _WIN32
    return code;
#else
    return WIFEXITED(code) ? WEXITSTATUS(code) : 1;
#endif
}

}
