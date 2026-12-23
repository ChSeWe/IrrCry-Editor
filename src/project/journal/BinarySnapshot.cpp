#include "project/journal/BinarySnapshot.h"
#include <algorithm>
#include <fstream>
#include <limits>
#include <system_error>
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif
namespace irrcry::project::journal { namespace {
constexpr char Magic[8]={'I','R','C','S','N','P','0','1'};constexpr std::uint32_t Version=1;constexpr std::uint32_t MaxCount=4'000'000;constexpr std::uint32_t MaxKey=1u<<20;constexpr std::uint32_t MaxPayload=64u<<20;
void p16(std::vector<std::byte>&b,std::uint16_t v){b.push_back(std::byte(v&255));b.push_back(std::byte(v>>8));}void p32(std::vector<std::byte>&b,std::uint32_t v){for(std::size_t i=0;i<4;++i)b.push_back(std::byte(v>>(i*8)));}void p64(std::vector<std::byte>&b,std::uint64_t v){for(std::size_t i=0;i<8;++i)b.push_back(std::byte(v>>(i*8)));}
bool isKnownKind(std::uint16_t kind) noexcept {
    using namespace irrcry::project::journal;
    switch(static_cast<DeltaKind>(kind)){
        case DeltaKind::Property: case DeltaKind::Transform: case DeltaKind::GraphNode:
        case DeltaKind::Layer: case DeltaKind::DeleteEntity: case DeltaKind::PrefabBatch: case DeltaKind::Custom: return true;
    }
    return false;
}
bool g16(const std::vector<std::byte>&b,std::size_t&o,std::uint16_t&v){if(o+2>b.size())return false;v=static_cast<std::uint16_t>(std::to_integer<unsigned>(b[o])|(std::to_integer<unsigned>(b[o+1])<<8));o+=2;return true;}bool g32(const std::vector<std::byte>&b,std::size_t&o,std::uint32_t&v){if(o+4>b.size())return false;v=0;for(std::size_t i=0;i<4;++i)v|=std::uint32_t(std::to_integer<unsigned>(b[o+i]))<<(i*8);o+=4;return true;}bool g64(const std::vector<std::byte>&b,std::size_t&o,std::uint64_t&v){if(o+8>b.size())return false;v=0;for(std::size_t i=0;i<8;++i)v|=std::uint64_t(std::to_integer<unsigned>(b[o+i]))<<(i*8);o+=8;return true;}
bool syncFile(const std::filesystem::path&p){
#ifdef _WIN32
HANDLE h=CreateFileW(p.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(h==INVALID_HANDLE_VALUE)return false;bool ok=FlushFileBuffers(h)!=0;CloseHandle(h);return ok;
#else
int fd=::open(p.c_str(),O_RDONLY);if(fd<0)return false;bool ok=::fsync(fd)==0;::close(fd);return ok;
#endif
}
bool replaceFile(const std::filesystem::path&from,const std::filesystem::path&to,std::string&err){
#ifdef _WIN32
if(!MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){err="snapshot atomic replace failed (Win32 "+std::to_string(GetLastError())+")";return false;}return true;
#else
std::error_code ec;std::filesystem::rename(from,to,ec);if(ec){err=ec.message();return false;}return true;
#endif
}
}
bool BinarySnapshot::writeAtomic(const std::filesystem::path&path,const Snapshot&s,std::string*error){try{if(s.records.size()>MaxCount)throw std::runtime_error("snapshot record count exceeds limit");std::vector<std::byte>b;for(char c:Magic)b.push_back(std::byte(c));p32(b,Version);p32(b,static_cast<std::uint32_t>(s.records.size()));p64(b,s.lastSequence);auto records=s.records;std::sort(records.begin(),records.end(),[](const auto& lhs, const auto& rhs){if(lhs.entityId!=rhs.entityId)return lhs.entityId<rhs.entityId;if(lhs.kind!=rhs.kind)return lhs.kind<rhs.kind;return lhs.key<rhs.key;});for(const auto&r:records){if(r.key.size()>MaxKey||r.payload.size()>MaxPayload)throw std::runtime_error("snapshot record exceeds size limit");p64(b,r.entityId);p16(b,static_cast<std::uint16_t>(r.kind));p16(b,0);p32(b,static_cast<std::uint32_t>(r.key.size()));p32(b,static_cast<std::uint32_t>(r.payload.size()));for (const char rawByte : r.key) b.push_back(std::byte(static_cast<unsigned char>(rawByte)));b.insert(b.end(),r.payload.begin(),r.payload.end());}p32(b,crc32(b.data(),b.size()));if(!path.parent_path().empty())std::filesystem::create_directories(path.parent_path());auto tmp=path;tmp+=".tmp";{std::ofstream f(tmp,std::ios::binary|std::ios::trunc);if(!f)throw std::runtime_error("cannot create snapshot temp file");f.write(reinterpret_cast<const char*>(b.data()),static_cast<std::streamsize>(b.size()));f.flush();if(!f)throw std::runtime_error("snapshot write failed");}if(!syncFile(tmp))throw std::runtime_error("snapshot fsync failed");std::string why;if(!replaceFile(tmp,path,why))throw std::runtime_error(why);return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}
bool BinarySnapshot::read(const std::filesystem::path&path,Snapshot&out,std::string*error){try{std::ifstream f(path,std::ios::binary);if(!f)throw std::runtime_error("cannot open binary snapshot");f.seekg(0,std::ios::end);auto n=f.tellg();if(n<20||static_cast<std::uint64_t>(n)>512ull*1024ull*1024ull)throw std::runtime_error("snapshot size invalid");std::vector<std::byte>b(static_cast<std::size_t>(n));f.seekg(0);f.read(reinterpret_cast<char*>(b.data()),static_cast<std::streamsize>(b.size()));if(!f)throw std::runtime_error("snapshot read failed");if(crc32(b.data(),b.size()-4)!=std::uint32_t(std::to_integer<unsigned>(b[b.size()-4])|(std::to_integer<unsigned>(b[b.size()-3])<<8)|(std::to_integer<unsigned>(b[b.size()-2])<<16)|(std::to_integer<unsigned>(b[b.size()-1])<<24)))throw std::runtime_error("snapshot CRC32 mismatch");std::size_t o=0;for(char c:Magic)if(std::to_integer<char>(b[o++])!=c)throw std::runtime_error("snapshot magic mismatch");std::uint32_t ver{},count{};std::uint64_t seq{};if(!g32(b,o,ver)||!g32(b,o,count)||!g64(b,o,seq)||ver!=Version||count>MaxCount)throw std::runtime_error("snapshot header invalid");Snapshot parsed;parsed.lastSequence=seq;parsed.records.reserve(count);for(std::uint32_t i=0;i<count;++i){DeltaRecord r;std::uint16_t kind{},reserved{};std::uint32_t kl{},pl{};if(!g64(b,o,r.entityId)||!g16(b,o,kind)||!g16(b,o,reserved)||!g32(b,o,kl)||!g32(b,o,pl)||reserved!=0||!isKnownKind(kind)||kl>MaxKey||pl>MaxPayload||o+std::uint64_t(kl)+pl>b.size()-4)throw std::runtime_error("snapshot record invalid");r.kind=static_cast<DeltaKind>(kind);r.key.assign(reinterpret_cast<const char*>(b.data()+o),kl);o+=kl;r.payload.assign(b.begin()+static_cast<std::ptrdiff_t>(o),b.begin()+static_cast<std::ptrdiff_t>(o+pl));o+=pl;parsed.records.push_back(std::move(r));}if(o!=b.size()-4)throw std::runtime_error("snapshot has trailing or malformed bytes");out=std::move(parsed);return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}
} // namespace irrcry::project::journal
