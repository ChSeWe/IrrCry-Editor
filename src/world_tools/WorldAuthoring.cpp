#include "world_tools/WorldAuthoring.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>
#ifdef _WIN32
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif
#include <map>

namespace irrcry::worldtools {
namespace {
void setError(std::string* error, std::string message) { if (error) *error = std::move(message); }

bool nextPgmToken(std::string_view input, std::size_t& offset, std::string_view& token) {
    while (offset < input.size()) {
        const unsigned char ch = static_cast<unsigned char>(input[offset]);
        if (ch == '#') {
            while (offset < input.size() && input[offset] != '\n' && input[offset] != '\r') ++offset;
        } else if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v') {
            ++offset;
        } else break;
    }
    if (offset >= input.size()) return false;
    const auto begin = offset;
    while (offset < input.size()) {
        const unsigned char ch = static_cast<unsigned char>(input[offset]);
        if (ch == '#' || ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v') break;
        ++offset;
    }
    token = input.substr(begin, offset - begin);
    return !token.empty();
}

bool parseUnsigned(std::string_view text, std::uint32_t& value) {
    if (text.empty()) return false;
    std::uint64_t parsed = 0;
    for (char ch : text) {
        if (ch < '0' || ch > '9') return false;
        parsed = parsed * 10u + static_cast<unsigned>(ch - '0');
        if (parsed > std::numeric_limits<std::uint32_t>::max()) return false;
    }
    value = static_cast<std::uint32_t>(parsed);
    return true;
}

bool isPgmWhitespace(unsigned char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v';
}

float length(core::Vec3 v) noexcept { return std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z); }
core::Vec3 normalize(core::Vec3 v) noexcept { const float n=length(v); return n>1.0e-6f ? v*(1.0f/n) : core::Vec3{}; }
float clamp01(float x) noexcept { return std::clamp(x, 0.0f, 1.0f); }
float falloff(float distance, float radius) noexcept {
    const float t = clamp01(1.0f - distance / radius);
    return t*t*(3.0f - 2.0f*t);
}
std::uint32_t nextRandom(std::uint32_t& state) noexcept {
    state ^= state << 13; state ^= state >> 17; state ^= state << 5;
    if (state == 0) state = 0xA341316Cu;
    return state;
}
float random01(std::uint32_t& state) noexcept { return static_cast<float>(nextRandom(state) >> 8) / 16777216.0f; }
core::Vec3 bezier(const core::Vec3& p0, const core::Vec3& p1, const core::Vec3& p2, const core::Vec3& p3, float t) noexcept {
    const float u=1.0f-t, uu=u*u, tt=t*t;
    return p0* (uu*u) + p1*(3.0f*uu*t) + p2*(3.0f*u*tt) + p3*(tt*t);
}
core::Vec3 bezierTangent(const core::Vec3& p0, const core::Vec3& p1, const core::Vec3& p2, const core::Vec3& p3, float t) noexcept {
    const float u=1.0f-t;
    return (p1-p0)*(3.0f*u*u)+(p2-p1)*(6.0f*u*t)+(p3-p2)*(3.0f*t*t);
}
core::Vec3 lerp(core::Vec3 a, core::Vec3 b, float t) noexcept { return a*(1.0f-t)+b*t; }
}

