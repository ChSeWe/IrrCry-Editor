#pragma once

#include "core/Types.h"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::core {

struct LogEntry {
    LogLevel level{LogLevel::Info};
    std::string message;
};

/**
 * @brief Thread-safe, Qt-free central logger with sink subscription support.
 */
class Logger final {
public:
    using SinkId = std::uint64_t;
    using SinkCallback = std::function<void(const LogEntry&)>;

    static Logger& instance();

    SinkId addSink(SinkCallback callback, bool replayHistory = true);
    void removeSink(SinkId id);

    void log(LogLevel level, std::string_view message);
    void trace(std::string_view message) { log(LogLevel::Trace, message); }
    void info(std::string_view message) { log(LogLevel::Info, message); }
    void warn(std::string_view message) { log(LogLevel::Warning, message); }
    void error(std::string_view message) { log(LogLevel::Error, message); }

    [[nodiscard]] std::vector<LogEntry> history() const;
    void clearHistory();

private:
    Logger() = default;

    struct SinkRecord {
        SinkId id{0};
        SinkCallback callback;
    };

    mutable std::mutex m_mutex;
    SinkId m_nextSinkId{1};
    std::vector<SinkRecord> m_sinks;
    std::vector<LogEntry> m_history;
};

} // namespace irrcry::core
