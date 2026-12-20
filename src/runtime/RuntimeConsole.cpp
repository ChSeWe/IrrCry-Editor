#include "runtime/RuntimeConsole.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace irrcry::runtime {

bool RuntimeConsole::registerCommand(std::string name,Command command,std::string helpText) {
    if(name.empty()||!command)return false;
    return m_commands.emplace(std::move(name),Entry{std::move(command),std::move(helpText)}).second;
}
bool RuntimeConsole::unregisterCommand(const std::string& name){return m_commands.erase(name)>0;}

std::vector<std::string> RuntimeConsole::tokenize(const std::string& line) {
    std::vector<std::string> out;std::string current;char quote=0;bool escaped=false;bool active=false;
    for(char c:line){
        if(escaped){current.push_back(c);escaped=false;active=true;continue;}
        if(c=='\\'){escaped=true;active=true;continue;}
        if(quote){if(c==quote)quote=0;else current.push_back(c);active=true;continue;}
        if(c=='\''||c=='"'){quote=c;active=true;continue;}
        if(std::isspace(static_cast<unsigned char>(c))){if(active){out.push_back(std::move(current));current.clear();active=false;}continue;}
        current.push_back(c);active=true;
    }
    if(escaped)current.push_back('\\');
    if(active)out.push_back(std::move(current));
    return out;
}

ConsoleResult RuntimeConsole::execute(const std::string& line) const {
    const auto args=tokenize(line);if(args.empty())return {false,"Empty command"};
    const auto it=m_commands.find(args.front());if(it==m_commands.end())return {false,"Unknown command: "+args.front()};
    std::vector<std::string> parameters(args.begin()+1,args.end());
    try{return it->second.callback(parameters);}catch(const std::exception& e){return {false,std::string("Command exception: ")+e.what()};}catch(...){return {false,"Command exception"};}
}
std::vector<std::string> RuntimeConsole::commandNames() const {std::vector<std::string> out;out.reserve(m_commands.size());for(const auto& [name,e]:m_commands){(void)e;out.push_back(name);}std::sort(out.begin(),out.end());return out;}
std::string RuntimeConsole::help(const std::string& name) const {const auto it=m_commands.find(name);return it==m_commands.end()?std::string{}:it->second.helpText;}

void RuntimeConsole::bindCVars(core::CVarSystem& cvars) {
    (void)registerCommand("cvars", [&cvars](const std::vector<std::string>& args) {
        if (!args.empty()) return ConsoleResult{false, "Usage: cvars"};
        std::ostringstream out;
        for (const auto& entry : cvars.allCVars()) out << entry.name << " = " << cvars.formatValue(entry.name) << '\n';
        return ConsoleResult{true, out.str()};
    }, "List registered console variables");
    (void)registerCommand("cvar", [&cvars](const std::vector<std::string>& args) {
        if (args.empty() || args.size() > 2u) return ConsoleResult{false, "Usage: cvar <name> [value]"};
        if (args.size() == 1u) {
            if (!cvars.find(args[0])) return ConsoleResult{false, "Unknown CVar: " + args[0]};
            return ConsoleResult{true, args[0] + " = " + cvars.formatValue(args[0])};
        }
        if (!cvars.setFromString(args[0], args[1])) return ConsoleResult{false, "Invalid CVar or value: " + args[0]};
        return ConsoleResult{true, args[0] + " = " + cvars.formatValue(args[0])};
    }, "Read or update a console variable");
}

} // namespace irrcry::runtime
