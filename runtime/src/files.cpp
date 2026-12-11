#include "ps2/files.hpp"

#include <cerrno>
#include <cstring>
#include <system_error>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ps2::files {

#ifdef _WIN32
namespace {

std::wstring widen(const std::string &s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string narrow(const std::wstring &s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

}
#endif

std::filesystem::path native(const std::string &utf8) {
#ifdef _WIN32
    std::filesystem::path p(widen(utf8));
    std::wstring w = p.native();
    // MAX_PATH is 260 including the terminator; directories may use 12 less. Long paths need the
    // \\?\ form, which only takes absolute paths with backslashes and no "." or ".." parts.
    if (w.size() >= 248 && w.rfind(L"\\\\?\\", 0) != 0) {
        std::error_code ec;
        std::filesystem::path abs = std::filesystem::absolute(p, ec);
        if (!ec) {
            abs = abs.lexically_normal();
            abs.make_preferred();
            const std::wstring &a = abs.native();
            if (a.rfind(L"\\\\", 0) == 0) return std::filesystem::path(L"\\\\?\\UNC\\" + a.substr(2));
            return std::filesystem::path(L"\\\\?\\" + a);
        }
    }
    return p;
#else
    return std::filesystem::path(utf8);
#endif
}

std::string utf8(const std::filesystem::path &path) {
#ifdef _WIN32
    std::wstring w = path.native();
    if (w.rfind(L"\\\\?\\UNC\\", 0) == 0) w = L"\\\\" + w.substr(8);
    else if (w.rfind(L"\\\\?\\", 0) == 0) w = w.substr(4);
    return narrow(w);
#else
    return path.string();
#endif
}

std::string last_error() {
#ifdef _WIN32
    const DWORD code = GetLastError();
    wchar_t *text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code,
                   MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    std::string out = text ? narrow(text) : "error " + std::to_string(code);
    if (text) LocalFree(text);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == '.')) out.pop_back();
    return out;
#else
    return std::strerror(errno);
#endif
}

std::FILE *open(const std::string &utf8, const char *mode) {
#ifdef _WIN32
    return _wfopen(native(utf8).c_str(), widen(mode).c_str());
#else
    return std::fopen(utf8.c_str(), mode);
#endif
}

bool exists(const std::string &utf8) {
    std::error_code ec;
    return std::filesystem::exists(native(utf8), ec);
}

bool read_all(const std::string &utf8, std::vector<std::uint8_t> &out, std::size_t max_bytes, std::string *error) {
    std::FILE *f = open(utf8, "rb");
    if (!f) {
        if (error) *error = std::strerror(errno);
        return false;
    }
    out.clear();
    std::uint8_t buffer[65536];
    for (std::size_t got; (got = std::fread(buffer, 1, sizeof buffer, f)) > 0;) {
        if (out.size() + got > max_bytes) {
            std::fclose(f);
            if (error) *error = "file too large";
            return false;
        }
        out.insert(out.end(), buffer, buffer + got);
    }
    const bool ok = !std::ferror(f);
    std::fclose(f);
    if (!ok && error) *error = "read error";
    return ok;
}

bool write_atomic(const std::string &utf8, const void *data, std::size_t size, std::string *error) {
    const std::string tmp = utf8 + ".tmp";
    const auto fail = [&](const std::string &what) {
        if (error) *error = what + ": " + last_error();
        std::error_code ec;
        std::filesystem::remove(native(tmp), ec);
        return false;
    };
#ifdef _WIN32
    HANDLE h = CreateFileW(native(tmp).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (error) *error = "cannot create " + tmp + ": " + last_error();
        return false;
    }
    const auto *p = static_cast<const std::uint8_t *>(data);
    for (std::size_t left = size; left;) {
        const DWORD chunk = static_cast<DWORD>(left > (1u << 30) ? (1u << 30) : left);
        DWORD written = 0;
        if (!WriteFile(h, p, chunk, &written, nullptr) || written != chunk) {
            const std::string what = "cannot write " + tmp;
            CloseHandle(h);
            return fail(what);
        }
        p += written;
        left -= written;
    }
    if (!FlushFileBuffers(h)) {
        CloseHandle(h);
        return fail("cannot flush " + tmp);
    }
    CloseHandle(h);
    if (!MoveFileExW(native(tmp).c_str(), native(utf8).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return fail("cannot replace " + utf8);
    return true;
#else
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        if (error) *error = "cannot create " + tmp + ": " + last_error();
        return false;
    }
    const auto *p = static_cast<const std::uint8_t *>(data);
    for (std::size_t left = size; left;) {
        const ssize_t n = ::write(fd, p, left);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            const std::string what = "cannot write " + tmp;
            ::close(fd);
            return fail(what);
        }
        p += n;
        left -= static_cast<std::size_t>(n);
    }
    if (::fsync(fd) != 0) {
        ::close(fd);
        return fail("cannot flush " + tmp);
    }
    ::close(fd);
    if (::rename(tmp.c_str(), utf8.c_str()) != 0) return fail("cannot replace " + utf8);
    // the new directory entry must reach the disk too
    const std::filesystem::path dir = std::filesystem::path(utf8).parent_path();
    const int dfd = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY | O_CLOEXEC);
    if (dfd >= 0) {
        ::fsync(dfd);
        ::close(dfd);
    }
    return true;
#endif
}

}