bool HeightField::reset(std::uint32_t width, std::uint32_t height, float initialHeight) {
    if (width < 2 || height < 2 || width > 8192 || height > 8192 || !std::isfinite(initialHeight)) return false;
    const auto count=static_cast<std::size_t>(width)*height;
    width_=width; height_=height; heights_.assign(count, initialHeight); layers_.assign(count, 0); holes_.assign(static_cast<std::size_t>(width - 1) * (height - 1), 0); return true;
}
bool HeightField::replaceData(std::uint32_t width, std::uint32_t height, std::vector<float> heights,
                              std::vector<std::uint8_t> layers, std::vector<std::uint8_t> holes) {
    if(width<2||height<2||width>8192||height>8192)return false;
    const auto vertexCount=static_cast<std::size_t>(width)*height;
    const auto holeCount=static_cast<std::size_t>(width-1)*(height-1);
    if(heights.size()!=vertexCount||layers.size()!=vertexCount||holes.size()!=holeCount)return false;
    if(std::any_of(heights.begin(),heights.end(),[](float v){return !std::isfinite(v);})||
       std::any_of(holes.begin(),holes.end(),[](std::uint8_t v){return v>1;}))return false;
    width_=width;height_=height;heights_=std::move(heights);layers_=std::move(layers);holes_=std::move(holes);return true;
}
float HeightField::sample(std::uint32_t x, std::uint32_t z) const noexcept {
    if (x >= width_ || z >= height_) return 0.0f;
    return heights_[static_cast<std::size_t>(z) * width_ + x];
}
std::uint8_t HeightField::layer(std::uint32_t x, std::uint32_t z) const noexcept {
    if (x >= width_ || z >= height_) return 0;
    return layers_[static_cast<std::size_t>(z) * width_ + x];
}
bool HeightField::applyBrush(float cx,float cz,float radius,float strength,float dt,TerrainBrush brush,float flattenTarget,std::uint8_t paintLayer) {
    if (width_<2||height_<2||!std::isfinite(cx)||!std::isfinite(cz)||!std::isfinite(radius)||!std::isfinite(strength)||!std::isfinite(dt)||radius<=0.0f||dt<=0.0f||dt>0.25f||strength<0.0f||!std::isfinite(flattenTarget)) return false;
    const int minX=std::max(0,static_cast<int>(std::floor(cx-radius))), maxX=std::min(static_cast<int>(width_)-1,static_cast<int>(std::ceil(cx+radius)));
    const int minZ=std::max(0,static_cast<int>(std::floor(cz-radius))), maxZ=std::min(static_cast<int>(height_)-1,static_cast<int>(std::ceil(cz+radius)));
    if (minX>maxX||minZ>maxZ) return true;
    const auto before=heights_;
    for(int z=minZ;z<=maxZ;++z) for(int x=minX;x<=maxX;++x) {
        const float dx=static_cast<float>(x)-cx,dz=static_cast<float>(z)-cz,dist=std::sqrt(dx*dx+dz*dz);
        if(dist>radius) continue;
        const float w=falloff(dist,radius); const auto i=static_cast<std::size_t>(z)*width_+static_cast<std::size_t>(x);
        switch(brush) {
            case TerrainBrush::Raise: heights_[i]+=strength*dt*w; break;
            case TerrainBrush::Lower: heights_[i]-=strength*dt*w; break;
            case TerrainBrush::Flatten: heights_[i]+=(flattenTarget-heights_[i])*clamp01(strength*dt*w); break;
            case TerrainBrush::PaintLayer: layers_[i]=paintLayer; break;
            case TerrainBrush::Smooth: {
                float sum=0.0f; unsigned samples=0;
                for(int oz=-1;oz<=1;++oz) for(int ox=-1;ox<=1;++ox) {
                    const int sx=x+ox,sz=z+oz;
                    if(sx>=0&&sz>=0&&sx<static_cast<int>(width_)&&sz<static_cast<int>(height_)) { sum+=before[static_cast<std::size_t>(sz)*width_+static_cast<std::size_t>(sx)]; ++samples; }
                }
                if(samples) heights_[i]+=(sum/static_cast<float>(samples)-before[i])*clamp01(strength*dt*w);
                break;
            }
        }
    }
    return true;
}

bool HeightField::setHoleCell(std::uint32_t x, std::uint32_t z, bool hole) noexcept {
    if (x + 1 >= width_ || z + 1 >= height_) return false;
    const auto index = static_cast<std::size_t>(z) * (width_ - 1) + x;
    if (index >= holes_.size()) return false;
    holes_[index] = hole ? 1u : 0u;
    return true;
}

bool HeightField::isHoleCell(std::uint32_t x, std::uint32_t z) const noexcept {
    if (x + 1 >= width_ || z + 1 >= height_) return false;
    const auto index = static_cast<std::size_t>(z) * (width_ - 1) + x;
    return index < holes_.size() && holes_[index] != 0;
}

