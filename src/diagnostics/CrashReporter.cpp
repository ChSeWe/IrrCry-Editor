#include "core/Utf8Path.h"
#include "diagnostics/CrashReporter.h"

#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <ctime>
#include <exception>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#elif defined(__APPLE__) || defined(__linux__)
#include <execinfo.h>
#include <unistd.h>
#endif

namespace irrcry::diagnostics {
namespace {
CrashReporter* g_reporter = nullptr;
std::filesystem::path g_reportPath;
std::terminate_handler g_previousTerminate = nullptr;

#if defined(_WIN32)
using MiniDumpWriteDumpFn = BOOL (WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
    PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION,
    PMINIDUMP_CALLBACK_INFORMATION);
using SetUnhandledExceptionFilterFn = LPTOP_LEVEL_EXCEPTION_FILTER (WINAPI*)(LPTOP_LEVEL_EXCEPTION_FILTER);
HMODULE g_dbgHelp = nullptr;
MiniDumpWriteDumpFn g_miniDumpWriteDump = nullptr;
LPTOP_LEVEL_EXCEPTION_FILTER g_previousUnhandledFilter = nullptr;
bool g_includeIndirectMemory = true;
#endif

std::string exceptionText() {
    try { if (auto e = std::current_exception()) std::rethrow_exception(e); }
    catch (const std::exception& e) { return e.what(); }
    catch (...) { return "Unknown non-standard exception"; }
    return "std::terminate called without an active exception";
}

std::string nativeStackTrace() {
#if defined(_WIN32)
    void* frames[48]{};
    const USHORT count = CaptureStackBackTrace(0, 48, frames, nullptr);
    std::ostringstream out;
    out << "Raw return addresses (symbol resolution requires matching PDB files):\n";
    for (USHORT i = 0; i < count; ++i) out << "  [" << i << "] " << frames[i] << '\n';
    return out.str();
#elif defined(__APPLE__) || defined(__linux__)
    void* frames[48]{};
    const int count = ::backtrace(frames, 48);
    char** symbols = count > 0 ? ::backtrace_symbols(frames, count) : nullptr;
    std::ostringstream out;
    if (!symbols) return "Native backtrace unavailable (backtrace_symbols failed).";
    for (int i = 0; i < count; ++i) out << "  [" << i << "] " << symbols[i] << '\n';
    std::free(symbols);
    return out.str();
#else
    return "Native backtrace unavailable on this platform.";
#endif
}

#if defined(_WIN32)
std::filesystem::path makeDumpPath() {
    const auto now = std::chrono::system_clock::now();
    const auto raw = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
    gmtime_s(&tm, &raw);
    std::ostringstream suffix;
    suffix << std::put_time(&tm, "%Y%m%d_%H%M%S") << "_pid" << GetCurrentProcessId() << ".dmp";
    auto base = g_reportPath;
    if (base.has_extension()) base.replace_extension();
    base += core::pathFromUtf8("_" + suffix.str());
    return base;
}

LONG WINAPI unhandledExceptionFilter(EXCEPTION_POINTERS* exceptionInfo) {
    if (!g_reporter) return EXCEPTION_CONTINUE_SEARCH;
    const auto dumpPath = makeDumpPath();
    bool dumpWritten = false;
    HANDLE file = CreateFileW(dumpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        if (g_miniDumpWriteDump) {
            MINIDUMP_EXCEPTION_INFORMATION exception{};
            exception.ThreadId = GetCurrentThreadId();
            exception.ExceptionPointers = exceptionInfo;
            exception.ClientPointers = FALSE;
            MINIDUMP_TYPE type = static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo);
            if (g_includeIndirectMemory)
                type = static_cast<MINIDUMP_TYPE>(type | MiniDumpWithIndirectlyReferencedMemory);
            dumpWritten = g_miniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                                               type, &exception, nullptr, nullptr) == TRUE;
        }
        CloseHandle(file);
        if (!dumpWritten) DeleteFileW(dumpPath.c_str());
    }
    if (dumpWritten) g_reporter->recordMinidumpPath(dumpPath);

    std::ostringstream reason;
    if (exceptionInfo && exceptionInfo->ExceptionRecord) {
        reason << "Unhandled Windows exception 0x" << std::hex
               << exceptionInfo->ExceptionRecord->ExceptionCode << " at "
               << exceptionInfo->ExceptionRecord->ExceptionAddress;
    } else {
        reason << "Unhandled Windows exception (exception record unavailable)";
    }
    if (dumpWritten) reason << "\nNative minidump: " << core::pathToUtf8(dumpPath);
    const auto stack = nativeStackTrace();
    std::string ignored;
    (void)g_reporter->writeReport(g_reportPath, reason.str(), stack, &ignored);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif
} // namespace

