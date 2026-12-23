#include "assets/AssetRedirects.h"
#include "core/Utf8Path.h"

#include <fstream>
#include <iterator>
#include <set>
#include <system_error>

#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#else
#  include <cstdio>
#endif

namespace irrcry::assets {
namespace fs = std::filesystem;
namespace {
constexpr std::size_t kMaxRedirectFileBytes = 8u * 1024u * 1024u;
void setError(std::string* error, std::string message) { if (error) *error = std::move(message); }

bool writeAtomic(const fs::path& path, std::string_view contents, std::string* error) {
    std::error_code ec;
    if (!path.parent_path().empty()) fs::create_directories(path.parent_path(), ec);
    if (ec) { setError(error, "cannot create redirect directory: " + ec.message()); return false; }
    fs::path temporary = path; temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) { setError(error, "cannot create temporary redirect registry"); return false; }
        out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        out.flush();
        if (!out.good()) { setError(error, "cannot write temporary redirect registry"); out.close(); fs::remove(temporary, ec); return false; }
    }
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        setError(error, "cannot atomically replace redirect registry (Win32 error " + std::to_string(GetLastError()) + ")");
        fs::remove(temporary, ec); return false;
    }
#else
    if (std::rename(temporary.c_str(), path.c_str()) != 0) {
        setError(error, "cannot atomically replace redirect registry"); fs::remove(temporary, ec); return false;
    }
#endif
    return true;
}

bool readGuid(const core::json::Value* value, assetfmt::Guid& guid) {
    std::string text;
    return core::json::asString(value, text) && assetfmt::Guid::parseUuid(text, guid) && !guid.isZero();
}
} // namespace

core::json::Value SoftAssetRef::toJson() const {
    core::json::Value::Object object;
    if (!guid.isZero()) object.emplace("guid", guid.toString());
    if (!fallbackPath.empty()) object.emplace("path", fallbackPath);
    return object;
}

bool SoftAssetRef::fromJson(const core::json::Value& value, SoftAssetRef& output, std::string* error) {
    if (!value.isObject()) { setError(error, "soft asset reference must be an object"); return false; }
    SoftAssetRef parsed;
    if (const auto* guidValue = value.get("guid")) {
        if (!guidValue->isString() || !assetfmt::Guid::parseUuid(guidValue->string(), parsed.guid) || parsed.guid.isZero()) {
            setError(error, "soft asset reference contains an invalid GUID"); return false;
        }
    }
    if (const auto* pathValue = value.get("path")) {
        if (!pathValue->isString()) { setError(error, "soft asset reference path must be a string"); return false; }
        parsed.fallbackPath = pathValue->string();
        if (!parsed.fallbackPath.empty()) {
            const auto normalized = AssetRedirectRegistry::normalizePath(parsed.fallbackPath);
            if (!normalized) { setError(error, "soft asset reference path is not a safe project-relative path"); return false; }
            parsed.fallbackPath = *normalized;
        }
    }
    if (parsed.empty()) { setError(error, "soft asset reference requires a GUID or fallback path"); return false; }
    output = std::move(parsed);
    if (error) error->clear();
    return true;
}

