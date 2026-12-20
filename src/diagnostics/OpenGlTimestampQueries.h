#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::diagnostics {

struct GpuScopeResult final {
    std::uint64_t frameId{};
    std::uint32_t passIndex{};
    std::string label;
    double milliseconds{};
};

/**
 * Minimal OpenGL 3.3 / ARB_timer_query adapter without a compile-time GL SDK dependency.
 * The caller resolves the five GL entry points from the active context. Results are polled
 * asynchronously; poll() never requests GL_QUERY_RESULT until GL_QUERY_RESULT_AVAILABLE.
 */
class OpenGlTimestampQueries final {
public:
    using ProcResolver = std::function<void*(const char*)>;

    OpenGlTimestampQueries() = default;
    ~OpenGlTimestampQueries();
    OpenGlTimestampQueries(const OpenGlTimestampQueries&) = delete;
    OpenGlTimestampQueries& operator=(const OpenGlTimestampQueries&) = delete;

    [[nodiscard]] bool initialize(const ProcResolver& resolver, std::string* error = nullptr);
    [[nodiscard]] bool available() const noexcept;
    [[nodiscard]] std::uint64_t beginScope(std::uint64_t frameId, std::uint32_t passIndex,
                                          std::string label);
    [[nodiscard]] bool endScope(std::uint64_t token);
    [[nodiscard]] std::vector<GpuScopeResult> poll(std::size_t maximumResults = 64);
    void shutdown() noexcept;
    [[nodiscard]] std::size_t pendingCount() const noexcept { return pending_.size(); }

private:
    using GenQueriesFn = void (*)(int, unsigned int*);
    using DeleteQueriesFn = void (*)(int, const unsigned int*);
    using QueryCounterFn = void (*)(unsigned int, unsigned int);
    using GetQueryObjectivFn = void (*)(unsigned int, unsigned int, int*);
    using GetQueryObjectui64vFn = void (*)(unsigned int, unsigned int, std::uint64_t*);

    struct ActiveQuery final {
        std::uint64_t frameId{};
        std::uint32_t passIndex{};
        std::string label;
        unsigned int beginQuery{};
        unsigned int endQuery{};
    };
    struct PendingQuery final {
        std::uint64_t token{};
        ActiveQuery query;
    };

    void deletePair(unsigned int first, unsigned int second) noexcept;

    GenQueriesFn genQueries_{};
    DeleteQueriesFn deleteQueries_{};
    QueryCounterFn queryCounter_{};
    GetQueryObjectivFn getQueryObjectiv_{};
    GetQueryObjectui64vFn getQueryObjectui64v_{};
    std::unordered_map<std::uint64_t, ActiveQuery> active_;
    std::deque<PendingQuery> pending_;
    std::uint64_t nextToken_{1};
    static constexpr std::size_t MaxOutstandingQueries = 128;
    static constexpr unsigned int GlTimestamp = 0x8E28u;
    static constexpr unsigned int GlQueryResult = 0x8866u;
    static constexpr unsigned int GlQueryResultAvailable = 0x8867u;
};

} // namespace irrcry::diagnostics
