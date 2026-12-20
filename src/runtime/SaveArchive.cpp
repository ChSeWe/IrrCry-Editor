#include "runtime/SaveArchive.h"

#include <bit>
#include <cstring>
#include <fstream>
#include <limits>

namespace irrcry::runtime {
namespace {
void putU8(std::vector<std::uint8_t>& out, std::uint8_t v) { out.push_back(v); }
void putU16(std::vector<std::uint8_t>& out, std::uint16_t v) { putU8(out, static_cast<std::uint8_t>(v)); putU8(out, static_cast<std::uint8_t>(v >> 8u)); }
void putU32(std::vector<std::uint8_t>& out, std::uint32_t v) { for (unsigned i=0;i<4;++i) putU8(out, static_cast<std::uint8_t>(v >> (i*8u))); }
void putU64(std::vector<std::uint8_t>& out, std::uint64_t v) { for (unsigned i=0;i<8;++i) putU8(out, static_cast<std::uint8_t>(v >> (i*8u))); }
std::uint64_t hash(const std::uint8_t* data, std::size_t n) { std::uint64_t h=14695981039346656037ull; for(std::size_t i=0;i<n;++i){h^=data[i];h*=1099511628211ull;} return h; }
struct Reader {
    const std::vector<std::uint8_t>& b; std::size_t p{0};
    bool take(std::size_t n) const { return n <= b.size() - std::min(p, b.size()); }
    bool u8(std::uint8_t& v){if(!take(1))return false;v=b[p++];return true;}
    bool u16(std::uint16_t& v){std::uint8_t a{},c{};if(!u8(a)||!u8(c))return false;v=static_cast<std::uint16_t>(a|(static_cast<unsigned>(c)<<8u));return true;}
    bool u32(std::uint32_t& v){v=0;for(unsigned i=0;i<4;++i){std::uint8_t x{};if(!u8(x))return false;v|=static_cast<std::uint32_t>(x)<<(i*8u);}return true;}
    bool u64(std::uint64_t& v){v=0;for(unsigned i=0;i<8;++i){std::uint8_t x{};if(!u8(x))return false;v|=static_cast<std::uint64_t>(x)<<(i*8u);}return true;}
    bool bytes(std::size_t n, std::vector<std::uint8_t>& out){if(!take(n))return false;out.assign(b.begin()+static_cast<std::ptrdiff_t>(p),b.begin()+static_cast<std::ptrdiff_t>(p+n));p+=n;return true;}
};
}

void SaveArchive::set(std::string key, SaveValue value) { if (!key.empty() && key.size() <= 1024u) m_values.insert_or_assign(std::move(key), std::move(value)); }
const SaveValue* SaveArchive::find(const std::string& key) const noexcept { const auto it=m_values.find(key); return it==m_values.end()?nullptr:&it->second; }
bool SaveArchive::erase(const std::string& key) { return m_values.erase(key)>0; }

std::vector<std::uint8_t> SaveArchive::serialize() const {
    std::vector<std::uint8_t> payload;
    for (const auto& [key, value] : m_values) {
        if (key.size() > std::numeric_limits<std::uint16_t>::max()) continue;
        putU16(payload, static_cast<std::uint16_t>(key.size()));
        payload.insert(payload.end(), key.begin(), key.end());
        std::vector<std::uint8_t> data;
        std::uint8_t type = 0;
        if (const auto* vi=std::get_if<std::int64_t>(&value)) { type=1; putU64(data, std::bit_cast<std::uint64_t>(*vi)); }
        else if (const auto* vd=std::get_if<double>(&value)) { type=2; putU64(data, std::bit_cast<std::uint64_t>(*vd)); }
        else if (const auto* vb=std::get_if<bool>(&value)) { type=3; putU8(data, *vb?1u:0u); }
        else if (const auto* vs=std::get_if<std::string>(&value)) { type=4; data.assign(vs->begin(),vs->end()); }
        else if (const auto* vv=std::get_if<core::Vec3>(&value)) { type=5; putU32(data,std::bit_cast<std::uint32_t>(vv->x));putU32(data,std::bit_cast<std::uint32_t>(vv->y));putU32(data,std::bit_cast<std::uint32_t>(vv->z)); }
        putU8(payload,type); putU32(payload,static_cast<std::uint32_t>(data.size())); payload.insert(payload.end(),data.begin(),data.end());
    }
    std::vector<std::uint8_t> out{'I','C','S','V'};
    putU16(out,CurrentVersion); putU16(out,0); putU32(out,static_cast<std::uint32_t>(m_values.size())); putU32(out,static_cast<std::uint32_t>(payload.size()));
    out.insert(out.end(),payload.begin(),payload.end()); putU64(out,hash(payload.data(),payload.size()));
    return out;
}

std::optional<SaveArchive> SaveArchive::deserialize(const std::vector<std::uint8_t>& bytes, std::string* error) {
    const auto fail=[&](const char* msg)->std::optional<SaveArchive>{if(error)*error=msg;return std::nullopt;};
    if(bytes.size()<24u || std::memcmp(bytes.data(),"ICSV",4)!=0) return fail("Invalid save header");
    Reader r{bytes}; r.p=4; std::uint16_t version{},flags{};std::uint32_t count{},payloadSize{};
    if(!r.u16(version)||!r.u16(flags)||!r.u32(count)||!r.u32(payloadSize)) return fail("Truncated save header");
    if(version!=CurrentVersion || flags!=0) return fail("Unsupported save version or flags");
    if(payloadSize>64u*1024u*1024u || count>100000u || r.p+static_cast<std::size_t>(payloadSize)+8u!=bytes.size()) return fail("Invalid save payload size");
    const std::size_t payloadStart=r.p; std::vector<std::uint8_t> payload(bytes.begin()+static_cast<std::ptrdiff_t>(payloadStart),bytes.begin()+static_cast<std::ptrdiff_t>(payloadStart+payloadSize));
    r.p+=payloadSize; std::uint64_t storedHash{}; if(!r.u64(storedHash)||storedHash!=hash(payload.data(),payload.size())) return fail("Save checksum mismatch");
    Reader p{payload}; SaveArchive archive;
    for(std::uint32_t i=0;i<count;++i){
        std::uint16_t keyLen{}; if(!p.u16(keyLen)||keyLen==0u||!p.take(keyLen)) return fail("Invalid save key");
        std::string key(bytes.begin()+static_cast<std::ptrdiff_t>(payloadStart+p.p),bytes.begin()+static_cast<std::ptrdiff_t>(payloadStart+p.p+keyLen));p.p+=keyLen;
        std::uint8_t type{};std::uint32_t len{};if(!p.u8(type)||!p.u32(len)||!p.take(len)) return fail("Truncated save value");
        std::vector<std::uint8_t> data;if(!p.bytes(len,data))return fail("Truncated save value data"); Reader d{data};
        switch(type){
            case 1:{std::uint64_t v{};if(len!=8||!d.u64(v))return fail("Invalid int64 save value");archive.set(std::move(key),std::bit_cast<std::int64_t>(v));break;}
            case 2:{std::uint64_t v{};if(len!=8||!d.u64(v))return fail("Invalid double save value");archive.set(std::move(key),std::bit_cast<double>(v));break;}
            case 3:{std::uint8_t v{};if(len!=1||!d.u8(v)||v>1)return fail("Invalid bool save value");archive.set(std::move(key),v!=0);break;}
            case 4:archive.set(std::move(key),std::string(data.begin(),data.end()));break;
            case 5:{std::uint32_t x{},y{},z{};if(len!=12||!d.u32(x)||!d.u32(y)||!d.u32(z))return fail("Invalid Vec3 save value");archive.set(std::move(key),core::Vec3{std::bit_cast<float>(x),std::bit_cast<float>(y),std::bit_cast<float>(z)});break;}
            default:return fail("Unknown save value type");
        }
    }
    if(p.p!=payload.size()) return fail("Trailing data in save payload");
    if (error) error->clear();
    return archive;
}

bool SaveArchive::saveFile(const std::filesystem::path& path,std::string* error) const { const auto data=serialize();std::ofstream f(path,std::ios::binary|std::ios::trunc);if(!f){if(error)*error="Cannot open save file for writing";return false;}f.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size()));if(!f){if(error)*error="Failed writing save file";return false;}if(error)error->clear();return true; }
std::optional<SaveArchive> SaveArchive::loadFile(const std::filesystem::path& path,std::string* error) { std::ifstream f(path,std::ios::binary);if(!f){if(error)*error="Cannot open save file";return std::nullopt;}std::vector<std::uint8_t> b((std::istreambuf_iterator<char>(f)),{});return deserialize(b,error); }

} // namespace irrcry::runtime