std::optional<std::string> AssetRedirectRegistry::normalizePath(std::string_view path) {
    if (path.empty() || path.find('\0') != std::string_view::npos ||
        path.find('\n') != std::string_view::npos || path.find('\r') != std::string_view::npos ||
        path.find('\t') != std::string_view::npos || path.find(':') != std::string_view::npos)
        return std::nullopt;
    std::string normalized(path);
    for (char& ch : normalized) if (ch == '\\') ch = '/';
    if (normalized.empty() || normalized.front() == '/') return std::nullopt;
    std::string result;
    std::size_t begin = 0;
    while (begin <= normalized.size()) {
        const auto end = normalized.find('/', begin);
        const auto segment = std::string_view(normalized).substr(begin,
            end == std::string::npos ? normalized.size() - begin : end - begin);
        if (segment == "..") return std::nullopt;
        if (!segment.empty() && segment != ".") {
            if (!result.empty()) result.push_back('/');
            result.append(segment);
        }
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    if (result.empty()) return std::nullopt;
    return result;
}

std::optional<assetfmt::Guid> AssetRedirectRegistry::resolveGuid(const assetfmt::Guid& guid) const {
    if (guid.isZero()) return std::nullopt;
    std::string current = guid.toString();
    std::set<std::string, std::less<>> seen;
    for (unsigned depth = 0; depth < 64; ++depth) {
        if (!seen.insert(current).second) return std::nullopt;
        const auto found = guidRedirects_.find(current);
        if (found == guidRedirects_.end()) {
            assetfmt::Guid resolved;
            if (!assetfmt::Guid::parseUuid(current, resolved) || resolved.isZero()) return std::nullopt;
            return resolved;
        }
        current = found->second;
    }
    return std::nullopt;
}

std::optional<std::string> AssetRedirectRegistry::resolvePath(std::string_view path) const {
    auto normalized = normalizePath(path);
    if (!normalized) return std::nullopt;
    std::string current = *normalized;
    std::set<std::string, std::less<>> seen;
    for (unsigned depth = 0; depth < 64; ++depth) {
        if (!seen.insert(current).second) return std::nullopt;
        const auto found = pathRedirects_.find(current);
        if (found == pathRedirects_.end()) return current;
        current = found->second;
    }
    return std::nullopt;
}

std::function<std::optional<std::string>(std::string_view)> AssetRedirectRegistry::makePathResolver() const {
    // Own a snapshot so AssetManager's worker thread never depends on the lifetime
    // or mutation state of the editor-side registry object.
    const auto redirects = pathRedirects_;
    return [redirects](std::string_view path) -> std::optional<std::string> {
        auto normalized = AssetRedirectRegistry::normalizePath(path);
        if (!normalized) return std::nullopt;
        std::string current = *normalized;
        std::set<std::string, std::less<>> seen;
        for (unsigned depth = 0; depth < 64; ++depth) {
            if (!seen.insert(current).second) return std::nullopt;
            const auto found = redirects.find(current);
            if (found == redirects.end()) return current;
            current = found->second;
        }
        return std::nullopt;
    };
}

bool AssetRedirectRegistry::addGuidRedirect(const assetfmt::Guid& from, const assetfmt::Guid& to, std::string* error) {
    if (error) error->clear();
    if (from.isZero() || to.isZero() || from == to) { setError(error, "GUID redirect requires two distinct non-zero GUIDs"); return false; }
    const auto key = from.toString(), target = to.toString();
    auto previous = guidRedirects_.find(key);
    const bool hadPrevious = previous != guidRedirects_.end();
    const std::string oldTarget = hadPrevious ? previous->second : std::string{};
    guidRedirects_.insert_or_assign(key, target);
    if (!resolveGuid(from)) {
        if (hadPrevious) guidRedirects_.insert_or_assign(key, oldTarget); else guidRedirects_.erase(key);
        setError(error, "GUID redirect would create a cycle or exceed the redirect depth limit");
        return false;
    }
    return true;
}

bool AssetRedirectRegistry::addPathRedirect(std::string_view from, std::string_view to, std::string* error) {
    if (error) error->clear();
    const auto source = normalizePath(from), target = normalizePath(to);
    if (!source || !target || *source == *target) { setError(error, "path redirect requires two distinct safe project-relative paths"); return false; }
    const auto old = pathRedirects_.find(*source);
    const bool hadOld = old != pathRedirects_.end();
    const std::string oldTarget = hadOld ? old->second : std::string{};
    pathRedirects_.insert_or_assign(*source, *target);
    if (!resolvePath(*source)) {
        if (hadOld) pathRedirects_.insert_or_assign(*source, oldTarget); else pathRedirects_.erase(*source);
        setError(error, "path redirect would create a cycle or exceed the redirect depth limit");
        return false;
    }
    return true;
}

bool AssetRedirectRegistry::removeGuidRedirect(const assetfmt::Guid& from) {
    if (from.isZero()) return false;
    return guidRedirects_.erase(from.toString()) != 0;
}

bool AssetRedirectRegistry::removePathRedirect(std::string_view from) {
    const auto normalized = normalizePath(from);
    return normalized && pathRedirects_.erase(*normalized) != 0;
}

std::optional<ResolvedSoftAssetRef> AssetRedirectRegistry::resolve(
    const SoftAssetRef& reference, const AssetDatabase& database, std::string* error) const {
    if (error) error->clear();
    if (reference.empty()) { setError(error, "cannot resolve an empty soft asset reference"); return std::nullopt; }
    if (!reference.guid.isZero()) {
        const auto finalGuid = resolveGuid(reference.guid);
        if (!finalGuid) { setError(error, "asset GUID redirect chain is invalid or cyclic"); return std::nullopt; }
        if (const auto* record = database.findByGuid(*finalGuid))
            return ResolvedSoftAssetRef{record->guid, record->relativePath, record->type};
    }
    if (!reference.fallbackPath.empty()) {
        const auto finalPath = resolvePath(reference.fallbackPath);
        if (!finalPath) { setError(error, "asset path redirect chain is invalid or cyclic"); return std::nullopt; }
        if (const auto* record = database.findByPath(*finalPath))
            return ResolvedSoftAssetRef{record->guid, record->relativePath, record->type};
    }
    setError(error, "soft asset reference does not resolve in the current AssetDatabase");
    return std::nullopt;
}

core::json::Value AssetRedirectRegistry::toJson() const {
    core::json::Value::Object root;
    root.emplace("schemaVersion", static_cast<int>(SchemaVersion));
    core::json::Value::Array guidRows;
    for (const auto& [from, to] : guidRedirects_) {
        core::json::Value::Object row; row.emplace("from", from); row.emplace("to", to); guidRows.emplace_back(std::move(row));
    }
    core::json::Value::Array pathRows;
    for (const auto& [from, to] : pathRedirects_) {
        core::json::Value::Object row; row.emplace("from", from); row.emplace("to", to); pathRows.emplace_back(std::move(row));
    }
    root.emplace("guidRedirects", std::move(guidRows));
    root.emplace("pathRedirects", std::move(pathRows));
    return root;
}

bool AssetRedirectRegistry::fromJson(const core::json::Value& value, std::string* error) {
    if (error) error->clear();
    try {
        std::uint32_t version{};
        if (!value.isObject() || !core::json::asUInt(value.get("schemaVersion"), version) || version != SchemaVersion)
            throw std::runtime_error("unsupported AssetRedirects schemaVersion");
        const auto* guidRows = value.get("guidRedirects");
        const auto* pathRows = value.get("pathRedirects");
        if (!guidRows || !guidRows->isArray() || !pathRows || !pathRows->isArray() ||
            guidRows->array().size() > 100000 || pathRows->array().size() > 100000)
            throw std::runtime_error("redirect arrays are missing or exceed 100000 entries");
        AssetRedirectRegistry parsed;
        std::set<std::string, std::less<>> seenGuidSources;
        std::set<std::string, std::less<>> seenPathSources;
        for (const auto& row : guidRows->array()) {
            assetfmt::Guid from, to;
            if (!row.isObject() || !readGuid(row.get("from"), from) || !readGuid(row.get("to"), to))
                throw std::runtime_error("invalid GUID redirect row");
            if (!seenGuidSources.insert(from.toString()).second) throw std::runtime_error("duplicate GUID redirect source");
            std::string detail;
            if (!parsed.addGuidRedirect(from, to, &detail)) throw std::runtime_error(detail);
        }
        for (const auto& row : pathRows->array()) {
            std::string from, to;
            if (!row.isObject() || !core::json::asString(row.get("from"), from) || !core::json::asString(row.get("to"), to))
                throw std::runtime_error("invalid path redirect row");
            const auto normalizedSource = normalizePath(from);
            if (!normalizedSource || !seenPathSources.insert(*normalizedSource).second)
                throw std::runtime_error("invalid or duplicate path redirect source");
            std::string detail;
            if (!parsed.addPathRedirect(from, to, &detail)) throw std::runtime_error(detail);
        }
        *this = std::move(parsed);
        return true;
    } catch (const std::exception& exception) {
        setError(error, exception.what());
        return false;
    }
}

bool AssetRedirectRegistry::load(const fs::path& path, std::string* error) {
    if (error) error->clear();
    std::ifstream input(path, std::ios::binary);
    if (!input) { setError(error, "cannot open asset redirect registry: " + core::pathToUtf8(path)); return false; }
    input.seekg(0, std::ios::end); const auto length = input.tellg();
    if (length <= 0 || static_cast<std::uintmax_t>(length) > kMaxRedirectFileBytes) {
        setError(error, "asset redirect registry is empty or exceeds 8 MiB"); return false;
    }
    input.seekg(0, std::ios::beg);
    const std::string source((std::istreambuf_iterator<char>(input)), {});
    try { return fromJson(core::json::Parser(source).parse(), error); }
    catch (const std::exception& exception) { setError(error, exception.what()); return false; }
}

bool AssetRedirectRegistry::saveAtomic(const fs::path& path, std::string* error) const {
    if (error) error->clear();
    return writeAtomic(path, core::json::dump(toJson(), 2), error);
}

} // namespace irrcry::assets
