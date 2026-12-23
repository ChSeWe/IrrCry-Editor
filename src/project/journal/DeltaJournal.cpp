#include "project/journal/DeltaJournal.h"
#include <array>
#include <algorithm>
#include <stdexcept>
#include <fstream>
#include <limits>
#include <system_error>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace irrcry::project::journal {
namespace {
constexpr std::uint32_t Magic=0x4c4e524au; // JRNL, little-endian
constexpr std::uint16_t Version=1;
constexpr std::size_t HeaderBytes=32;
constexpr std::uint32_t MaxKeyBytes=1u<<20;
constexpr std::uint32_t MaxPayloadBytes=64u<<20;
void write16(std::vector<std::byte>&b,std::size_t& offset,std::uint16_t v){for(unsigned i=0;i<2;++i)b[offset++]=std::byte((v>>(i*8))&255);}
void write32(std::vector<std::byte>&b,std::size_t& offset,std::uint32_t v){for(unsigned i=0;i<4;++i)b[offset++]=std::byte((v>>(i*8))&255);}
void write64(std::vector<std::byte>&b,std::size_t& offset,std::uint64_t v){for(unsigned i=0;i<8;++i)b[offset++]=std::byte((v>>(i*8))&255);}
bool get16(const std::vector<std::byte>&b,std::size_t&o,std::uint16_t&v){if(o+2>b.size())return false;v=static_cast<std::uint16_t>(std::to_integer<unsigned>(b[o])|(std::to_integer<unsigned>(b[o+1])<<8));o+=2;return true;}
bool get32(const std::vector<std::byte>&b,std::size_t&o,std::uint32_t&v){if(o+4>b.size())return false;v=0;for(unsigned i=0;i<4;++i)v|=std::uint32_t(std::to_integer<unsigned>(b[o+i]))<<(i*8);o+=4;return true;}
bool get64(const std::vector<std::byte>&b,std::size_t&o,std::uint64_t&v){if(o+8>b.size())return false;v=0;for(unsigned i=0;i<8;++i)v|=std::uint64_t(std::to_integer<unsigned>(b[o+i]))<<(i*8);o+=8;return true;}
bool syncFile(const std::filesystem::path&p){
#ifdef _WIN32
    HANDLE h=CreateFileW(p.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(h==INVALID_HANDLE_VALUE)return false;const bool ok=FlushFileBuffers(h)!=0;CloseHandle(h);return ok;
#else
    int fd=::open(p.c_str(),O_RDONLY);if(fd<0)return false;const bool ok=::fsync(fd)==0;::close(fd);return ok;
#endif
}
}
bool isKnownKind(std::uint16_t kind) noexcept {
    switch(static_cast<DeltaKind>(kind)){
        case DeltaKind::Property: case DeltaKind::Transform: case DeltaKind::GraphNode:
        case DeltaKind::Layer: case DeltaKind::DeleteEntity: case DeltaKind::PrefabBatch: case DeltaKind::Custom: return true;
    }
    return false; // unknown enumerator: reject the frame instead of carrying an invalid kind
}
std::uint32_t crc32(const std::byte*data,std::size_t size) noexcept {std::uint32_t crc=0xffffffffu;for(std::size_t i=0;i<size;++i){crc^=std::to_integer<std::uint8_t>(data[i]);for(unsigned k=0;k<8;++k)crc=(crc>>1)^(0xedb88320u&static_cast<std::uint32_t>(-static_cast<std::int32_t>(crc&1u)));}return ~crc;}
DeltaJournal::DeltaJournal(std::filesystem::path p):path_(std::move(p)){}
bool DeltaJournal::append(DeltaRecord record,std::uint64_t* sequence,std::string* error){if(error)error->clear();std::unique_lock lock(mutex_);try{if(!sequenceInitialized_){lock.unlock();const auto existing=replay(0,error);lock.lock();if(error&&!error->empty())return false;if(!sequenceInitialized_)nextSequence_=std::max(sequenceBase_,existing.lastSequence)+1;sequenceInitialized_=true;}if(record.key.size()>MaxKeyBytes||record.payload.size()>MaxPayloadBytes){if(error)*error="journal record exceeds size limit";return false;}if(record.kind==DeltaKind::DeleteEntity){record.key.clear();record.payload.clear();}record.sequence=nextSequence_++;std::vector<std::byte> frame(HeaderBytes+record.key.size()+record.payload.size()+4);std::size_t frameOffset=0;write32(frame,frameOffset,Magic);write16(frame,frameOffset,Version);write16(frame,frameOffset,static_cast<std::uint16_t>(record.kind));write64(frame,frameOffset,record.sequence);write64(frame,frameOffset,record.entityId);write32(frame,frameOffset,static_cast<std::uint32_t>(record.key.size()));write32(frame,frameOffset,static_cast<std::uint32_t>(record.payload.size()));for (const char rawByte : record.key) frame[frameOffset++] = std::byte(static_cast<unsigned char>(rawByte));std::copy(record.payload.begin(),record.payload.end(),frame.begin()+static_cast<std::ptrdiff_t>(frameOffset));frameOffset+=record.payload.size();write32(frame,frameOffset,crc32(frame.data(),frameOffset));if(!path_.parent_path().empty())std::filesystem::create_directories(path_.parent_path());{std::ofstream f(path_,std::ios::binary|std::ios::app);if(!f)throw std::runtime_error("cannot open project delta journal");f.write(reinterpret_cast<const char*>(frame.data()),static_cast<std::streamsize>(frame.size()));f.flush();if(!f)throw std::runtime_error("project delta journal append failed");}if(!syncFile(path_))throw std::runtime_error("project delta journal fsync failed");if(sequence)*sequence=record.sequence;return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}
ReplayResult DeltaJournal::replay(std::uint64_t after,std::string* error) const {if(error)error->clear();std::lock_guard lock(mutex_);ReplayResult result;try{if(!std::filesystem::exists(path_))return result;std::ifstream f(path_,std::ios::binary);if(!f)throw std::runtime_error("cannot open project delta journal");std::vector<std::byte> bytes;f.seekg(0,std::ios::end);const auto len=f.tellg();if(len<0)throw std::runtime_error("cannot determine journal length");if(static_cast<std::uintmax_t>(len)>512ull*1024ull*1024ull)throw std::runtime_error("journal exceeds 512 MiB recovery limit");bytes.resize(static_cast<std::size_t>(len));f.seekg(0);if(!bytes.empty())f.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));if(!f&& !bytes.empty())throw std::runtime_error("journal read failed");std::size_t off=0;while(off<bytes.size()){const auto frameStart=off;std::uint32_t magic{},keyLen{},payloadLen{},storedCrc{};std::uint16_t version{},kind{};std::uint64_t seq{},entity{};if(!get32(bytes,off,magic)||!get16(bytes,off,version)||!get16(bytes,off,kind)||!get64(bytes,off,seq)||!get64(bytes,off,entity)||!get32(bytes,off,keyLen)||!get32(bytes,off,payloadLen)){result.ignoredCorruptTail=true;break;}if(magic!=Magic||version!=Version||kind>255u||!isKnownKind(kind)||keyLen>MaxKeyBytes||payloadLen>MaxPayloadBytes||off+std::uint64_t(keyLen)+payloadLen+4>bytes.size()){result.ignoredCorruptTail=true;break;}DeltaRecord r;r.sequence=seq;r.entityId=entity;r.kind=static_cast<DeltaKind>(kind);r.key.assign(reinterpret_cast<const char*>(bytes.data()+off),keyLen);off+=keyLen;r.payload.assign(bytes.begin()+static_cast<std::ptrdiff_t>(off),bytes.begin()+static_cast<std::ptrdiff_t>(off+payloadLen));off+=payloadLen;if(!get32(bytes,off,storedCrc)||storedCrc!=crc32(bytes.data()+frameStart,off-frameStart-4)){result.ignoredCorruptTail=true;break;}if(seq<=result.lastSequence){result.ignoredCorruptTail=true;break;}result.lastSequence=seq;result.validBytes=off;if(seq>after)result.records.push_back(std::move(r));}return result;}catch(const std::exception&e){if(error)*error=e.what();return result;}}
bool DeltaJournal::reset(std::uint64_t baseSequence,std::string* error){if(error)error->clear();std::lock_guard lock(mutex_);try{if(!path_.parent_path().empty())std::filesystem::create_directories(path_.parent_path());auto tmp=path_;tmp+=".reset.tmp";{std::ofstream f(tmp,std::ios::binary|std::ios::trunc);if(!f)throw std::runtime_error("cannot create journal reset file");f.flush();if(!f)throw std::runtime_error("journal reset flush failed");}if(!syncFile(tmp))throw std::runtime_error("journal reset fsync failed");
#ifdef _WIN32
if(!MoveFileExW(tmp.c_str(),path_.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
    throw std::runtime_error("journal reset atomic replace failed (Win32 "+std::to_string(GetLastError())+")");
#else
std::error_code ec;std::filesystem::rename(tmp,path_,ec);if(ec)throw std::runtime_error("journal reset rename failed: "+ec.message());
const auto parent=path_.parent_path().empty()?std::filesystem::path("."):path_.parent_path();
int dirfd=::open(parent.c_str(),O_RDONLY|O_DIRECTORY);if(dirfd>=0){(void)::fsync(dirfd);::close(dirfd);}
#endif
sequenceBase_=baseSequence;nextSequence_=baseSequence+1;sequenceInitialized_=true;return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}
void DeltaJournal::setSequenceBase(std::uint64_t base) noexcept {std::lock_guard lock(mutex_);sequenceBase_=base;if(!sequenceInitialized_)nextSequence_=base+1;}
std::uint64_t DeltaJournal::lastSequence() const noexcept {auto r=replay();std::lock_guard lock(mutex_);return std::max(sequenceBase_,r.lastSequence);}
} // namespace irrcry::project::journal