bool HeightField::applyHoleBrush(float cx, float cz, float radius, bool hole) {
    if (width_ < 2 || height_ < 2 || !std::isfinite(cx) || !std::isfinite(cz) ||
        !std::isfinite(radius) || radius <= 0.0f || radius > 16384.0f ||
        std::abs(cx) > 16384.0f || std::abs(cz) > 16384.0f) return false;
    const int minX = std::max(0, static_cast<int>(std::floor(cx - radius - 0.5f)));
    const int maxX = std::min(static_cast<int>(width_) - 2, static_cast<int>(std::ceil(cx + radius - 0.5f)));
    const int minZ = std::max(0, static_cast<int>(std::floor(cz - radius - 0.5f)));
    const int maxZ = std::min(static_cast<int>(height_) - 2, static_cast<int>(std::ceil(cz + radius - 0.5f)));
    if (minX > maxX || minZ > maxZ) return true;
    for (int z = minZ; z <= maxZ; ++z) for (int x = minX; x <= maxX; ++x) {
        const float dx = static_cast<float>(x) + 0.5f - cx;
        const float dz = static_cast<float>(z) + 0.5f - cz;
        if (dx * dx + dz * dz <= radius * radius)
            (void)setHoleCell(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(z), hole);
    }
    return true;
}

bool HeightField::loadHeightmapPgm(const std::filesystem::path& path, float minimumHeight,
                                    float maximumHeight, std::string* error) {
    if (error) error->clear();
    if (!std::isfinite(minimumHeight) || !std::isfinite(maximumHeight) || maximumHeight <= minimumHeight) {
        setError(error, "height range must be finite and maximumHeight must exceed minimumHeight"); return false;
    }
    std::error_code fileSizeError;
    const auto fileSize = std::filesystem::file_size(path, fileSizeError);
    if (fileSizeError || fileSize == 0 || fileSize > 512ull * 1024ull * 1024ull) {
        setError(error, "PGM heightmap is unreadable, empty or exceeds 512 MiB"); return false;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) { setError(error, "cannot open PGM heightmap"); return false; }
    const std::string bytes((std::istreambuf_iterator<char>(file)), {});
    if (!file.eof() && file.fail()) { setError(error, "cannot read PGM heightmap"); return false; }
    std::size_t offset = 0;
    std::string_view magic, widthToken, heightToken, maxToken;
    if (!nextPgmToken(bytes, offset, magic) || (magic != "P2" && magic != "P5") ||
        !nextPgmToken(bytes, offset, widthToken) || !nextPgmToken(bytes, offset, heightToken) ||
        !nextPgmToken(bytes, offset, maxToken)) {
        setError(error, "invalid PGM header (expected P2 or P5 with width, height and max sample)"); return false;
    }
    std::uint32_t width = 0, height = 0, maxSample = 0;
    if (!parseUnsigned(widthToken, width) || !parseUnsigned(heightToken, height) ||
        !parseUnsigned(maxToken, maxSample) || width < 2 || height < 2 ||
        width > 8192 || height > 8192 || maxSample == 0 || maxSample > 65535) {
        setError(error, "PGM dimensions or maximum sample are outside supported limits"); return false;
    }
    const std::size_t sampleCount = static_cast<std::size_t>(width) * height;
    std::vector<float> decoded;
    decoded.reserve(sampleCount);
    if (magic == "P2") {
        for (std::size_t i = 0; i < sampleCount; ++i) {
            std::string_view token; std::uint32_t sample = 0;
            if (!nextPgmToken(bytes, offset, token) || !parseUnsigned(token, sample) || sample > maxSample) {
                setError(error, "PGM ASCII raster is truncated or contains an out-of-range sample"); return false;
            }
            decoded.push_back(minimumHeight + (maximumHeight - minimumHeight) *
                (static_cast<float>(sample) / static_cast<float>(maxSample)));
        }
        std::string_view extra;
        if (nextPgmToken(bytes, offset, extra)) { setError(error, "PGM ASCII raster contains extra samples"); return false; }
    } else {
        // P5 raster starts after exactly one whitespace separator (CRLF is one logical separator).
        if (offset >= bytes.size() || !isPgmWhitespace(static_cast<unsigned char>(bytes[offset]))) {
            setError(error, "PGM binary header is missing its raster separator"); return false;
        }
        if (bytes[offset] == '\r' && offset + 1 < bytes.size() && bytes[offset + 1] == '\n') offset += 2;
        else ++offset;
        const std::size_t bytesPerSample = maxSample < 256 ? 1u : 2u;
        if (sampleCount > (bytes.size() - offset) / bytesPerSample ||
            sampleCount * bytesPerSample != bytes.size() - offset) {
            setError(error, "PGM binary raster has an invalid byte count"); return false;
        }
        for (std::size_t i = 0; i < sampleCount; ++i) {
            std::uint32_t sample = static_cast<unsigned char>(bytes[offset++]);
            if (bytesPerSample == 2) sample = (sample << 8u) | static_cast<unsigned char>(bytes[offset++]);
            if (sample > maxSample) { setError(error, "PGM binary raster sample exceeds declared maximum"); return false; }
            decoded.push_back(minimumHeight + (maximumHeight - minimumHeight) *
                (static_cast<float>(sample) / static_cast<float>(maxSample)));
        }
    }
    if (!reset(width, height, minimumHeight)) { setError(error, "could not allocate PGM heightmap dimensions"); return false; }
    heights_ = std::move(decoded);
    if (error) error->clear();
    return true;
}

