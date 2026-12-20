#pragma once

#include "core/CVarSystem.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace irrcry::runtime {

struct ConsoleResult final { bool success{false}; std::string output; };

/** Small command console; command callbacks receive already-tokenized arguments. */
class RuntimeConsole final {
public:
    using Command = std::function<ConsoleResult(const std::vector<std::string>&)>;
    bool registerCommand(std::string name, Command command, std::string help = {});
    bool unregisterCommand(const std::string& name);
    [[nodiscard]] ConsoleResult execute(const std::string& line) const;
    [[nodiscard]] std::vector<std::string> commandNames() const;
    [[nodiscard]] std::string help(const std::string& name) const;
    static std::vector<std::string> tokenize(const std::string& line);
    /** Registers `cvars` and `cvar <name> [value]` commands against a CVar registry. */
    void bindCVars(core::CVarSystem& cvars);

private:
    struct Entry { Command callback; std::string helpText; };
    std::unordered_map<std::string,Entry> m_commands;
};

} // namespace irrcry::runtime
