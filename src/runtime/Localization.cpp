#include "runtime/Localization.h"

#include <fstream>

namespace irrcry::runtime {

void Localization::setFallbackLocale(std::string locale) { if (!locale.empty()) m_fallbackLocale = std::move(locale); }
bool Localization::setLocale(std::string locale) { if (locale.empty()) return false; m_locale = std::move(locale); return true; }
void Localization::add(std::string locale,std::string key,std::string value) { if(!locale.empty()&&!key.empty())m_tables[std::move(locale)].insert_or_assign(std::move(key),std::move(value)); }

bool Localization::loadKeyValueFile(const std::string& locale,const std::string& path,std::string* error) {
    std::ifstream file(path,std::ios::binary);if(!file){if(error)*error="Cannot open localization file";return false;}
    std::string line;std::size_t lineNo=0;
    while(std::getline(file,line)){
        ++lineNo;if(!line.empty()&&line.back()=='\r')line.pop_back();
        if(line.empty()||line[0]=='#'||line[0]==';')continue;
        const auto sep=line.find('=');if(sep==std::string::npos||sep==0){if(error)*error="Invalid localization line "+std::to_string(lineNo);return false;}
        add(locale,line.substr(0,sep),line.substr(sep+1));
    }
    if (error) error->clear();
    return true;
}

std::string Localization::text(const std::string& key) const {
    if(const auto t=m_tables.find(m_locale);t!=m_tables.end())if(const auto v=t->second.find(key);v!=t->second.end())return v->second;
    if(const auto t=m_tables.find(m_fallbackLocale);t!=m_tables.end())if(const auto v=t->second.find(key);v!=t->second.end())return v->second;
    return key;
}

std::string Localization::format(const std::string& key,const std::unordered_map<std::string,std::string>& args) const {
    std::string result=text(key);
    for(const auto& [name,value]:args){const std::string token="{"+name+"}";std::size_t pos=0;while((pos=result.find(token,pos))!=std::string::npos){result.replace(pos,token.size(),value);pos+=value.size();}}
    return result;
}

std::size_t Localization::entryCount(const std::string& locale) const {const auto it=m_tables.find(locale);return it==m_tables.end()?0u:it->second.size();}

} // namespace irrcry::runtime
