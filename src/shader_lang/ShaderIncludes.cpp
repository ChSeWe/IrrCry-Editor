#include "shader_lang/ShaderIncludes.h"
#include "core/Utf8Path.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <system_error>

namespace irrcry::shader {
namespace fs = std::filesystem;
namespace {
constexpr std::size_t kMaxSingleFileBytes = 2u * 1024u * 1024u;

bool inside(const fs::path& root, const fs::path& candidate) {
    auto r = root.begin(); auto c = candidate.begin();
    for (; r != root.end(); ++r, ++c) if (c == candidate.end() || *r != *c) return false;
    return true;
}

std::string trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    const auto last = value.find_last_not_of(" \t\r");
    return std::string(value.substr(first, last - first + 1));
}


bool updateBlockCommentState(std::string_view line, bool& inBlockComment) {
    bool inString = false;
    bool escaped = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (inBlockComment) {
            if (ch == '*' && i + 1 < line.size() && line[i + 1] == '/') { inBlockComment = false; ++i; }
            continue;
        }
        if (inString) {
            if (escaped) { escaped = false; continue; }
            if (ch == '\\') { escaped = true; continue; }
            if (ch == '\"') inString = false;
            continue;
        }
        if (ch == '\"') { inString = true; continue; }
        if (ch == '/' && i + 1 < line.size() && line[i + 1] == '/') break;
        if (ch == '/' && i + 1 < line.size() && line[i + 1] == '*') { inBlockComment = true; ++i; }
    }
    return inBlockComment;
}