bool HeightField::saveHeightmapPgm(const std::filesystem::path& path, float minimumHeight,
                                    float maximumHeight, std::uint16_t maximumSample,
                                    std::string* error) const {
    if (error) error->clear();
    if (width_ < 2 || height_ < 2 || heights_.size() != static_cast<std::size_t>(width_) * height_ ||
        !std::isfinite(minimumHeight) || !std::isfinite(maximumHeight) || maximumHeight <= minimumHeight ||
        maximumSample == 0) {
        setError(error, "heightfield or height range is invalid for PGM export"); return false;
    }
    std::error_code ec;
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) { setError(error, "cannot create heightmap export directory: " + ec.message()); return false; }
    auto temporary = path; temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) { setError(error, "cannot create temporary PGM heightmap"); return false; }
        out << "P5\n" << width_ << ' ' << height_ << "\n" << maximumSample << "\n";
        const float range = maximumHeight - minimumHeight;
        for (float heightValue : heights_) {
            if (!std::isfinite(heightValue)) { setError(error, "heightfield contains a non-finite value"); out.close(); std::filesystem::remove(temporary, ec); return false; }
            const float normalized = std::clamp((heightValue - minimumHeight) / range, 0.0f, 1.0f);
            const auto sample = static_cast<std::uint32_t>(std::lround(normalized * maximumSample));
            if (maximumSample < 256) out.put(static_cast<char>(sample));
            else { out.put(static_cast<char>((sample >> 8u) & 0xffu)); out.put(static_cast<char>(sample & 0xffu)); }
        }
        out.flush();
        if (!out.good()) { setError(error, "failed while writing PGM heightmap"); out.close(); std::filesystem::remove(temporary, ec); return false; }
    }
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        setError(error, "cannot atomically replace PGM heightmap (Win32 error " + std::to_string(GetLastError()) + ")");
        std::filesystem::remove(temporary, ec); return false;
    }
#else
    std::filesystem::rename(temporary, path, ec);
    if (ec) { setError(error, "cannot commit PGM heightmap: " + ec.message()); std::filesystem::remove(temporary, ec); return false; }
#endif
    return true;
}

