#include "core/Utf8Path.h"
#include "shader_lang/tiers/ShaderWarmupService.h"
#include <charconv>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>

namespace irrcry::shader::tiers {
namespace {
constexpr const char* IndexHeader="IRRCRY_SHADER_WARMUP_CACHE";
constexpr std::uint16_t IndexVersion=1;
// First line of a blob: exact byte lengths of the raw vertex/fragment GLSL that follow.
constexpr std::string_view BlobHeader{"#IRRCRY_WARMUP "};

std::string toHex(std::uint64_t v) noexcept {
    char buf[17];
    auto [ptr,ec]=std::to_chars(buf,buf+sizeof(buf),v,16);
    if(ec!=std::errc{})return {};
    return std::string(buf,ptr);
}
std::optional<std::uint64_t> parseHex(std::string_view s) noexcept {
    std::uint64_t v{};
    if(s.empty())return std::nullopt;
    auto [ptr,ec]=std::from_chars(s.data(),s.data()+s.size(),v,16);
    if(ec!=std::errc{}||ptr!=s.data()+s.size())return std::nullopt;
    return v;
}
std::optional<std::uint64_t> parseDec(std::string_view s) noexcept {
    std::uint64_t v{};
    if(s.empty())return std::nullopt;
    auto [ptr,ec]=std::from_chars(s.data(),s.data()+s.size(),v);
    if(ec!=std::errc{}||ptr!=s.data()+s.size())return std::nullopt;
    return v;
}
std::string sanitizeKeyPart(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for(char c:s)out.push_back((c=='\t'||c=='\n'||c=='\r')?' ':c);
    return out;
}
bool writeAtomicText(const std::filesystem::path& destination,std::string_view contents,std::string* error) {
    try {
        std::filesystem::create_directories(destination.parent_path());
        auto tmp=destination;tmp+=".tmp";
        {std::ofstream f(tmp,std::ios::binary|std::ios::trunc);
         if(!f)throw std::runtime_error("cannot create temporary warmup cache file: "+core::pathToUtf8(tmp));
         f.write(contents.data(),static_cast<std::streamsize>(contents.size()));
         f.flush();
         if(!f)throw std::runtime_error("warmup cache write failed: "+core::pathToUtf8(tmp));}
        std::error_code ec;
        std::filesystem::rename(tmp,destination,ec);
        if(ec)throw std::runtime_error("warmup cache rename failed: "+ec.message());
        return true;
    } catch(const std::exception& e) { if(error)*error=e.what(); return false; }
}
std::optional<std::string> readTextFile(const std::filesystem::path& p) {
    std::ifstream f(p,std::ios::binary);
    if(!f)return std::nullopt;
    return std::string{std::istreambuf_iterator<char>(f),{}};
}
const char* targetName(shader::Target target) noexcept {
    switch(target){case shader::Target::LegacyGL21:return "GL21";case shader::Target::KeplerGL33:return "GL33";}
    return "GL33";
}
} // namespace

std::string DriverFingerprint::key() const {
    return sanitizeKeyPart(renderer)+" / "+sanitizeKeyPart(version);
}

ShaderWarmupService::ShaderWarmupService(TierVariantCompiler compiler,std::filesystem::path cacheDirectory)
    :compiler_(compiler),cacheDirectory_(std::move(cacheDirectory)) {}

std::uint64_t ShaderWarmupService::hashSource(std::string_view source) noexcept {
    std::uint64_t h=1469598103934665603ull;
    for(unsigned char c:source){h^=c;h*=1099511628211ull;}
    return h;
}

void ShaderWarmupService::readIndex(shader::Target target,const DriverFingerprint& driver) {
    index_.clear();indexLoaded_=true;
    const auto indexPath=cacheDirectory_/"shader_warmup.index";
    const auto text=readTextFile(indexPath);
    if(!text)return; // cold cache
    std::istringstream in{*text};
    std::string line;
    if(!std::getline(in,line))return;
    const auto expected=std::string(IndexHeader)+"\t"+std::to_string(IndexVersion)+"\t"+targetName(target)+"\t"+driver.key();
    if(line!=expected){return;} // different target/driver generation: rebuild from scratch
    while(std::getline(in,line)) {
        if(line.empty())continue;
        // assetPath \t tier \t sourceHash \t variantHash \t blobName
        const auto a=line.find('\t');
        if(a==std::string::npos)continue;
        const auto b=line.find('\t',a+1);
        const auto c=b==std::string::npos?b:line.find('\t',b+1);
        const auto d=c==std::string::npos?c:line.find('\t',c+1);
        if(b==std::string::npos||c==std::string::npos||d==std::string::npos)continue;
        const auto tier=parseDec(std::string_view(line).substr(a+1,b-a-1));
        const auto sourceHash=parseHex(std::string_view(line).substr(b+1,c-b-1));
        const auto variantHash=parseHex(std::string_view(line).substr(c+1,d-c-1));
        if(!tier||*tier>2||!sourceHash||!variantHash)continue;
        const auto blobName=line.substr(d+1);
        if(blobName.empty()||!std::filesystem::exists(cacheDirectory_/blobName))continue; // torn cache: recompile
        index_[{line.substr(0,a),static_cast<Tier>(*tier)}]={static_cast<Tier>(*tier),*sourceHash,*variantHash,blobName};
    }
    return;
}

void ShaderWarmupService::writeIndex(shader::Target target,const DriverFingerprint& driver,std::string* error) const {
    std::ostringstream out;
    out<<IndexHeader<<'\t'<<IndexVersion<<'\t'<<targetName(target)<<'\t'<<driver.key()<<'\n';
    for(const auto& [key,entry]:index_)
        out<<key.first<<'\t'<<static_cast<unsigned>(entry.tier)<<'\t'<<toHex(entry.sourceHash)
           <<'\t'<<toHex(entry.variantHash)<<'\t'<<entry.blobName<<'\n';
    (void)writeAtomicText(cacheDirectory_/"shader_warmup.index",out.str(),error);
}

bool ShaderWarmupService::readBlob(const std::string& blobName,std::string& vertexSource,
                                   std::string& fragmentSource) const {
    const auto text=readTextFile(cacheDirectory_/blobName);
    if(!text)return false;
    const auto headerEnd=text->find('\n');
    if(headerEnd==std::string::npos)return false;
    const auto header=std::string_view(*text).substr(0,headerEnd);
    if(!header.starts_with(BlobHeader))return false;
    const auto sep=header.find(' ',BlobHeader.size());
    if(sep==std::string_view::npos)return false;
    const auto vertexLen=parseDec(header.substr(BlobHeader.size(),sep-BlobHeader.size()));
    const auto fragmentLen=parseDec(header.substr(sep+1));
    if(!vertexLen||!fragmentLen)return false;
    const std::size_t body=text->size()-headerEnd-1;
    if(body!=*vertexLen+*fragmentLen)return false;
    vertexSource=text->substr(headerEnd+1,*vertexLen);
    fragmentSource=text->substr(headerEnd+1+*vertexLen,*fragmentLen);
    return true;
}

void ShaderWarmupService::writeBlob(const std::string& blobName,const std::string& vertexSource,
                                     const std::string& fragmentSource,std::string* error) const {
    std::string contents{BlobHeader};
    contents+=std::to_string(vertexSource.size())+" "+std::to_string(fragmentSource.size())+"\n";
    contents+=vertexSource;
    contents+=fragmentSource;
    (void)writeAtomicText(cacheDirectory_/blobName,contents,error);
}

void ShaderWarmupService::warmupEntry(const std::string& assetPath,Tier tier,
                                      const std::string& source,shader::Target target,WarmupStats& stats,
                                      bool& indexDirty) {
    const auto sourceHash=hashSource(source);
    const CacheKey key{assetPath,tier};
    const auto cached=index_.find(key);
    // The source hash identifies the compiled input; a manifest variant hash may be stale
    // after an asset edit and must not block reuse of an otherwise warm cache entry.
    // A tier-compiler codegen change requires bumping IndexVersion to invalidate caches.
    if(cached!=index_.end()&&cached->second.sourceHash==sourceHash) {
        CachedVariant warm{tier,sourceHash,cached->second.variantHash,{},{}};
        if(readBlob(cached->second.blobName,warm.vertexSource,warm.fragmentSource)) {
            cache_[key]=std::move(warm);
            ++stats.reused;
            return;
        }
    }
    // Staged variants were compiled by warmupAll during manifest construction; reusing
    // them avoids a second compilation of every tier on a cold cache.
    Variant compiled;
    const auto staged=staged_.find(key);
    if(staged!=staged_.end())compiled=staged->second;
    else compiled=compiler_.compile(source,target,tier);
    if(!compiled.shader.success) {
        ++stats.failed;
        if(stats.firstError.empty())stats.firstError=assetPath+": "+compiled.shader.diagnostic.message;
        return;
    }
    const auto blobName=toHex(compiled.hash)+".warmup";
    std::string writeError;
    writeBlob(blobName,compiled.shader.vertexSource,compiled.shader.fragmentSource,&writeError);
    if(!writeError.empty()) {
        ++stats.failed;
        if(stats.firstError.empty())stats.firstError=assetPath+": "+writeError;
        return;
    }
    cache_[key]={tier,sourceHash,compiled.hash,compiled.shader.vertexSource,compiled.shader.fragmentSource};
    index_[key]={tier,sourceHash,compiled.hash,blobName};
    indexDirty=true;
    ++stats.compiled;
}

WarmupStats ShaderWarmupService::warmup(const WarmupManifest& manifest,shader::Target target,
                                       const DriverFingerprint& driver,const ShaderSourceLoader& loader,
                                       std::string* error) {
    WarmupStats stats;
    if(!loader) { if(error)*error="warmup requires a shader source loader"; return stats; }
    if(cacheDirectory_.empty()) { if(error)*error="warmup cache directory must not be empty"; return stats; }
    readIndex(target,driver);
    cache_.clear();
    bool indexDirty=false;
    stats.entries=manifest.entries().size();
    for(const auto& entry:manifest.entries()) {
        std::string loadError;
        const auto source=loader(entry.assetPath,loadError);
        if(!source) {
            ++stats.failed;
            if(stats.firstError.empty())stats.firstError=entry.assetPath+": "+(loadError.empty()?"source unavailable":loadError);
            continue;
        }
        warmupEntry(entry.assetPath,entry.tier,*source,target,stats,indexDirty);
    }
    if(indexDirty) {
        std::string writeError;
        writeIndex(target,driver,&writeError);
        if(!writeError.empty()&&error&&error->empty())*error=writeError;
    }
    return stats;
}

WarmupStats ShaderWarmupService::warmupAll(const std::vector<std::string>& assetPaths,shader::Target target,
                                          const DriverFingerprint& driver,const ShaderSourceLoader& loader,
                                          WarmupManifest* manifestOut,std::string* error) {
    WarmupManifest manifest;
    staged_.clear();
    std::size_t unavailableAssets=0;
    std::string firstLoadError;
    // First pass: compile every tier of every asset once, registering deterministic
    // manifest entries and staging the results so the warmup walk stays single-compile.
    // Sources that cannot be loaded never reach the manifest walk; count them here so
    // callers still see the failure.
    for(const auto& assetPath:assetPaths) {
        std::string loadError;
        const auto source=loader?loader(assetPath,loadError):std::optional<std::string>{};
        if(!source) {
            ++unavailableAssets;
            if(firstLoadError.empty())firstLoadError=assetPath+": "+(loadError.empty()?"source unavailable":loadError);
            continue;
        }
        for(const auto tier:{Tier::Low,Tier::Mid,Tier::High}) {
            Variant compiled=compiler_.compile(*source,target,tier);
            if(compiled.shader.success) {
                (void)manifest.add({assetPath,tier,compiled.hash});
                staged_[{assetPath,tier}]=std::move(compiled);
            }
        }
    }
    if(manifestOut)*manifestOut=manifest;
    auto stats=warmup(manifest,target,driver,loader,error);
    stats.failed+=unavailableAssets;
    if(stats.firstError.empty())stats.firstError=firstLoadError;
    staged_.clear();
    return stats;
}

std::optional<ShaderWarmupService::CachedVariant>
ShaderWarmupService::lookup(const std::string& assetPath,Tier tier) const {
    const auto it=cache_.find({assetPath,tier});
    if(it==cache_.end())return std::nullopt;
    return it->second;
}

} // namespace irrcry::shader::tiers
