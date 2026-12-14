#include "relaunch.hpp"

#include "paths.hpp"
#include "run_log.hpp"

#include "ps2/files.hpp"

#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#ifdef __linux__
#include <dirent.h>
#endif
#endif

namespace app {

#ifdef _WIN32
namespace {

// One argument quoted the way CommandLineToArgvW reads it back.
std::wstring quote(const std::wstring &arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    for (std::size_t i = 0;; ++i) {
        std::size_t slashes = 0;
        while (i < arg.size() && arg[i] == L'\\') {
            ++i;
            ++slashes;
        }
        if (i == arg.size()) {
            out.append(slashes * 2, L'\\');
            break;
        }
        if (arg[i] == L'"') out.append(slashes * 2 + 1, L'\\');
        else out.append(slashes, L'\\');
        out += arg[i];
    }
    return out + L"\"";
}

}

bool relaunch(const std::vector<std::string> &args, std::string &error) {
    const std::string exe = executable_path();
    if (exe.empty()) {
        error = "cannot tell where the program is";
        return false;
    }
    // stderr back as it was: the new program writes its own log and must not inherit this one's pipe
    run_log::stop();
    const std::wstring exe_w = ps2::files::native(exe).wstring();
    std::wstring command = quote(exe_w);
    for (const std::string &a : args) command += L" " + quote(ps2::files::native(a).wstring());
    // only the standard handles go to the new process (its log may be redirected), nothing else
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    HANDLE handles[3];
    DWORD count = 0;
    for (DWORD which : {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE}) {
        HANDLE h = GetStdHandle(which);
        DWORD flags = 0;
        if (h && h != INVALID_HANDLE_VALUE && GetHandleInformation(h, &flags)) {
            SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
            bool seen = false;
            for (DWORD i = 0; i < count; ++i) seen |= handles[i] == h;
            if (!seen) handles[count++] = h;
        }
    }
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::string attributes(size, '\0');
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    const bool listed = count && InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size) &&
                        UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, count * sizeof(HANDLE), nullptr, nullptr);
    if (listed) {
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        si.StartupInfo.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
        si.StartupInfo.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    }
    PROCESS_INFORMATION pi{};
    std::wstring mutable_command = command;
    const BOOL ok = CreateProcessW(exe_w.c_str(), mutable_command.data(), nullptr, nullptr, listed ? TRUE : FALSE,
                                   listed ? EXTENDED_STARTUPINFO_PRESENT : 0, nullptr, nullptr, &si.StartupInfo, &pi);
    if (listed) DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!ok) {
        error = "cannot start " + exe + ": " + ps2::files::last_error();
        return false;
    }
    std::fprintf(stderr, "[app] started process %lu for the main menu\n", static_cast<unsigned long>(pi.dwProcessId));
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

#else

bool relaunch(const std::vector<std::string> &args, std::string &error) {
    const std::string exe = executable_path();
    if (exe.empty()) {
        error = "cannot tell where the program is";
        return false;
    }
    std::vector<std::string> all{exe};
    all.insert(all.end(), args.begin(), args.end());
    std::vector<char *> argv;
    for (std::string &a : all) argv.push_back(a.data());
    argv.push_back(nullptr);
    // stderr back as it was: the log's reader thread does not survive exec, its pipe would be left
    // without a reader (SIGPIPE at the new image's first message); the new image writes its own log
    run_log::stop();
    // nothing but stdin, stdout and stderr survives into the new image (graphics and audio
    // devices, sockets); marked rather than closed, so a failed exec leaves this process whole
#ifdef __linux__
    if (DIR *dir = opendir("/proc/self/fd")) {
        const int own = dirfd(dir);
        while (dirent *e = readdir(dir)) {
            const int fd = std::atoi(e->d_name);
            if (fd > 2 && fd != own) fcntl(fd, F_SETFD, fcntl(fd, F_GETFD) | FD_CLOEXEC);
        }
        closedir(dir);
    }
#else
    for (int fd = 3, top = static_cast<int>(sysconf(_SC_OPEN_MAX)); fd < top && fd < 65536; ++fd) {
        const int flags = fcntl(fd, F_GETFD);
        if (flags >= 0) fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
    }
#endif
    std::fflush(nullptr);
    execv(exe.c_str(), argv.data());
    error = "cannot start " + exe + ": " + std::strerror(errno);
    return false;
}

#endif

}
