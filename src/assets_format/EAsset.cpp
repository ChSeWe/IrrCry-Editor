#include "assets_format/EAsset.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>
#include <limits>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#  define NOMINMAX
#  include <windows.h>
#else
#  include <cerrno>
#  include <cstdio>
#  include <fcntl.h>
#  include <unistd.h>
#endif

#if defined(IRRCRY_HAVE_LZ4)
#  include <lz4.h>
#endif
#if defined(IRRCRY_HAVE_ZSTD)
#  include <zstd.h>
#endif

namespace irrcry::assetfmt { namespace {
constexpr std::size_t EAssetHeaderBytes=64, EAssetChunkHeaderBytes=24, EpakHeaderBytes=24, EpakEntryBytes=44;
constexpr std::uint64_t MaxFileBytes=1ull<<34;
void put16(std::ostream& o,std::uint16_t v){ char b[2]{char(v),char(v>>8)};o.write(b,2); }
void put32(std::ostream& o,std::uint32_t v){ char b[4]{char(v),char(v>>8),char(v>>16),char(v>>24)};o.write(b,4); }
void put64(std::ostream& o,std::uint64_t v){ char b[8];for(int i=0;i<8;++i)b[i]=char(v>>(i*8));o.write(b,8); }
bool get16(std::istream& i,std::uint16_t&v){unsigned char b[2];if(!i.read(reinterpret_cast<char*>(b),2))return false;v=std::uint16_t(b[0])|(std::uint16_t(b[1])<<8);return true;}
bool get32(std::istream& i,std::uint32_t&v){unsigned char b[4];if(!i.read(reinterpret_cast<char*>(b),4))return false;v=std::uint32_t(b[0])|(std::uint32_t(b[1])<<8)|(std::uint32_t(b[2])<<16)|(std::uint32_t(b[3])<<24);return true;}
bool get64(std::istream& i,std::uint64_t&v){unsigned char b[8];if(!i.read(reinterpret_cast<char*>(b),8))return false;v=0;for(int n=0;n<8;++n)v|=std::uint64_t(b[n])<<(n*8);return true;}
void writeGuid(std::ostream&o,const Guid&g){o.write(reinterpret_cast<const char*>(g.bytes.data()),16);}
bool readGuid(std::istream&i,Guid&g){return bool(i.read(reinterpret_cast<char*>(g.bytes.data()),16));}
void syncFile(const std::filesystem::path&p){
#ifdef _WIN32
    HANDLE h=CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h!=INVALID_HANDLE_VALUE){FlushFileBuffers(h);CloseHandle(h);}
#else
    int fd=::open(p.c_str(),O_RDONLY);if(fd>=0){(void)::fsync(fd);::close(fd);}
#endif
}
void atomicReplace(const std::filesystem::path&tmp,const std::filesystem::path&dst){
#ifdef _WIN32
    if(!MoveFileExW(tmp.c_str(),dst.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("atomic replacement failed (Win32 "+std::to_string(GetLastError())+")");
#else
    std::error_code ec;std::filesystem::rename(tmp,dst,ec);if(ec)throw std::runtime_error("atomic replacement failed: "+ec.message());
#endif
}
void writeBytes(std::ostream&o,std::span<const std::byte>b){if(!b.empty())o.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));}
std::vector<std::byte> dependencyBytes(const std::vector<Guid>&deps){std::vector<std::byte>b;b.reserve(deps.size()*16);for(const auto&g:deps)for(auto x:g.bytes)b.push_back(std::byte{x});return b;}
std::string normalizePath(std::string_view p){std::string s(p);std::replace(s.begin(),s.end(),'\\','/');while(s.starts_with("./"))s.erase(0,2);for(char&c:s)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));return s;}
void appendU64(std::vector<std::byte>& out, std::uint64_t value) {
    for (unsigned i=0;i<8;++i) out.push_back(static_cast<std::byte>((value>>(i*8))&0xffu));
}
std::uint64_t readU64(std::span<const std::byte> in) {
    if(in.size()<8) throw std::runtime_error("compressed chunk is missing its uncompressed-size prefix");
    std::uint64_t value=0; for(unsigned i=0;i<8;++i) value |= std::uint64_t(std::to_integer<std::uint8_t>(in[i]))<<(i*8); return value;
}
std::vector<std::byte> encodeChunk(const Chunk& chunk) {
    if(chunk.compression==Compression::None) return chunk.bytes;
    std::vector<std::byte> out; appendU64(out,chunk.bytes.size());
#if defined(IRRCRY_HAVE_LZ4)
    if(chunk.compression==Compression::LZ4) {
        if(chunk.bytes.size()>static_cast<std::size_t>(std::numeric_limits<int>::max())) throw std::runtime_error("LZ4 chunk exceeds its 2 GiB API limit");
        const int bound=LZ4_compressBound(static_cast<int>(chunk.bytes.size()));
        std::vector<char> encoded(static_cast<std::size_t>(bound));
        const int n=LZ4_compress_default(reinterpret_cast<const char*>(chunk.bytes.data()),encoded.data(),static_cast<int>(chunk.bytes.size()),bound);
        if(n<=0) throw std::runtime_error("LZ4 compression failed");
        const auto* begin=reinterpret_cast<const std::byte*>(encoded.data()); out.insert(out.end(),begin,begin+n); return out;
    }
#endif
#if defined(IRRCRY_HAVE_ZSTD)
    if(chunk.compression==Compression::Zstd) {
        std::vector<std::byte> encoded(ZSTD_compressBound(chunk.bytes.size()));
        const auto n=ZSTD_compress(encoded.data(),encoded.size(),chunk.bytes.data(),chunk.bytes.size(),3);
        if(ZSTD_isError(n)) throw std::runtime_error(std::string("Zstd compression failed: ")+ZSTD_getErrorName(n));
        encoded.resize(n); out.insert(out.end(),encoded.begin(),encoded.end()); return out;
    }
#endif
    throw std::runtime_error("requested LZ4/Zstd codec is not available in this build");
}
std::vector<std::byte> decodeChunk(Compression codec, std::span<const std::byte> stored) {
    if(codec==Compression::None) return {stored.begin(),stored.end()};
    const auto rawSize=readU64(stored); if(rawSize>MaxFileBytes || rawSize>std::numeric_limits<std::size_t>::max()) throw std::runtime_error("compressed chunk expands beyond the supported size limit");
    const auto compressed=stored.subspan(8);
#if defined(IRRCRY_HAVE_LZ4)
    // The LZ4 block format cannot expand beyond ~255x the stored size; reject a
    // corrupted size prefix before it drives a multi-GiB allocation.
    if(codec==Compression::LZ4 && rawSize>static_cast<std::uint64_t>(compressed.size())*255ull+16ull)
        throw std::runtime_error("LZ4 chunk expands beyond the block-format ratio");
#endif
#if defined(IRRCRY_HAVE_ZSTD)
    if(codec==Compression::Zstd) {
        // Single-shot Zstd frames declare their content size; a mismatching prefix
        // is corruption and must not reach the allocation.
        const auto declared=ZSTD_getFrameContentSize(compressed.data(),compressed.size());
        if(declared==ZSTD_CONTENTSIZE_ERROR) throw std::runtime_error("chunk is not a Zstd frame");
        if(declared!=ZSTD_CONTENTSIZE_UNKNOWN && declared!=rawSize)
            throw std::runtime_error("Zstd frame content size does not match the chunk size prefix");
    }
#endif
    std::vector<std::byte> out(static_cast<std::size_t>(rawSize));
#if defined(IRRCRY_HAVE_LZ4)
    if(codec==Compression::LZ4) {
        if(rawSize>static_cast<std::uint64_t>(std::numeric_limits<int>::max()) || compressed.size()>static_cast<std::size_t>(std::numeric_limits<int>::max())) throw std::runtime_error("LZ4 chunk exceeds its 2 GiB API limit");
        const int n=LZ4_decompress_safe(reinterpret_cast<const char*>(compressed.data()),reinterpret_cast<char*>(out.data()),static_cast<int>(compressed.size()),static_cast<int>(rawSize));
        if(n<0 || static_cast<std::uint64_t>(n)!=rawSize) {
            throw std::runtime_error("LZ4 decompression failed or size prefix is invalid");
        }
        return out;
    }
#endif
#if defined(IRRCRY_HAVE_ZSTD)
    if(codec==Compression::Zstd) {
        const auto n=ZSTD_decompress(out.data(),out.size(),compressed.data(),compressed.size());
        if(ZSTD_isError(n) || n!=rawSize) {
            throw std::runtime_error("Zstd decompression failed or size prefix is invalid");
        }
        return out;
    }
#endif
    throw std::runtime_error("asset uses an unavailable LZ4/Zstd codec");
}
}