std::vector<ScatterInstance> scatterFoliage(core::Vec3 c,std::size_t n,const ScatterSettings&s,const ScalarSampler&slope,const ScalarSampler&mask) {
    return scatterProps(c,n,s,slope,mask);
}
std::vector<ScatterInstance> scatterProps(core::Vec3 center,std::size_t desired,const ScatterSettings&s,const ScalarSampler&slope,const ScalarSampler&mask) {
    std::vector<ScatterInstance> out;
    if(desired==0||!std::isfinite(s.radius)||s.radius<=0.0f||!std::isfinite(s.minimumSpacing)||s.minimumSpacing<0.0f||
       !std::isfinite(s.minimumSlopeDegrees)||!std::isfinite(s.maximumSlopeDegrees)||s.minimumSlopeDegrees>s.maximumSlopeDegrees||
       !std::isfinite(s.minimumMask)||s.minimumScale<=0.0f||s.maximumScale<s.minimumScale) return out;
    out.reserve(desired); std::uint32_t rng=s.seed?s.seed:0x9E3779B9u;
    const float cell=s.minimumSpacing>0.0f?s.minimumSpacing:std::max(0.25f,s.radius/16.0f);
    std::unordered_map<CellCoord,std::vector<std::size_t>,CellCoordHash> grid;
    const auto key=[&](float x,float z){return CellCoord{static_cast<std::int32_t>(std::floor(x/cell)),static_cast<std::int32_t>(std::floor(z/cell))};};
    const std::size_t maxAttempts=desired*std::max<std::uint32_t>(s.maximumAttemptsPerInstance,1u);
    for(std::size_t attempt=0;attempt<maxAttempts&&out.size()<desired;++attempt) {
        const float angle=random01(rng)*6.28318530718f, radius=std::sqrt(random01(rng))*s.radius;
        const float x=center.x+std::cos(angle)*radius,z=center.z+std::sin(angle)*radius;
        if(slope) { const float v=slope(x,z); if(!std::isfinite(v)||v<s.minimumSlopeDegrees||v>s.maximumSlopeDegrees) continue; }
        if(mask) { const float v=mask(x,z); if(!std::isfinite(v)||v<s.minimumMask) continue; }
        if(s.minimumSpacing>0.0f) {
            const CellCoord candidateCell = key(x,z); bool tooClose = false;
            for(int oz=-1;oz<=1&&!tooClose;++oz) for(int ox=-1;ox<=1&&!tooClose;++ox) {
                const auto it=grid.find(CellCoord{candidateCell.x+ox,candidateCell.z+oz}); if(it==grid.end()) continue;
                for(auto index:it->second) { const auto p=out[index].position; const float dx=p.x-x,dz=p.z-z; if(dx*dx+dz*dz<s.minimumSpacing*s.minimumSpacing){tooClose=true;break;} }
            }
            if(tooClose) continue;
        }
        const float scale=s.minimumScale+(s.maximumScale-s.minimumScale)*random01(rng);
        const std::size_t index=out.size(); out.push_back({{x,center.y,z},random01(rng)*360.0f,scale,nextRandom(rng)%8u});
        grid[key(x,z)].push_back(index);
    }
    return out;
}

std::vector<SplineSample> sampleBezierSpline(const std::vector<SplineControlPoint>& cp,float spacing,bool closed,unsigned subdivisions) {
    std::vector<SplineSample> out; if(cp.size()<2||!std::isfinite(spacing)||spacing<=0.0f||subdivisions<2||subdivisions>4096) return out;
    struct Raw{core::Vec3 p,t;float d;}; std::vector<Raw> raw;
    const std::size_t segmentCount=closed?cp.size():cp.size()-1;
    for(std::size_t i=0;i<segmentCount;++i) {
        const auto&a=cp[i]; const auto&b=cp[(i+1)%cp.size()];
        const auto p1=a.position+a.tangentOut, p2=b.position+b.tangentIn;
        for(unsigned j=0;j<=subdivisions;++j) {
            if (i > 0 && j == 0) continue;
            const float t = static_cast<float>(j) / static_cast<float>(subdivisions);
            raw.push_back({bezier(a.position,p1,p2,b.position,t),bezierTangent(a.position,p1,p2,b.position,t),0.0f});
        }
    }
    if(raw.size()<2) return out;
    for(std::size_t i=1;i<raw.size();++i) raw[i].d=raw[i-1].d+length(raw[i].p-raw[i-1].p);
    const float total=raw.back().d; if(total<=1.0e-5f) return out;
    const auto sampleAt=[&](float d){auto it=std::lower_bound(raw.begin(),raw.end(),d,[](const Raw&r,float x){return r.d<x;});if(it==raw.begin())return *it;if(it==raw.end())return raw.back();const auto&b=*it;const auto&a=*(it-1);const float span=b.d-a.d,t=span>1e-6f?(d-a.d)/span:0.0f;return Raw{lerp(a.p,b.p,t),normalize(lerp(a.t,b.t,t)),d};};
    for(float d=0.0f;d<total;d+=spacing){const auto r=sampleAt(d);out.push_back({r.p,normalize(r.t),d});}
    const auto last=sampleAt(total); out.push_back({last.p,normalize(last.t),total}); return out;
}

