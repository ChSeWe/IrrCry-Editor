#include "diagnostics/OpenGlTimestampQueries.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace irrcry::diagnostics {

OpenGlTimestampQueries::~OpenGlTimestampQueries() { shutdown(); }

bool OpenGlTimestampQueries::initialize(const ProcResolver& resolver, std::string* error) {
    shutdown();
    if (!resolver) {
        if (error) *error = "OpenGL procedure resolver is empty";
        return false;
    }
    genQueries_ = reinterpret_cast<GenQueriesFn>(resolver("glGenQueries"));
    deleteQueries_ = reinterpret_cast<DeleteQueriesFn>(resolver("glDeleteQueries"));
    queryCounter_ = reinterpret_cast<QueryCounterFn>(resolver("glQueryCounter"));
    getQueryObjectiv_ = reinterpret_cast<GetQueryObjectivFn>(resolver("glGetQueryObjectiv"));
    getQueryObjectui64v_ = reinterpret_cast<GetQueryObjectui64vFn>(resolver("glGetQueryObjectui64v"));
    if (!available()) {
        shutdown();
        if (error) *error = "GL_ARB_timer_query / OpenGL 3.3 timestamp entry points are unavailable";
        return false;
    }
    return true;
}

bool OpenGlTimestampQueries::available() const noexcept {
    return genQueries_ && deleteQueries_ && queryCounter_ && getQueryObjectiv_ && getQueryObjectui64v_;
}

std::uint64_t OpenGlTimestampQueries::beginScope(std::uint64_t frameId, std::uint32_t passIndex,
                                                  std::string label) {
    if (!available() || label.empty() || pending_.size() + active_.size() >= MaxOutstandingQueries)
        return 0;
    unsigned int ids[2]{};
    genQueries_(2, ids);
    if (ids[0] == 0 || ids[1] == 0) {
        if (ids[0] || ids[1]) deleteQueries_(2, ids);
        return 0;
    }
    queryCounter_(ids[0], GlTimestamp);
    std::uint64_t token = nextToken_++;
    if (token == 0) token = nextToken_++;
    active_.emplace(token, ActiveQuery{frameId, passIndex, std::move(label), ids[0], ids[1]});
    return token;
}

bool OpenGlTimestampQueries::endScope(std::uint64_t token) {
    const auto it = active_.find(token);
    if (it == active_.end() || !available()) return false;
    queryCounter_(it->second.endQuery, GlTimestamp);
    pending_.push_back(PendingQuery{token, std::move(it->second)});
    active_.erase(it);
    return true;
}

std::vector<GpuScopeResult> OpenGlTimestampQueries::poll(std::size_t maximumResults) {
    std::vector<GpuScopeResult> results;
    if (!available() || maximumResults == 0) return results;
    results.reserve(std::min(maximumResults, pending_.size()));
    for (auto it = pending_.begin(); it != pending_.end() && results.size() < maximumResults;) {
        int ready = 0;
        getQueryObjectiv_(it->query.endQuery, GlQueryResultAvailable, &ready);
        if (ready == 0) {
            ++it;
            continue;
        }
        std::uint64_t beginNs = 0, endNs = 0;
        getQueryObjectui64v_(it->query.beginQuery, GlQueryResult, &beginNs);
        getQueryObjectui64v_(it->query.endQuery, GlQueryResult, &endNs);
        if (endNs >= beginNs) {
            const double milliseconds = static_cast<double>(endNs - beginNs) / 1.0e6;
            if (std::isfinite(milliseconds)) {
                results.push_back({it->query.frameId, it->query.passIndex, it->query.label, milliseconds});
            }
        }
        deletePair(it->query.beginQuery, it->query.endQuery);
        it = pending_.erase(it);
    }
    return results;
}

void OpenGlTimestampQueries::deletePair(unsigned int first, unsigned int second) noexcept {
    if (!deleteQueries_) return;
    const unsigned int ids[2]{first, second};
    deleteQueries_(2, ids);
}

void OpenGlTimestampQueries::shutdown() noexcept {
    if (deleteQueries_) {
        for (const auto& [token, query] : active_) {
            (void)token;
            deletePair(query.beginQuery, query.endQuery);
        }
        for (const auto& query : pending_) deletePair(query.query.beginQuery, query.query.endQuery);
    }
    active_.clear();
    pending_.clear();
    genQueries_ = nullptr;
    deleteQueries_ = nullptr;
    queryCounter_ = nullptr;
    getQueryObjectiv_ = nullptr;
    getQueryObjectui64v_ = nullptr;
}

} // namespace irrcry::diagnostics