Guid& Guid::operator=(std::string_view text) noexcept {
    bytes.fill(0);
    std::array<std::uint8_t,16> parsed{};std::size_t n=0;int high=-1;
    for(char c:text){if(c=='-'||c=='{'||c=='}')continue;int v=(c>='0'&&c<='9')?c-'0':(c>='a'&&c<='f')?c-'a'+10:(c>='A'&&c<='F')?c-'A'+10:-1;if(v<0){n=99;break;}if(high<0)high=v;else{if(n>=16){n=99;break;}parsed[n++]=static_cast<std::uint8_t>((high<<4)|v);high=-1;}}
    if(n==16&&high<0){bytes=parsed;return *this;}
    // Stable name-derived GUID fallback for asset import tools; explicit UUIDs remain preferred.
    std::uint64_t a=14695981039346656037ull,b=1099511628211ull^0x9e3779b97f4a7c15ull;
    for (const char rawByte : text) {
        const auto byte = static_cast<unsigned char>(rawByte);
        a ^= byte;
        a *= 1099511628211ull;
        b ^= (static_cast<std::uint64_t>(byte) + 0x9d);
        b *= 0x100000001b3ull;
    }
    for (std::size_t i = 0; i < 8; ++i) {
        const auto shift = static_cast<unsigned>(i * 8);
        bytes[i] = static_cast<std::uint8_t>(a >> shift);
        bytes[8 + i] = static_cast<std::uint8_t>(b >> shift);
    }
    bytes[6]=std::uint8_t((bytes[6]&0x0f)|0x50);bytes[8]=std::uint8_t((bytes[8]&0x3f)|0x80);return *this;
}
Guid Guid::fromBytes(std::span<const std::uint8_t,16> v) noexcept {Guid g;std::copy(v.begin(),v.end(),g.bytes.begin());return g;}
bool Guid::parseUuid(std::string_view text, Guid& output) noexcept {
    std::array<std::uint8_t,16> parsed{};
    std::size_t n=0; int high=-1;
    for (char c : text) {
        if (c=='-' || c=='{' || c=='}') continue;
        int v=(c>='0'&&c<='9')?c-'0':(c>='a'&&c<='f')?c-'a'+10:(c>='A'&&c<='F')?c-'A'+10:-1;
        if (v<0) return false;
        if (high<0) high=v;
        else { if(n>=parsed.size()) return false; parsed[n++]=static_cast<std::uint8_t>((high<<4)|v); high=-1; }
    }
    if(n!=16 || high>=0) return false;
    output=fromBytes(parsed);
    return !output.isZero();
}
std::string Guid::toString() const {static constexpr char h[]="0123456789abcdef";std::string s;s.reserve(36);for(std::size_t i=0;i<16;++i){if(i==4||i==6||i==8||i==10)s.push_back('-');s.push_back(h[bytes[i]>>4]);s.push_back(h[bytes[i]&15]);}return s;}
bool Guid::isZero() const noexcept {return std::all_of(bytes.begin(),bytes.end(),[](auto b){return b==0;});}