bool validIncludeName(std::string_view name) {
    if (name.empty() || name.find('\0') != name.npos || name.find(':') != name.npos ||
        name.find('\n') != name.npos || name.find('\r') != name.npos) return false;
    std::string portable(name);
    std::replace(portable.begin(), portable.end(), '\\', '/');
    if (portable.front() == '/') return false;
    std::size_t begin = 0;
    while (begin <= portable.size()) {
        const auto end = portable.find('/', begin);
        const auto part = std::string_view(portable).substr(begin,
            end == std::string::npos ? portable.size() - begin : end - begin);
        if (part == "..") return false;
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return true;
}

class Expander final {
public:
    explicit Expander(IncludeOptions options) : options_(std::move(options)) {}

    IncludeResult run(std::string_view rootSource, const fs::path& sourceFile) {
        IncludeResult result;
        std::error_code ec;
        root_ = fs::weakly_canonical(fs::absolute(options_.allowedRoot.empty() ? sourceFile.parent_path() : options_.allowedRoot), ec);
        if (ec || !fs::is_directory(root_, ec) || ec) {
            fail(result, sourceFile, 1, "include root is not an accessible directory"); return result;
        }
        auto source = fs::weakly_canonical(fs::absolute(sourceFile), ec);
        if (ec || !inside(root_, source)) {
            fail(result, sourceFile, 1, "shader source resolves outside the allowed include root"); return result;
        }
        if (options_.maximumDepth == 0 || options_.maximumDepth > 128 ||
            options_.maximumExpandedBytes == 0 || options_.maximumExpandedBytes > 64u * 1024u * 1024u) {
            fail(result, sourceFile, 1, "include limits are outside the supported safety bounds"); return result;
        }
        result.success = expand(rootSource, source, 0, result.source, result);
        if (result.success) {
            std::sort(result.dependencies.begin(), result.dependencies.end());
            result.dependencies.erase(std::unique(result.dependencies.begin(), result.dependencies.end()), result.dependencies.end());
        } else {
            result.source.clear();
        }
        return result;
    }

private:
    void fail(IncludeResult& result, const fs::path& file, std::size_t line, std::string message) {
        if (result.diagnostic.message.empty()) result.diagnostic = {file, line, std::move(message)};
    }

    bool append(std::string& out, std::string_view text, const fs::path& file, std::size_t line, IncludeResult& result) {
        if (text.size() > options_.maximumExpandedBytes || out.size() > options_.maximumExpandedBytes - text.size()) {
            fail(result, file, line, "expanded shader exceeds the configured maximum source size");
            return false;
        }
        out.append(text);
        return true;
    }

    bool expand(std::string_view source, const fs::path& file, std::size_t depth,
                std::string& output, IncludeResult& result) {
        if (depth > options_.maximumDepth) { fail(result, file, 1, "maximum shader include depth exceeded"); return false; }
        if (source.size() > kMaxSingleFileBytes) { fail(result, file, 1, "shader source file exceeds 2 MiB"); return false; }

        const std::string canonicalKey = core::genericPathToUtf8(file);
        if (onceFiles_.contains(canonicalKey)) return true;
        if (activeFiles_.contains(canonicalKey)) { fail(result, file, 1, "cyclic shader include detected"); return false; }

        // A pre-scan makes #pragma once effective even when a file includes itself.
        bool declaresOnce = false;
        {
            std::istringstream lines{std::string(source)};
            std::string line;
            bool inBlockComment = false;
            while (std::getline(lines, line)) {
                const bool startsInsideComment = inBlockComment;
                if (!startsInsideComment && trim(line) == "#pragma once") declaresOnce = true;
                updateBlockCommentState(line, inBlockComment);
            }
        }
        if (declaresOnce) onceFiles_.insert(canonicalKey);
        activeFiles_.insert(canonicalKey);
        struct Pop final { std::set<std::string, std::less<>>& set; std::string key; ~Pop(){ set.erase(key); } } pop{activeFiles_, canonicalKey};

        std::size_t lineNumber = 0;
        std::size_t offset = 0;
        bool inBlockComment = false;
        while (offset <= source.size()) {
            const auto end = source.find('\n', offset);
            const auto count = end == std::string_view::npos ? source.size() - offset : end - offset;
            const auto rawLine = source.substr(offset, count);
            ++lineNumber;
            const auto stripped = trim(rawLine);
            const bool directiveEligible = !inBlockComment;
            if (directiveEligible && stripped == "#pragma once") {
                // The directive is consumed by the preprocessor.
            } else if (directiveEligible && stripped.starts_with("#include")) {
                std::string tail = trim(std::string_view(stripped).substr(8));
                if (tail.size() < 2 || tail.front() != '"') {
                    fail(result, file, lineNumber, "include directive must use #include \"relative/path\""); return false;
                }
                const auto closing = tail.find('"', 1);
                if (closing == std::string::npos) { fail(result, file, lineNumber, "unterminated shader include path"); return false; }
                const std::string includeName = tail.substr(1, closing - 1);
                const std::string trailing = trim(std::string_view(tail).substr(closing + 1));
                if (!trailing.empty() && !trailing.starts_with("//")) {
                    fail(result, file, lineNumber, "unexpected text after shader include directive"); return false;
                }
                if (!validIncludeName(includeName)) { fail(result, file, lineNumber, "shader include path must be safe and relative"); return false; }
                std::string portable = includeName;
                std::replace(portable.begin(), portable.end(), '\\', '/');
                std::error_code ec;
                const auto includePath = fs::weakly_canonical(file.parent_path() / core::pathFromUtf8(portable), ec);
                if (ec || !inside(root_, includePath) || !fs::is_regular_file(includePath, ec) || ec) {
                    fail(result, file, lineNumber, "shader include is missing or resolves outside the allowed root: " + includeName); return false;
                }
                const auto length = fs::file_size(includePath, ec);
                if (ec || length > kMaxSingleFileBytes) { fail(result, file, lineNumber, "shader include is unreadable or exceeds 2 MiB: " + includeName); return false; }
                std::ifstream input(includePath, std::ios::binary);
                if (!input) { fail(result, file, lineNumber, "cannot open shader include: " + includeName); return false; }
                const std::string included((std::istreambuf_iterator<char>(input)), {});
                result.dependencies.push_back(includePath);
                if (!expand(included, includePath, depth + 1, output, result)) return false;
            } else {
                if (!append(output, rawLine, file, lineNumber, result)) return false;
                if (end != std::string_view::npos && !append(output, "\n", file, lineNumber, result)) return false;
            }
            updateBlockCommentState(rawLine, inBlockComment);
            if (end == std::string_view::npos) break;
            offset = end + 1;
        }
        return true;
    }

    IncludeOptions options_;
    fs::path root_;
    std::set<std::string, std::less<>> activeFiles_;
    std::set<std::string, std::less<>> onceFiles_;
};
} // namespace

IncludeResult preprocessIncludes(std::string_view rootSource, const fs::path& sourceFile, const IncludeOptions& options) {
    return Expander(options).run(rootSource, sourceFile);
}

IncludeResult preprocessFile(const fs::path& sourceFile, const IncludeOptions& options) {
    IncludeResult failure;
    std::error_code ec;
    const auto size = fs::file_size(sourceFile, ec);
    if (ec || size > kMaxSingleFileBytes) {
        failure.diagnostic = {sourceFile, 1, "shader source is unreadable or exceeds 2 MiB"};
        return failure;
    }
    std::ifstream input(sourceFile, std::ios::binary);
    if (!input) { failure.diagnostic = {sourceFile, 1, "cannot open shader source"}; return failure; }
    const std::string source((std::istreambuf_iterator<char>(input)), {});
    return preprocessIncludes(source, sourceFile, options);
}

} // namespace irrcry::shader
