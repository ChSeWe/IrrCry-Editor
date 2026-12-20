#include "core/Logger.h"

#include <algorithm>

namespace irrcry::core {

Logger& Logger::instance() {
    static Logger s_instance;
    return s_instance;
}

Logger::SinkId Logger::addSink(SinkCallback callback, bool replayHistory) {
    std::vector<LogEntry> historySnapshot;
    SinkId assignedId = 0;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        assignedId = m_nextSinkId++;
        m_sinks.push_back(SinkRecord{assignedId, callback});
        if (replayHistory) {
            historySnapshot = m_history;
        }
    }

    if (callback) {
        for (const auto& entry : historySnapshot) {
            callback(entry);
        }
    }

    return assignedId;
}

void Logger::removeSink(SinkId id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::erase_if(m_sinks, [id](const SinkRecord& rec) { return rec.id == id; });
}

void Logger::log(LogLevel level, std::string_view message) {
    LogEntry entry{level, std::string(message)};
    std::vector<SinkCallback> callbacks;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        constexpr std::size_t kMaxHistory = 1000;
        if (m_history.size() >= kMaxHistory) {
            m_history.erase(m_history.begin());
        }
        m_history.push_back(entry);

        callbacks.reserve(m_sinks.size());
        for (const auto& sink : m_sinks) {
            if (sink.callback) {
                callbacks.push_back(sink.callback);
            }
        }
    }

    for (const auto& cb : callbacks) {
        cb(entry);
    }
}

std::vector<LogEntry> Logger::history() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_history;
}

void Logger::clearHistory() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_history.clear();
}

} // namespace irrcry::core