CrashReporter::CrashReporter(CrashMetadata metadata) : metadata_(std::move(metadata)) {
    if (metadata_.platform.empty()) metadata_.platform = platformName();
}
CrashReporter::~CrashReporter() { uninstallPlatformCrashHandlers(); uninstallTerminateHandler(); }
void CrashReporter::setMetadata(CrashMetadata metadata) {
    std::lock_guard lock(mutex_);
    if (metadata.platform.empty()) metadata.platform = platformName();
    metadata_ = std::move(metadata);
}
void CrashReporter::addBreadcrumb(std::string_view message) {
    if (message.empty()) return;
    std::lock_guard lock(mutex_);
    breadcrumbs_.emplace_back(message.substr(0, 1024));
    if (breadcrumbs_.size() > MaxBreadcrumbs) breadcrumbs_.pop_front();
}
bool CrashReporter::writeReport(const std::filesystem::path& output, std::string_view reason,
                                std::string_view stack, std::string* error) const {
    try {
        CrashMetadata metadata;
        std::deque<std::string> crumbs;
        std::filesystem::path dump;
        {
            std::lock_guard lock(mutex_);
            metadata = metadata_;
            crumbs = breadcrumbs_;
            dump = minidumpPath_;
        }
        if (!output.parent_path().empty()) std::filesystem::create_directories(output.parent_path());
        auto temporary = output;
        temporary += ".tmp";
        const auto now = std::chrono::system_clock::now();
        const auto time = std::chrono::system_clock::to_time_t(now);
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("Cannot create crash report");
        out << "IrrCry Editor crash report\n==========================\n";
        out << "Timestamp: " << std::put_time(std::gmtime(&time), "%Y-%m-%dT%H:%M:%SZ") << "\n";
        out << "Application: " << metadata.application << "\nVersion: " << metadata.version
            << "\nBuild ID: " << metadata.buildId << "\nConfiguration: " << metadata.configuration
            << "\nCompiler: " << metadata.compiler << "\nPlatform: " << metadata.platform
            << "\nCPU: " << metadata.cpu << "\nGPU: " << metadata.gpu
            << "\nDriver: " << metadata.graphicsDriver << "\n";
        out << "Last autosave: " << core::pathToUtf8(metadata.lastAutosave) << "\nLog file: "
            << core::pathToUtf8(metadata.logFile) << "\n";
        if (!dump.empty()) out << "Native minidump: " << core::pathToUtf8(dump) << "\n";
        out << "\nReason:\n" << reason << "\n\nStack trace:\n" << stack << "\n\nRecent breadcrumbs:\n";
        for (const auto& crumb : crumbs) out << "- " << crumb << "\n";
        out.flush();
        if (!out.good()) throw std::runtime_error("Failed writing crash report");
        out.close();
        std::error_code ec;
        std::filesystem::rename(temporary, output, ec);
        if (ec) {
            std::filesystem::remove(output, ec);
            ec.clear();
            std::filesystem::rename(temporary, output, ec);
        }
        if (ec) throw std::runtime_error("Failed committing crash report: " + ec.message());
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

bool CrashReporter::installTerminateHandler(const std::filesystem::path& output) {
    if (g_reporter == this) {
        g_reportPath = output;
        return true;
    }
    if (g_reporter && g_reporter != this) g_reporter->uninstallTerminateHandler();
    g_reporter = this;
    g_reportPath = output;
    g_previousTerminate = std::set_terminate([]() {
        if (g_reporter) {
            const auto reason = exceptionText();
            const auto stack = nativeStackTrace();
            std::string ignored;
            (void)g_reporter->writeReport(g_reportPath, reason, stack, &ignored);
        }
        if (g_previousTerminate) g_previousTerminate();
        std::abort();
    });
    return true;
}

bool CrashReporter::installPlatformCrashHandlers(const std::filesystem::path& reportPath,
                                                  bool includeIndirectMemory) {
    if (platformHandlersInstalled_) return true;
    if (!installTerminateHandler(reportPath)) return false;
#if defined(_WIN32)
    if (g_dbgHelp == nullptr) {
        g_dbgHelp = LoadLibraryW(L"DbgHelp.dll");
        if (g_dbgHelp) {
            g_miniDumpWriteDump = reinterpret_cast<MiniDumpWriteDumpFn>(
                GetProcAddress(g_dbgHelp, "MiniDumpWriteDump"));
        }
    }
    if (!g_dbgHelp || !g_miniDumpWriteDump) {
        uninstallTerminateHandler();
        return false;
    }
    g_includeIndirectMemory = includeIndirectMemory;
    g_previousUnhandledFilter = SetUnhandledExceptionFilter(&unhandledExceptionFilter);
    {
        std::lock_guard lock(mutex_);
        minidumpPath_.clear(); // The actual timestamped path is written in the text report.
    }
#elif defined(__APPLE__) || defined(__linux__)
    (void)includeIndirectMemory;
    // Do not install signal handlers which would call std::filesystem, mutexes or C++ I/O.
    // Native stack traces are emitted for std::terminate; OS/core-dump policy remains external.
#else
    (void)includeIndirectMemory;
#endif
    platformHandlersInstalled_ = true;
    return true;
}

void CrashReporter::uninstallPlatformCrashHandlers() noexcept {
    if (!platformHandlersInstalled_) return;
#if defined(_WIN32)
    SetUnhandledExceptionFilter(g_previousUnhandledFilter);
    g_previousUnhandledFilter = nullptr;
#endif
    platformHandlersInstalled_ = false;
}

std::filesystem::path CrashReporter::minidumpPath() const {
    std::lock_guard lock(mutex_);
    return minidumpPath_;
}

void CrashReporter::recordMinidumpPath(std::filesystem::path path) {
    std::lock_guard lock(mutex_);
    minidumpPath_ = std::move(path);
}
void CrashReporter::setLastAutosavePath(std::filesystem::path path) {
    std::lock_guard lock(mutex_);
    metadata_.lastAutosave = std::move(path);
}

void CrashReporter::uninstallTerminateHandler() noexcept {
    if (g_reporter == this) {
        std::set_terminate(g_previousTerminate ? g_previousTerminate : std::get_terminate());
        g_reporter = nullptr;
        g_reportPath.clear();
        g_previousTerminate = nullptr;
    }
}

std::string CrashReporter::platformName() {
#if defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#elif defined(__linux__)
    return "Linux";
#else
    return "Unknown";
#endif
}
} // namespace irrcry::diagnostics
