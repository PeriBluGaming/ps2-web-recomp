#include "ps2ui/ps2ui.hpp"

#include <SDL.h>

#include <cstdio>
#include <cstdlib>

#ifdef PS2UI_NATIVE_DIALOG
#include <nfd.h>
#include <nfd_sdl2.h>
#endif

namespace ps2ui {

namespace detail {
SDL_Window *window();
}

bool native_dialog_available() {
#ifdef PS2UI_NATIVE_DIALOG
    // PS2_NO_FILE_DIALOG=1: the UI's own file browser instead of the system's dialog
    static const bool off = std::getenv("PS2_NO_FILE_DIALOG") != nullptr;
    return !off;
#else
    return false;
#endif
}

DialogResult choose_disc_image(const std::string &start_folder, std::string &path, std::string &error) {
#ifdef PS2UI_NATIVE_DIALOG
    // NFD is set up for each dialog and let go afterwards (COM on Windows, D-Bus on Linux), on the
    // thread that runs the window, as it requires
    if (NFD_Init() != NFD_OKAY) {
        error = NFD_GetError() ? NFD_GetError() : "the file dialog is not available";
        return DialogResult::failed;
    }
    // the drive reads ISO 9660 images with 2048-byte sectors, nothing else
    const nfdu8filteritem_t filters[] = {{"PS2 disc image (ISO)", "iso"}};
    nfdopendialogu8args_t args{};
    args.filterList = filters;
    args.filterCount = 1;
    args.defaultPath = start_folder.empty() ? nullptr : start_folder.c_str();
    if (SDL_Window *w = detail::window()) {
        NFD_GetNativeWindowFromSDLWindow(w, &args.parentWindow);
        NFD_SetDisplayPropertiesFromSDLWindow(w);
    }
    nfdu8char_t *chosen = nullptr;
    const nfdresult_t r = NFD_OpenDialogU8_With(&chosen, &args);
    DialogResult result = DialogResult::cancelled;
    if (r == NFD_OKAY && chosen) {
        path = chosen;
        NFD_FreePathU8(chosen);
        result = DialogResult::chosen;
    } else if (r == NFD_ERROR) {
        error = NFD_GetError() ? NFD_GetError() : "the file dialog failed";
        result = DialogResult::failed;
    }
    NFD_Quit();
    std::fprintf(stderr, "[ui] file dialog: %s\n", result == DialogResult::chosen ? "chosen" : result == DialogResult::cancelled ? "cancelled" : error.c_str());
    return result;
#else
    (void)start_folder;
    (void)path;
    error = "this build has no native file dialog";
    return DialogResult::failed;
#endif
}

}
