#include "core/Script2DVM.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace irrcry::core {

namespace {

std::string trim(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

float toFloat(const std::string& s, float fallback = 0.0f) {
    try {
        return std::stof(trim(s));
    } catch (...) {
        return fallback;
    }
}

bool toBool(const std::string& s) {
    const std::string t = trim(s);
    return (t == "true" || t == "True" || t == "1");
}

std::string stripQuotes(const std::string& s) {
    const std::string t = trim(s);
    if (t.size() >= 2 && ((t.front() == '"' && t.back() == '"') || (t.front() == '\'' && t.back() == '\''))) {
        return t.substr(1, t.size() - 2);
    }
    return t;
}

std::vector<std::string> splitLines(const std::string& src) {
    std::vector<std::string> lines;
    std::istringstream iss(src);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

float evalSimpleExpr(
    const std::string& exprRaw,
    float dt,
    const std::unordered_map<std::string, float>& numVars,
    const ScriptExecutionHost& host
) {
    std::string expr = trim(exprRaw);
    if (expr.empty()) return 0.0f;

    auto resolveAtom = [&](const std::string& tokRaw) -> float {
        const std::string tok = trim(tokRaw);
        if (tok == "dt" || tok == "delta" || tok == "Time.deltaTime") return dt;
        if (tok == "position.x") return host.positionPx.x;
        if (tok == "position.y") return host.positionPx.y;
        if (tok == "rotation") return host.rotationDeg;
        if (tok == "velocity.x") return host.velocityPx.x;
        if (tok == "velocity.y") return host.velocityPx.y;
        if (tok == "on_floor" || tok == "is_on_floor()") return host.onFloor ? 1.0f : 0.0f;
        if (auto it = numVars.find(tok); it != numVars.end()) return it->second;
        return toFloat(tok, 0.0f);
    };

    // Split lowest-precedence operators (+ / -) first (right-to-left for left-associativity)
    for (std::size_t i = expr.size(); i > 1; --i) {
        const std::size_t idx = i - 1;
        if (expr[idx] == '+') {
            return evalSimpleExpr(expr.substr(0, idx), dt, numVars, host) +
                   evalSimpleExpr(expr.substr(idx + 1), dt, numVars, host);
        }
        if (expr[idx] == '-' && expr[idx - 1] != '*' && expr[idx - 1] != '/' && expr[idx - 1] != '+' && expr[idx - 1] != '-') {
            return evalSimpleExpr(expr.substr(0, idx), dt, numVars, host) -
                   evalSimpleExpr(expr.substr(idx + 1), dt, numVars, host);
        }
    }
    // Split higher-precedence operators (* / /)
    for (std::size_t i = expr.size(); i > 1; --i) {
        const std::size_t idx = i - 1;
        if (expr[idx] == '*') {
            return evalSimpleExpr(expr.substr(0, idx), dt, numVars, host) *
                   evalSimpleExpr(expr.substr(idx + 1), dt, numVars, host);
        }
        if (expr[idx] == '/') {
            const float denom = evalSimpleExpr(expr.substr(idx + 1), dt, numVars, host);
            return (std::abs(denom) > 1e-5f)
                ? evalSimpleExpr(expr.substr(0, idx), dt, numVars, host) / denom
                : 0.0f;
        }
    }

    return resolveAtom(expr);
}

} // namespace

std::vector<ExportedScriptVar> Script2DVM::parseExports(const std::string& sourceCode) {
    std::vector<ExportedScriptVar> result;
    for (const std::string& rawLine : splitLines(sourceCode)) {
        const std::string line = trim(rawLine);
        if (!line.starts_with("@export")) continue;

        const std::size_t varPos = line.find("var ");
        if (varPos == std::string::npos) continue;
        std::string decl = trim(line.substr(varPos + 4));

        ExportedScriptVar ev;
        const std::size_t eqPos = decl.find('=');
        std::string lhs = (eqPos == std::string::npos) ? decl : trim(decl.substr(0, eqPos));
        const std::string rhs = (eqPos == std::string::npos) ? "" : trim(decl.substr(eqPos + 1));

        const std::size_t colonPos = lhs.find(':');
        if (colonPos != std::string::npos) {
            ev.name = trim(lhs.substr(0, colonPos));
            const std::string typeStr = trim(lhs.substr(colonPos + 1));
            if (typeStr == "int") ev.type = ScriptVarType::Int;
            else if (typeStr == "bool") ev.type = ScriptVarType::Bool;
            else if (typeStr == "String" || typeStr == "string") ev.type = ScriptVarType::String;
            else ev.type = ScriptVarType::Float;
        } else {
            ev.name = lhs;
            if (rhs == "true" || rhs == "false") ev.type = ScriptVarType::Bool;
            else if (!rhs.empty() && (rhs.front() == '"' || rhs.front() == '\'')) ev.type = ScriptVarType::String;
            else ev.type = ScriptVarType::Float;
        }

        if (ev.name.empty()) continue;

        ev.defaultValueStr = stripQuotes(rhs);
        ev.floatVal = toFloat(rhs, 0.0f);
        ev.intVal = static_cast<int>(ev.floatVal);
        ev.boolVal = toBool(rhs);
        ev.strVal = stripQuotes(rhs);
        result.push_back(std::move(ev));
    }
    return result;
}

bool Script2DVM::executeLifecycleFunction(
    const std::string& sourceCode,
    const std::string& funcName,
    float deltaSec,
    std::unordered_map<std::string, std::string>& runtimeOverrides,
    ScriptExecutionHost& host,
    std::string* outError
) {
    (void)outError;
    std::unordered_map<std::string, float> numVars;
    std::unordered_map<std::string, std::string> strVars;

    const auto lines = splitLines(sourceCode);
    for (const auto& ev : parseExports(sourceCode)) {
        std::string val = ev.defaultValueStr;
        if (auto it = runtimeOverrides.find(ev.name); it != runtimeOverrides.end()) {
            val = it->second;
        } else {
            runtimeOverrides[ev.name] = val;
        }
        numVars[ev.name] = (ev.type == ScriptVarType::Bool) ? (toBool(val) ? 1.0f : 0.0f) : toFloat(val, ev.floatVal);
        strVars[ev.name] = val;
    }

    // Collect plain `var foo = ...` declarations too
    for (const std::string& rawLine : lines) {
        const std::string line = trim(rawLine);
        if (line.starts_with("var ")) {
            std::string decl = trim(line.substr(4));
            const std::size_t eqPos = decl.find('=');
            if (eqPos != std::string::npos) {
                std::string lhs = trim(decl.substr(0, eqPos));
                if (const auto colon = lhs.find(':'); colon != std::string::npos) {
                    lhs = trim(lhs.substr(0, colon));
                }
                const std::string rhs = trim(decl.substr(eqPos + 1));
                if (!numVars.contains(lhs)) {
                    numVars[lhs] = toFloat(rhs, 0.0f);
                    strVars[lhs] = stripQuotes(rhs);
                }
            }
        }
    }

    bool insideTargetFunc = false;
    const std::string targetHeader = "func " + funcName + "(";

    for (const std::string& rawLine : lines) {
        const std::string t = trim(rawLine);
        if (t.empty() || t.starts_with('#') || t.starts_with("//")) continue;

        const bool indented = !rawLine.empty() && (rawLine[0] == ' ' || rawLine[0] == '\t');
        if (!indented) {
            insideTargetFunc = t.starts_with(targetHeader);
            continue;
        }
        if (!insideTargetFunc) continue;

        // Remove trailing ';' if C#-style syntax was used
        std::string stmt = t;
        if (!stmt.empty() && stmt.back() == ';') stmt.pop_back();
        stmt = trim(stmt);

        if (stmt.starts_with("move_and_slide(")) {
            host.positionPx = host.positionPx + (host.velocityPx * deltaSec);
            continue;
        }
        if (stmt.starts_with("play_anim(")) {
            const std::size_t a = stmt.find('(');
            const std::size_t b = stmt.rfind(')');
            if (a != std::string::npos && b > a && host.playAnim) {
                host.playAnim(stripQuotes(stmt.substr(a + 1, b - a - 1)));
            }
            continue;
        }
        if (stmt.starts_with("emit_signal(")) {
            const std::size_t a = stmt.find('(');
            const std::size_t b = stmt.rfind(')');
            if (a != std::string::npos && b > a && host.emitSignal) {
                const std::string args = stmt.substr(a + 1, b - a - 1);
                const std::size_t comma = args.find(',');
                if (comma == std::string::npos) {
                    host.emitSignal(stripQuotes(args), "");
                } else {
                    host.emitSignal(stripQuotes(args.substr(0, comma)), stripQuotes(args.substr(comma + 1)));
                }
            }
            continue;
        }
        if (stmt.starts_with("print(")) {
            const std::size_t a = stmt.find('(');
            const std::size_t b = stmt.rfind(')');
            if (a != std::string::npos && b > a && host.logPrint) {
                host.logPrint(stripQuotes(stmt.substr(a + 1, b - a - 1)));
            }
            continue;
        }

        // Assignments: +=, -=, =
        auto applyAssign = [&](const std::string& target, const std::string& op, const std::string& rhs) {
            const float val = evalSimpleExpr(rhs, deltaSec, numVars, host);
            float cur = 0.0f;
            if (target == "position.x") cur = host.positionPx.x;
            else if (target == "position.y") cur = host.positionPx.y;
            else if (target == "rotation") cur = host.rotationDeg;
            else if (target == "velocity.x") cur = host.velocityPx.x;
            else if (target == "velocity.y") cur = host.velocityPx.y;
            else cur = numVars[target];

            float next = val;
            if (op == "+=") next = cur + val;
            else if (op == "-=") next = cur - val;

            if (target == "position.x") host.positionPx.x = next;
            else if (target == "position.y") host.positionPx.y = next;
            else if (target == "rotation") host.rotationDeg = next;
            else if (target == "velocity.x") host.velocityPx.x = next;
            else if (target == "velocity.y") host.velocityPx.y = next;
            else numVars[target] = next;
        };

        if (const auto posPlus = stmt.find("+="); posPlus != std::string::npos) {
            applyAssign(trim(stmt.substr(0, posPlus)), "+=", trim(stmt.substr(posPlus + 2)));
        } else if (const auto posMinus = stmt.find("-="); posMinus != std::string::npos) {
            applyAssign(trim(stmt.substr(0, posMinus)), "-=", trim(stmt.substr(posMinus + 2)));
        } else if (const auto posEq = stmt.find('='); posEq != std::string::npos) {
            applyAssign(trim(stmt.substr(0, posEq)), "=", trim(stmt.substr(posEq + 1)));
        }
    }

    return true;
}

} // namespace irrcry::core
