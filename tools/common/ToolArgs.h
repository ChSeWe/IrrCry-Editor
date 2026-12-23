#pragma once

// Shared command-line and filesystem path helpers for every IrrCry tool.
// The public convention is UTF-8 on every platform; Windows command lines are
// read as UTF-16 and converted explicitly instead of relying on the ACP.

#include <filesystem>
#include <stdexcept>
#include <system_error>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <shellapi.h>
#endif

namespace irrcry::tools {

inline std::string wideToUtf8(std::wstring_view value) {
#ifdef _WIN32
    if (value.empty()) return {};
    const int required = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (required <= 0) throw std::runtime_error("Windows command-line UTF-16 to UTF-8 conversion failed");
    std::string result(static_cast<std::size_t>(required), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), result.data(), required, nullptr, nullptr) != required)
        throw std::runtime_error("Windows command-line UTF-16 to UTF-8 conversion failed");
    return result;
#else
    return std::string(value.begin(), value.end());
#endif
}

class Utf8Arguments {
public:
    Utf8Arguments(int argc, char** argv) {
#ifdef _WIN32
        (void)argc;
        (void)argv;
        int wideCount = 0;
        LPWSTR* wideArgs = CommandLineToArgvW(GetCommandLineW(), &wideCount);
        if (wideArgs == nullptr) throw std::runtime_error("CommandLineToArgvW failed");
        try {
            values_.reserve(static_cast<std::size_t>(wideCount));
            for (int i = 0; i < wideCount; ++i) values_.push_back(wideToUtf8(wideArgs[i]));
        } catch (...) {
            LocalFree(wideArgs);
            throw;
        }
        LocalFree(wideArgs);
#else
        values_.reserve(static_cast<std::size_t>(argc));
        for (int i = 0; i < argc; ++i) values_.emplace_back(argv[i] ? argv[i] : "");
#endif
        pointers_.reserve(values_.size() + 1);
        for (auto& value : values_) pointers_.push_back(value.data());
        pointers_.push_back(nullptr);
    }

    [[nodiscard]] int argc() const noexcept { return static_cast<int>(values_.size()); }
    [[nodiscard]] char** argv() noexcept { return pointers_.data(); }
    [[nodiscard]] const std::vector<std::string>& values() const noexcept { return values_; }

private:
    std::vector<std::string> values_;
    std::vector<char*> pointers_;
};

inline std::filesystem::path pathFromUtf8(std::string_view value) {
    std::u8string encoded;
    encoded.reserve(value.size());
    for (const char rawByte : value)
        encoded.push_back(static_cast<char8_t>(static_cast<unsigned char>(rawByte)));
    return std::filesystem::path(encoded);
}

inline std::string pathToUtf8(const std::filesystem::path& value) {
    const auto encoded = value.u8string();
    return std::string(reinterpret_cast<const char*>(encoded.data()), encoded.size());
}

inline std::string genericPathToUtf8(const std::filesystem::path& value) {
    const auto encoded = value.generic_u8string();
    return std::string(reinterpret_cast<const char*>(encoded.data()), encoded.size());
}

inline void createParentDirectories(const std::filesystem::path& value) {
    if (value.parent_path().empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(value.parent_path(), ec);
    if (ec) throw std::filesystem::filesystem_error("cannot create output directory", value.parent_path(), ec);
}

} // namespace irrcry::tools