std::vector<DecalBatch> batchVisibleDecals(const std::vector<DecalInstance>& decals,core::Vec3 camera) {
    struct Item{const DecalInstance* decal;float distance2;};std::vector<Item> visible;visible.reserve(decals.size());
    for(const auto&d:decals){const float dx=d.position.x-camera.x,dy=d.position.y-camera.y,dz=d.position.z-camera.z,dist2=dx*dx+dy*dy+dz*dz;if(!std::isfinite(dist2)||!std::isfinite(d.maxDistance)||d.maxDistance<0.0f||dist2>d.maxDistance*d.maxDistance)continue;visible.push_back({&d,dist2});}
    std::sort(visible.begin(),visible.end(),[](const Item&a,const Item&b){if(a.decal->material!=b.decal->material)return a.decal->material<b.decal->material;if(a.distance2!=b.distance2)return a.distance2<b.distance2;return a.decal->id<b.decal->id;});
    std::vector<DecalBatch> batches;for(const auto&i:visible){if(batches.empty()||batches.back().material!=i.decal->material)batches.push_back({i.decal->material,{}});batches.back().decalIds.push_back(i.decal->id);}return batches;
}
std::size_t CellCoordHash::operator()(CellCoord c)const noexcept {const auto a=static_cast<std::uint32_t>(c.x),b=static_cast<std::uint32_t>(c.z);std::uint64_t x=(static_cast<std::uint64_t>(a)<<32)|b;x^=x>>30;x*=0xbf58476d1ce4e5b9ULL;x^=x>>27;x*=0x94d049bb133111ebULL;x^=x>>31;return static_cast<std::size_t>(x);}
bool WorldRebuildQueue::markDirty(DirtyCell cell){auto it=pending_.find(cell.coord);if(it!=pending_.end()){it->second.rebuildHlod|=cell.rebuildHlod;it->second.rebuildStreaming|=cell.rebuildStreaming;it->second.rebuildNavigation|=cell.rebuildNavigation;return true;}if(pending_.size()>=capacity_)return false;order_.push_back(cell.coord);pending_.emplace(cell.coord,cell);return true;}
std::size_t WorldRebuildQueue::markRectangle(CellCoord min,CellCoord max,bool nav){
    if(min.x>max.x||min.z>max.z)return 0;
    const std::uint64_t width=static_cast<std::uint64_t>(static_cast<std::int64_t>(max.x)-min.x)+1u;
    const std::uint64_t height=static_cast<std::uint64_t>(static_cast<std::int64_t>(max.z)-min.z)+1u;
    const std::uint64_t limit=static_cast<std::uint64_t>(capacity_)*4u;
    if(width>limit||height>limit||width>limit/height)return 0;
    std::size_t accepted=0;
    for(std::int64_t z=min.z;z<=max.z;++z){
        for(std::int64_t x=min.x;x<=max.x;++x){
            const CellCoord coord{static_cast<std::int32_t>(x),static_cast<std::int32_t>(z)};
            const bool wasPending=pending_.contains(coord);
            if(markDirty({coord,true,true,nav})&&!wasPending)++accepted;
        }
    }
    return accepted;
}
std::vector<DirtyCell> WorldRebuildQueue::drain(std::size_t maximum){std::vector<DirtyCell> out;out.reserve(std::min(maximum,order_.size()));std::size_t read=0;for(;read<order_.size()&&out.size()<maximum;++read){auto it=pending_.find(order_[read]);if(it!=pending_.end()){out.push_back(it->second);pending_.erase(it);}}if(read>0)order_.erase(order_.begin(),order_.begin()+static_cast<std::ptrdiff_t>(read));return out;}

} // namespace irrcry::worldtools
