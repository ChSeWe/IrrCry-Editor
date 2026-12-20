#pragma once

#include <cstddef>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

namespace irrcry::diagnostics {

struct CrashMetadata final {
    std::string application{"IrrCry Editor"};
    std::string version;
    std::string buildId;
    std::string configuration;
    std::string compiler;
    std::string platform;
    std::string cpu;
    std::string gpu;
    std::string graphicsDriver;
    std::filesystem::path lastAutosave;
    std::filesystem::path logFile;
};

/**
 * Crash context collector. The host may install the terminate hook, and platform-specific
 * exception/minidump handlers can feed captured stack traces through writeReport().
 * This class deliberately does not install POSIX signal handlers (not async-signal-safe).
 */
class CrashReporter final {
public:
    explicit CrashReporter(CrashMetadata metadata = {});
    ~CrashReporter();
    CrashReporter(const CrashReporter&) = delete;
    CrashReporter& operator=(const CrashReporter&) = delete;
    void setMetadata(CrashMetadata metadata);
    void addBreadcrumb(std::string_view message);
    [[nodiscard]] bool writeReport(const std::filesystem::path& output,
                                   std::string_view reason,
                                   std::string_view stackTrace = {},
                                   std::string* error = nullptr) const;
    bool installTerminateHandler(const std::filesystem::path& output);
    /**
     * Install platform crash handling. Windows writes a native .dmp using DbgHelp;
     * POSIX keeps the async-signal-safe boundary and augments std::terminate reports
     * with a best-effort native backtrace where execinfo is available.
     */
    bool installPlatformCrashHandlers(const std::filesystem::path& reportPath,
                                      bool includeIndirectMemory = true);
    void uninstallPlatformCrashHandlers() noexcept;
    [[nodiscard]] std::filesystem::path minidumpPath() const;
    void recordMinidumpPath(std::filesystem::path path);
    void setLastAutosavePath(std::filesystem::path path);
    void uninstallTerminateHandler() noexcept;
    [[nodiscard]] static std::string platformName();
private:
    mutable std::mutex mutex_;
    CrashMetadata metadata_;
    std::deque<std::string> breadcrumbs_;
    std::filesystem::path minidumpPath_;
    bool platformHandlersInstalled_{};
    static constexpr std::size_t MaxBreadcrumbs = 128;
};

} // namespace irrcry::diagnostics
