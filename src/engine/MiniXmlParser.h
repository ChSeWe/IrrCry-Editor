#pragma once

#include <cctype>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace irrcry::engine::detail {

struct XmlElement {
    std::string tag;
    std::unordered_map<std::string, std::string> attrs;
    std::vector<XmlElement> children;
};

inline std::string unescapeXml(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '&') {
            if (input.compare(i, 5, "&amp;") == 0) { out.push_back('&'); i += 4; continue; }
            if (input.compare(i, 4, "&lt;") == 0) { out.push_back('<'); i += 3; continue; }
            if (input.compare(i, 4, "&gt;") == 0) { out.push_back('>'); i += 3; continue; }
            if (input.compare(i, 6, "&quot;") == 0) { out.push_back('"'); i += 5; continue; }
            if (input.compare(i, 6, "&apos;") == 0) { out.push_back('\''); i += 5; continue; }
        }
        out.push_back(input[i]);
    }
    return out;
}

/**
 * Small, owning XML parser for the editor's simple CryLevel/CryPrefab documents.
 * It intentionally supports elements, quoted attributes, comments and an XML
 * declaration; DTDs/entities beyond the five predefined XML entities are not
 * needed by these project-owned formats.
 *
 * The parser owns its input. This is important: constructing it from
 * stream.str() must not leave a dangling reference to a temporary string.
 */
class MiniXmlParser final {
public:
    explicit MiniXmlParser(std::string text) : m_text(std::move(text)) {}

    bool parseRoot(XmlElement& root, std::string* outError) {
        // UTF-8 BOM is legal at the beginning of an XML byte stream.
        if (m_text.size() >= 3 &&
            static_cast<unsigned char>(m_text[0]) == 0xEF &&
            static_cast<unsigned char>(m_text[1]) == 0xBB &&
            static_cast<unsigned char>(m_text[2]) == 0xBF) {
            m_pos = 3;
        }
        if (!skipWsAndComments(outError)) return false;
        if (startsWith("<?xml")) {
            const std::size_t endDecl = m_text.find("?>", m_pos + 5);
            if (endDecl == std::string::npos) {
                return fail("Unterminated XML declaration", outError);
            }
            m_pos = endDecl + 2;
        }
        if (!skipWsAndComments(outError)) return false;
        if (m_pos >= m_text.size()) return fail("XML document is empty", outError);
        if (!parseElement(root, outError)) return false;
        if (!skipWsAndComments(outError)) return false;
        if (m_pos != m_text.size()) {
            return fail("Unexpected content after the root XML element", outError);
        }
        return true;
    }

private:
    bool parseElement(XmlElement& out, std::string* outError) {
        if (!skipWsAndComments(outError)) return false;
        if (m_pos >= m_text.size() || m_text[m_pos] != '<') {
            return fail("Expected '<' starting XML element", outError);
        }
        ++m_pos;
        out.tag = readIdentifier();
        if (out.tag.empty()) return fail("XML element has an empty or invalid tag name", outError);

        while (m_pos < m_text.size()) {
            skipWs();
            if (startsWith("/>")) {
                m_pos += 2;
                return true;
            }
            if (m_pos < m_text.size() && m_text[m_pos] == '>') {
                ++m_pos;
                break;
            }

            const std::string attrName = readIdentifier();
            if (attrName.empty()) {
                return fail("Invalid attribute name in <" + out.tag + ">", outError);
            }
            skipWs();
            if (m_pos >= m_text.size() || m_text[m_pos] != '=') {
                return fail("Expected '=' after attribute '" + attrName + "'", outError);
            }
            ++m_pos;
            skipWs();
            std::string attrVal;
            if (!readQuotedString(attrVal)) {
                return fail("Expected quoted value for attribute '" + attrName + "'", outError);
            }
            out.attrs.emplace(attrName, unescapeXml(attrVal));
        }

        while (m_pos < m_text.size()) {
            if (!skipWsAndComments(outError)) return false;
            if (startsWith("</")) {
                m_pos += 2;
                const std::string closeTag = readIdentifier();
                skipWs();
                if (m_pos >= m_text.size() || m_text[m_pos] != '>' || closeTag != out.tag) {
                    return fail("Mismatched closing tag for <" + out.tag + ">", outError);
                }
                ++m_pos;
                return true;
            }
            if (m_pos < m_text.size() && m_text[m_pos] == '<') {
                XmlElement child;
                if (!parseElement(child, outError)) return false;
                out.children.push_back(std::move(child));
            } else {
                while (m_pos < m_text.size() && m_text[m_pos] != '<') ++m_pos;
            }
        }
        return fail("Unexpected end of file inside <" + out.tag + ">", outError);
    }

    bool skipWsAndComments(std::string* outError) {
        while (m_pos < m_text.size()) {
            skipWs();
            if (startsWith("<!--")) {
                const std::size_t endComment = m_text.find("-->", m_pos + 4);
                if (endComment == std::string::npos) {
                    return fail("Unterminated XML comment", outError);
                }
                m_pos = endComment + 3;
            } else {
                break;
            }
        }
        return true;
    }

    void skipWs() {
        while (m_pos < m_text.size() &&
               std::isspace(static_cast<unsigned char>(m_text[m_pos]))) {
            ++m_pos;
        }
    }

    [[nodiscard]] bool startsWith(const char* prefix) const {
        return m_text.compare(m_pos, std::char_traits<char>::length(prefix), prefix) == 0;
    }

    std::string readIdentifier() {
        const std::size_t start = m_pos;
        while (m_pos < m_text.size()) {
            const unsigned char c = static_cast<unsigned char>(m_text[m_pos]);
            if (std::isalnum(c) || c == '_' || c == '-' || c == ':') ++m_pos;
            else break;
        }
        return m_text.substr(start, m_pos - start);
    }

    bool readQuotedString(std::string& out) {
        if (m_pos >= m_text.size()) return false;
        const char quote = m_text[m_pos];
        if (quote != '"' && quote != '\'') return false;
        ++m_pos;
        const std::size_t start = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos] != quote) ++m_pos;
        if (m_pos >= m_text.size()) return false;
        out = m_text.substr(start, m_pos - start);
        ++m_pos;
        return true;
    }

    bool fail(const std::string& message, std::string* outError) const {
        if (outError) {
            std::size_t line = 1;
            std::size_t column = 1;
            const std::size_t stop = (m_pos < m_text.size()) ? m_pos : m_text.size();
            for (std::size_t i = 0; i < stop; ++i) {
                if (m_text[i] == '\n') {
                    ++line;
                    column = 1;
                } else {
                    ++column;
                }
            }
            *outError = message + " at line " + std::to_string(line) +
                        ", column " + std::to_string(column) +
                        " (byte offset " + std::to_string(m_pos) + ").";
        }
        return false;
    }

    std::string m_text;
    std::size_t m_pos{0};
};

} // namespace irrcry::engine::detail
