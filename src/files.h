// Small files read and written through Win32: the standard streams bring the whole locale machinery into the program.
#pragma once
#include <windows.h>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

inline constexpr DWORD kShare = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

// The whole of a file, or nothing if it cannot be had or is larger than `limit`. Shared in every way, delete too, so a
// writer can go on writing, or rename over it, while we read.
inline std::optional<std::string> slurp(const std::filesystem::path& path, DWORD limit) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, kShare, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return {};
    std::string text(limit + 1, '\0');
    DWORD n = 0;
    const bool ok = ReadFile(h, text.data(), limit + 1, &n, nullptr) && n <= limit;
    CloseHandle(h);
    if (!ok) return {};
    text.resize(n);
    return text;
}

// The file holds these bytes and nothing else afterwards. False: it could not be written whole.
inline bool spill(const std::filesystem::path& path, std::string_view bytes) {
    const HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0;
    const bool whole = WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &n, nullptr) && n == bytes.size();
    return CloseHandle(h) && whole;
}