std::uint32_t crc32(std::span<const std::byte>d) noexcept {std::uint32_t c=0xffffffffu;for(auto b:d){c^=std::to_integer<std::uint8_t>(b);for(int k=0;k<8;++k)c=(c>>1)^((0u-(c&1u))&0xedb88320u);}return ~c;}
std::uint64_t hash64(std::span<const std::byte>d) noexcept {std::uint64_t h=14695981039346656037ull;for(auto b:d){h^=std::to_integer<std::uint8_t>(b);h*=1099511628211ull;}return h;}
std::uint64_t hashPath64(std::string_view text) noexcept {
    std::uint64_t hash = 14695981039346656037ull;
    for (const char rawByte : text) {
        auto byte = static_cast<unsigned char>(rawByte);
        if (byte == static_cast<unsigned char>('\\')) byte = static_cast<unsigned char>('/');
        byte = static_cast<unsigned char>(std::tolower(byte));
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return hash;
}

bool supportsCompression(Compression codec) noexcept {
    if (codec==Compression::None) return true;
#if defined(IRRCRY_HAVE_LZ4)
    if (codec==Compression::LZ4) return true;
#endif
#if defined(IRRCRY_HAVE_ZSTD)
    if (codec==Compression::Zstd) return true;
#endif
    return false;
}

bool writeEAsset(const std::filesystem::path&p,const Asset&asset,std::string*error){
 try{
  if(asset.version!=1)throw std::runtime_error("unsupported EAsset write version");
  if(asset.guid.isZero())throw std::runtime_error("asset GUID must not be zero");
  if ((asset.headerFlags & static_cast<std::uint16_t>(~(Compressed|HasDependencies|Streaming))) != 0)
      throw std::runtime_error("unknown EAsset header flag bits");
  std::vector<Chunk> chunks=asset.chunks;
  if(asset.dependencies.empty() && std::any_of(chunks.begin(),chunks.end(),[](const Chunk&c){return c.id==ChunkDeps;}))
      throw std::runtime_error("DEPS chunk must be supplied through Asset::dependencies");
  if(!asset.dependencies.empty()){
    auto it=std::find_if(chunks.begin(),chunks.end(),[](const Chunk&c){return c.id==ChunkDeps;});
    if(it!=chunks.end())throw std::runtime_error("DEPS chunk is generated from Asset::dependencies; do not provide both");
    for (const auto& dependency : asset.dependencies) if (dependency.isZero()) throw std::runtime_error("asset dependency GUID must not be zero");
    Chunk deps;deps.id=ChunkDeps;deps.alignment=16;deps.bytes=dependencyBytes(asset.dependencies);chunks.push_back(std::move(deps));
  }
  if(chunks.size()>100000)throw std::runtime_error("too many asset chunks");
  std::vector<std::vector<std::byte>> stored; stored.reserve(chunks.size());
  std::vector<std::uint64_t> offsets; offsets.reserve(chunks.size());
  std::vector<std::byte> aggregate; std::uint64_t unpacked=0,payload=0;
  std::uint64_t offset=EAssetHeaderBytes+chunks.size()*EAssetChunkHeaderBytes;
  bool anyCompressed=false;
  for(const auto&c:chunks){
    if(c.alignment==0||c.alignment>64||(c.alignment&(c.alignment-1))!=0)throw std::runtime_error("chunk alignment must be a power of two from 1 to 64");
    auto bytes=encodeChunk(c); const auto aligned=(offset+c.alignment-1)&~std::uint64_t(c.alignment-1); offset=aligned; offsets.push_back(offset);
    if(bytes.size()>MaxFileBytes-offset)throw std::runtime_error("asset size limit exceeded");
    offset+=bytes.size(); payload+=bytes.size(); unpacked+=c.bytes.size(); aggregate.insert(aggregate.end(),c.bytes.begin(),c.bytes.end());
    anyCompressed|=c.compression!=Compression::None; stored.push_back(std::move(bytes));
  }
  if(payload>MaxFileBytes||unpacked>MaxFileBytes)throw std::runtime_error("asset exceeds maximum supported size");
  auto tmp=p;tmp += ".tmp";if(!p.parent_path().empty())std::filesystem::create_directories(p.parent_path());std::ofstream f(tmp,std::ios::binary|std::ios::trunc);if(!f)throw std::runtime_error("cannot create asset output");
  f.write("EAST",4);put16(f,1);std::uint16_t flags=asset.headerFlags;
  flags=static_cast<std::uint16_t>(flags&~HasDependencies);
  if(!asset.dependencies.empty())flags|=HasDependencies;
  if(anyCompressed)flags|=Compressed;else flags=static_cast<std::uint16_t>(flags&~Compressed);put16(f,flags);put32(f,static_cast<std::uint32_t>(asset.type));writeGuid(f,asset.guid);put64(f,unpacked);put64(f,payload);put64(f,hash64(aggregate));put32(f,static_cast<std::uint32_t>(chunks.size()));put32(f,0);put32(f,0);
  for(std::size_t i=0;i<chunks.size();++i){const auto&c=chunks[i];put32(f,c.id);f.put(static_cast<char>(c.compression));f.put(static_cast<char>(c.alignment));put16(f,c.flags);put64(f,offsets[i]);put64(f,stored[i].size());}
  for(std::size_t i=0;i<chunks.size();++i){const auto here=static_cast<std::uint64_t>(f.tellp());if(here<offsets[i]){std::array<char,64>zero{};auto gap=offsets[i]-here;while(gap){auto n=static_cast<std::streamsize>(std::min<std::uint64_t>(gap,zero.size()));f.write(zero.data(),n);gap-=static_cast<std::uint64_t>(n);}}writeBytes(f,stored[i]);}
  f.flush();if(!f)throw std::runtime_error("asset write failed");f.close();syncFile(tmp);atomicReplace(tmp,p);return true;
 }catch(const std::exception&e){if(error)*error=e.what();return false;}}

bool readEAssetBytes(std::span<const std::byte> input,Asset&out,std::string*error){
 try{
  if(input.size()<EAssetHeaderBytes || input.size()>MaxFileBytes) throw std::runtime_error("invalid EAsset byte span size");
  std::string storage(reinterpret_cast<const char*>(input.data()),input.size());
  std::istringstream f(storage,std::ios::in|std::ios::binary);
  const auto fileSize=static_cast<std::uint64_t>(input.size());
  char magic[4]{};std::uint16_t ver{},flags{};std::uint32_t type{},count{},reservedA{},reservedB{};Guid guid;std::uint64_t unpacked{},payload{},expectedHash{};if(!f.read(magic,4)||std::string_view(magic,4)!="EAST"||!get16(f,ver)||!get16(f,flags)||!get32(f,type)||!readGuid(f,guid)||!get64(f,unpacked)||!get64(f,payload)||!get64(f,expectedHash)||!get32(f,count)||!get32(f,reservedA)||!get32(f,reservedB))throw std::runtime_error("invalid or truncated EAsset header");
  if(ver!=1||count>100000||guid.isZero()||reservedA!=0||reservedB!=0)throw std::runtime_error("unsupported or invalid EAsset header");
  if ((flags & static_cast<std::uint16_t>(~(Compressed|HasDependencies|Streaming))) != 0) throw std::runtime_error("unknown EAsset header flag bits");
  if ((type>static_cast<std::uint32_t>(AssetType::VegetationSet) && type!=static_cast<std::uint32_t>(AssetType::RawFile))) throw std::runtime_error("unknown EAsset assetType");
  if (unpacked>MaxFileBytes||payload>MaxFileBytes)
      throw std::runtime_error("EAsset size limit exceeded");
  if(EAssetHeaderBytes+std::uint64_t(count)*EAssetChunkHeaderBytes>fileSize)
      throw std::runtime_error("truncated EAsset chunk table");
  struct Entry{std::uint32_t id;Compression compression;std::uint8_t alignment;std::uint16_t flags;std::uint64_t off,size;};std::vector<Entry>entries;entries.reserve(count);
  for(std::uint32_t n=0;n<count;++n){Entry e{};std::uint8_t comp{};if(!get32(f,e.id)||!f.read(reinterpret_cast<char*>(&comp),1)||!f.read(reinterpret_cast<char*>(&e.alignment),1)||!get16(f,e.flags)||!get64(f,e.off)||!get64(f,e.size))throw std::runtime_error("truncated chunk table entry");if(comp>static_cast<std::uint8_t>(Compression::Zstd))throw std::runtime_error("unknown EAsset chunk compression codec");e.compression=static_cast<Compression>(comp);if(e.alignment==0||e.alignment>64||(e.alignment&(e.alignment-1))!=0||e.off<EAssetHeaderBytes+std::uint64_t(count)*EAssetChunkHeaderBytes||e.off>fileSize||e.size>fileSize-e.off||(e.off%e.alignment)!=0)throw std::runtime_error("invalid chunk offset, size or alignment");entries.push_back(e);}
  auto sorted=entries;std::sort(sorted.begin(),sorted.end(),[](const Entry&a,const Entry&b){return a.off<b.off;});std::uint64_t diskTotal=0,last=EAssetHeaderBytes+std::uint64_t(count)*EAssetChunkHeaderBytes;for(const auto&e:sorted){if(e.off<last)throw std::runtime_error("overlapping asset chunks");last=e.off+e.size;diskTotal+=e.size;}
  if(diskTotal!=payload)throw std::runtime_error("EAsset payloadSize does not match chunk table");
  Asset tmp;tmp.version=ver;tmp.headerFlags=flags;tmp.type=static_cast<AssetType>(type);tmp.guid=guid;std::vector<std::byte>aggregate;std::uint64_t decodedTotal=0;bool anyCompressed=false;
  for(const auto&e:entries){f.seekg(static_cast<std::streamoff>(e.off));std::vector<std::byte>stored(static_cast<std::size_t>(e.size));if(e.size&&!f.read(reinterpret_cast<char*>(stored.data()),static_cast<std::streamsize>(e.size)))throw std::runtime_error("truncated asset chunk data");Chunk c;c.id=e.id;c.compression=e.compression;c.alignment=e.alignment;c.flags=e.flags;c.bytes=decodeChunk(e.compression,stored);if(c.bytes.size()>MaxFileBytes-decodedTotal)throw std::runtime_error("decoded EAsset exceeds size limit");decodedTotal+=c.bytes.size();aggregate.insert(aggregate.end(),c.bytes.begin(),c.bytes.end());anyCompressed|=c.compression!=Compression::None;if(c.id==ChunkDeps){if(c.bytes.size()%16)throw std::runtime_error("invalid DEPS chunk length");for(std::size_t i=0;i<c.bytes.size();i+=16){std::array<std::uint8_t,16>b{};for(std::size_t j=0;j<16;++j)b[j]=std::to_integer<std::uint8_t>(c.bytes[i+j]);auto dependency=Guid::fromBytes(b);if(dependency.isZero())throw std::runtime_error("DEPS contains a zero GUID");if(std::find(tmp.dependencies.begin(),tmp.dependencies.end(),dependency)!=tmp.dependencies.end())throw std::runtime_error("DEPS contains duplicate GUIDs");tmp.dependencies.push_back(dependency);}
   /* The DEPS chunk is a projection of Asset::dependencies: keep the parsed
      GUIDs but do NOT retain the chunk itself, so a read->write roundtrip
      regenerates it instead of tripping the "do not provide both" guard. */
   continue;}
  tmp.chunks.push_back(std::move(c));}
  if(decodedTotal!=unpacked)throw std::runtime_error("EAsset uncompressedSize does not match decoded chunks");
  if(bool(flags&Compressed)!=anyCompressed)throw std::runtime_error("EAsset compressed flag does not match chunk table");
  if(hash64(aggregate)!=expectedHash)
      throw std::runtime_error("EAsset payload hash mismatch");
  if(bool(flags&HasDependencies)!=!tmp.dependencies.empty())
      throw std::runtime_error("EAsset dependency flag does not match DEPS chunk");
  out=std::move(tmp);
  return true;
 }catch(const std::exception&e){if(error)*error=e.what();return false;}}


bool readEAsset(const std::filesystem::path&p,Asset&out,std::string*error){
 try {
  std::ifstream f(p,std::ios::binary);
  if(!f) throw std::runtime_error("cannot open asset");
  f.seekg(0,std::ios::end); const auto end=f.tellg();
  if(end<static_cast<std::streamoff>(EAssetHeaderBytes) || static_cast<std::uint64_t>(end)>MaxFileBytes) throw std::runtime_error("invalid EAsset file size");
  std::vector<std::byte> bytes(static_cast<std::size_t>(end));
  f.seekg(0); if(!bytes.empty()) f.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
  if(!f) throw std::runtime_error("truncated EAsset file");
  return readEAssetBytes(bytes,out,error);
 } catch(const std::exception&e) { if(error)*error=e.what(); return false; }
}
const EpakEntry* Epak::find(const Guid&g)const noexcept{auto i=std::find_if(entries.begin(),entries.end(),[&](const EpakEntry&e){return e.guid==g;});return i==entries.end()?nullptr:&*i;}
const EpakEntry* Epak::findPath(std::string_view p)const noexcept{const auto h=hashPath64(normalizePath(p));auto i=std::find_if(entries.begin(),entries.end(),[&](const EpakEntry&e){return e.pathHash64==h;});return i==entries.end()?nullptr:&*i;}
bool Epak::read(const EpakEntry&e,std::vector<std::byte>&out,std::string*error)const{try{std::ifstream f(file,std::ios::binary);if(!f)throw std::runtime_error("cannot open EPAK");f.seekg(0,std::ios::end);auto end=f.tellg();if(e.offset>static_cast<std::uint64_t>(end)||e.size>static_cast<std::uint64_t>(end)-e.offset)throw std::runtime_error("EPAK entry outside file");f.seekg(static_cast<std::streamoff>(e.offset));std::vector<std::byte>tmp(static_cast<std::size_t>(e.size));if(e.size&&!f.read(reinterpret_cast<char*>(tmp.data()),static_cast<std::streamsize>(e.size)))throw std::runtime_error("truncated EPAK entry");out=std::move(tmp);return true;}catch(const std::exception&x){if(error)*error=x.what();return false;}}
bool writeEpak(const std::filesystem::path&p,std::span<const EpakSource>sources,std::string*error){try{if(sources.size()>1000000)throw std::runtime_error("too many EPAK entries");std::vector<EpakEntry>entries;entries.reserve(sources.size());auto tmp=p;tmp += ".tmp";if(!p.parent_path().empty())std::filesystem::create_directories(p.parent_path());std::ofstream f(tmp,std::ios::binary|std::ios::trunc);if(!f)throw std::runtime_error("cannot create EPAK");f.write("EPAK",4);put16(f,1);put16(f,0);put32(f,static_cast<std::uint32_t>(sources.size()));put64(f,0);put32(f,0);
 std::uint64_t offset=EpakHeaderBytes;for(const auto&s:sources){if(s.guid.isZero())throw std::runtime_error("EPAK entry GUID cannot be zero");if(normalizePath(s.path).empty())throw std::runtime_error("EPAK entry path cannot be empty");if(std::any_of(entries.begin(),entries.end(),[&](const EpakEntry&e){return e.guid==s.guid||e.pathHash64==hashPath64(normalizePath(s.path));}))throw std::runtime_error("duplicate EPAK GUID or path");entries.push_back({s.guid,hashPath64(normalizePath(s.path)),offset,static_cast<std::uint64_t>(s.bytes.size()),s.flags});writeBytes(f,s.bytes);offset+=s.bytes.size();}
 const auto indexOffset=offset;f.seekp(12);put64(f,indexOffset);f.seekp(static_cast<std::streamoff>(indexOffset));for(const auto&e:entries){writeGuid(f,e.guid);put64(f,e.pathHash64);put64(f,e.offset);put64(f,e.size);put32(f,e.flags);}f.flush();if(!f)throw std::runtime_error("EPAK write failed");f.close();syncFile(tmp);atomicReplace(tmp,p);return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}
bool readEpak(const std::filesystem::path&p,Epak&out,std::string*error){try{std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("cannot open EPAK");f.seekg(0,std::ios::end);auto end=f.tellg();if(end<static_cast<std::streamoff>(EpakHeaderBytes))throw std::runtime_error("truncated EPAK header");auto fileSize=static_cast<std::uint64_t>(end);f.seekg(0);char magic[4]{};std::uint16_t ver{},reserved16{};std::uint32_t count{},reserved32{};std::uint64_t indexOffset{};if(!f.read(magic,4)||std::string_view(magic,4)!="EPAK"||!get16(f,ver)||!get16(f,reserved16)||!get32(f,count)||!get64(f,indexOffset)||!get32(f,reserved32)||ver!=1||reserved16!=0||reserved32!=0||count>1000000)throw std::runtime_error("invalid EPAK header");if(indexOffset<EpakHeaderBytes||indexOffset>fileSize||std::uint64_t(count)*EpakEntryBytes>fileSize-indexOffset||indexOffset+std::uint64_t(count)*EpakEntryBytes!=fileSize)throw std::runtime_error("invalid EPAK index range");f.seekg(static_cast<std::streamoff>(indexOffset));Epak tmp;tmp.file=p;tmp.entries.reserve(count);for(std::uint32_t n=0;n<count;++n){EpakEntry e;if(!readGuid(f,e.guid)||!get64(f,e.pathHash64)||!get64(f,e.offset)||!get64(f,e.size)||!get32(f,e.flags))throw std::runtime_error("truncated EPAK entry");if(e.guid.isZero()||e.offset<EpakHeaderBytes||e.offset>indexOffset||e.size>indexOffset-e.offset)throw std::runtime_error("invalid EPAK entry bounds");if(std::any_of(tmp.entries.begin(),tmp.entries.end(),[&](const EpakEntry&x){return x.guid==e.guid||x.pathHash64==e.pathHash64;}))throw std::runtime_error("duplicate EPAK index key");tmp.entries.push_back(e);}
 std::vector<EpakEntry> ordered=tmp.entries;
 std::sort(ordered.begin(),ordered.end(),[](const EpakEntry&a,const EpakEntry&b){return a.offset<b.offset;});
 std::uint64_t last=EpakHeaderBytes;
 for(const auto&e:ordered){
   if(e.offset<last)throw std::runtime_error("overlapping EPAK payload entries");
   last=e.offset+e.size;
 }
 out=std::move(tmp);return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}

} // namespace irrcry::assetfmt
