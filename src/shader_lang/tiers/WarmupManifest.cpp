#include "shader_lang/tiers/WarmupManifest.h"
#include <algorithm>
#include <charconv>
#include <sstream>
#include <system_error>

namespace irrcry::shader::tiers {
namespace { bool safePath(std::string_view p){return !p.empty()&&p.find('\n')==p.npos&&p.find('\r')==p.npos&&p.find('\t')==p.npos;} }
bool WarmupManifest::add(WarmupEntry e,std::string* error){if(!safePath(e.assetPath)||e.variantHash==0){if(error)*error="warmup entry requires a safe asset path and non-zero variant hash";return false;}auto it=std::find_if(entries_.begin(),entries_.end(),[&](const auto&x){return x.assetPath==e.assetPath&&x.tier==e.tier;});if(it!=entries_.end()){it->variantHash=e.variantHash;return true;}entries_.push_back(std::move(e));return true;}
std::string WarmupManifest::serialize() const {auto copy=entries_;std::sort(copy.begin(),copy.end(),[](const auto&a,const auto&b){if(a.assetPath!=b.assetPath)return a.assetPath<b.assetPath;return a.tier<b.tier;});std::ostringstream s;s<<"IRRCRY_SHADER_WARMUP\t1\n";for(const auto&e:copy)s<<e.assetPath<<'\t'<<static_cast<unsigned>(e.tier)<<'\t'<<e.variantHash<<'\n';return s.str();}
bool WarmupManifest::parse(std::string_view data,std::string* error){std::istringstream in{std::string(data)};std::string line;if(!std::getline(in,line)||line!="IRRCRY_SHADER_WARMUP\t1"){if(error)*error="unsupported shader warmup manifest header";return false;}std::vector<WarmupEntry> parsed;while(std::getline(in,line)){if(line.empty())continue;const auto a=line.find('\t'),b=a==std::string::npos?a:line.find('\t',a+1);if(a==std::string::npos||b==std::string::npos){if(error)*error="malformed warmup manifest row";return false;}unsigned tier{};std::uint64_t hash{};auto t=std::string_view(line).substr(a+1,b-a-1),h=std::string_view(line).substr(b+1);auto tr=std::from_chars(t.data(),t.data()+t.size(),tier);auto hr=std::from_chars(h.data(),h.data()+h.size(),hash);if(tr.ec!=std::errc{}||tr.ptr!=t.data()+t.size()||hr.ec!=std::errc{}||hr.ptr!=h.data()+h.size()||tier>2||hash==0){if(error)*error="invalid warmup manifest value";return false;}WarmupEntry e{line.substr(0,a),static_cast<Tier>(tier),hash};if(!safePath(e.assetPath)){if(error)*error="invalid shader asset path";return false;}parsed.push_back(std::move(e));}entries_.clear();for(auto&e:parsed){if(!add(std::move(e),error))return false;}return true;}
std::vector<WarmupEntry> WarmupManifest::forAsset(std::string_view p) const {std::vector<WarmupEntry> out;for(const auto&e:entries_)if(e.assetPath==p)out.push_back(e);return out;}
}
