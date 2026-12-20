#include "assets_format/EAsset.h"
#include "core/Json.h"
#include "core/Sha256.h"
#include "../common/ToolArgs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#if defined(IRRCRY_HLOD_HAVE_PNG) && IRRCRY_HLOD_HAVE_PNG
#include <png.h>
#endif

namespace fs = std::filesystem;
using namespace irrcry::assetfmt;

namespace {
struct V3 { double x{}, y{}, z{}; };
struct UV { double u{}, v{}; };
struct Corner { V3 position{}; UV uv{}; bool hasUv{}; };
struct Triangle { std::array<Corner, 3> corners; std::string material; };
struct Bounds {
    V3 min{std::numeric_limits<double>::max(),std::numeric_limits<double>::max(),std::numeric_limits<double>::max()};
    V3 max{-std::numeric_limits<double>::max(),-std::numeric_limits<double>::max(),-std::numeric_limits<double>::max()};
    void add(V3 v) { min.x=std::min(min.x,v.x);min.y=std::min(min.y,v.y);min.z=std::min(min.z,v.z);max.x=std::max(max.x,v.x);max.y=std::max(max.y,v.y);max.z=std::max(max.z,v.z); }
    [[nodiscard]] bool valid() const { return min.x<=max.x && min.y<=max.y && min.z<=max.z; }
};
struct SourceMesh {
    fs::path path;
    std::vector<Triangle> triangles;
    Bounds bounds;
    std::unordered_map<std::string, fs::path> diffuseTextures;
    std::vector<std::string> materialOrder;
};
struct Image { std::uint32_t width{}, height{}; std::vector<std::uint8_t> rgba; };
struct MaterialSlot {
    std::string key;
    std::string source;
    std::string material;
    fs::path texture;
    std::array<double,4> uvRect{}; // uMin, vMin, uMax, vMax in OBJ bottom-left UV space.
};

std::string readText(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open input: " + irrcry::tools::pathToUtf8(path));
    return {std::istreambuf_iterator<char>(f),{}};
}
std::string makeGuid(std::string_view input) {
    const auto* ptr = reinterpret_cast<const std::byte*>(input.data());
    const auto hash = irrcry::core::Sha256::hex(std::span<const std::byte>(ptr,input.size()));
    return hash.substr(0,8)+"-"+hash.substr(8,4)+"-4"+hash.substr(13,3)+"-a"+hash.substr(17,3)+"-"+hash.substr(20,12);
}
long parseIndex(std::string_view token, std::size_t count, const char* what) {
    if (token.empty()) return -1;
    std::size_t used = 0;
    const long raw = std::stol(std::string(token), &used);
    if (used != token.size() || raw == 0) throw std::runtime_error(std::string("invalid OBJ ") + what + " index");
    const long index = raw > 0 ? raw - 1 : static_cast<long>(count) + raw;
    if (index < 0 || static_cast<std::size_t>(index) >= count)
        throw std::runtime_error(std::string("OBJ ") + what + " index out of range");
    return index;
}

std::unordered_map<std::string, fs::path> parseMtl(const fs::path& objPath,
                                                   const std::vector<std::string>& libraries,
                                                   std::string& seed) {
    std::unordered_map<std::string, fs::path> textures;
    for (const auto& library : libraries) {
        const auto mtlPath = (objPath.parent_path() / irrcry::tools::pathFromUtf8(library)).lexically_normal();
        std::ifstream file(mtlPath);
        if (!file) continue; // Missing MTL is valid; the baker will create a fallback tile.
        const auto mtlText = readText(mtlPath); seed += irrcry::tools::genericPathToUtf8(mtlPath); seed += mtlText;
        std::istringstream lines(mtlText); std::string line, current;
        while (std::getline(lines, line)) {
            std::istringstream ls(line); std::string tag; ls >> tag;
            if (tag == "newmtl") ls >> current;
            else if (tag == "map_Kd" && !current.empty()) {
                std::string rest; std::getline(ls >> std::ws, rest);
                // The simple baker accepts a plain path or common MTL options followed by a path.
                std::istringstream pathTokens(rest); std::string token, last;
                while (pathTokens >> token) last = token;
                if (!last.empty()) textures.insert_or_assign(current, (mtlPath.parent_path() / irrcry::tools::pathFromUtf8(last)).lexically_normal());
            }
        }
    }
    return textures;
}

SourceMesh parseObj(const fs::path& path, std::string& seed) {
    SourceMesh out; out.path = path;
    const auto source = readText(path); seed += irrcry::tools::genericPathToUtf8(path); seed += source;
    std::vector<V3> vertices; std::vector<UV> texcoords;
    std::vector<std::string> materialLibraries;
    std::istringstream lines(source); std::string line, activeMaterial = "default";
    while (std::getline(lines, line)) {
        std::istringstream ls(line); std::string tag; ls >> tag;
        if (tag == "v") { V3 v; if (ls >> v.x >> v.y >> v.z) vertices.push_back(v); }
        else if (tag == "vt") { UV uv; if (ls >> uv.u >> uv.v) texcoords.push_back(uv); }
        else if (tag == "mtllib") { std::string lib; while (ls >> lib) materialLibraries.push_back(std::move(lib)); }
        else if (tag == "usemtl") { std::string name; if (ls >> name) activeMaterial = std::move(name); }
        else if (tag == "f") {
            std::vector<Corner> face; std::string token;
            while (ls >> token) {
                const auto firstSlash = token.find('/');
                const auto secondSlash = firstSlash == std::string::npos ? std::string::npos : token.find('/', firstSlash + 1);
                const std::string_view vIndex(token.data(), firstSlash == std::string::npos ? token.size() : firstSlash);
                const auto vi = parseIndex(vIndex, vertices.size(), "vertex");
                Corner c; c.position = vertices[static_cast<std::size_t>(vi)];
                if (firstSlash != std::string::npos) {
                    const auto begin = firstSlash + 1;
                    const auto end = secondSlash == std::string::npos ? token.size() : secondSlash;
                    const std::string_view uvToken(token.data() + begin, end - begin);
                    if (!uvToken.empty()) {
                        const auto ti = parseIndex(uvToken, texcoords.size(), "texcoord");
                        c.uv = texcoords[static_cast<std::size_t>(ti)]; c.hasUv = true;
                    }
                }
                face.push_back(c);
            }
            for (std::size_t i = 1; i + 1 < face.size(); ++i) {
                Triangle t{{face[0], face[i], face[i+1]}, activeMaterial};
                for (const auto& c : t.corners) out.bounds.add(c.position);
                out.triangles.push_back(std::move(t));
                if (std::find(out.materialOrder.begin(), out.materialOrder.end(), activeMaterial) == out.materialOrder.end())
                    out.materialOrder.push_back(activeMaterial);
            }
        }
    }
    if (out.triangles.empty() || !out.bounds.valid()) throw std::runtime_error("OBJ contains no triangle geometry: " + irrcry::tools::pathToUtf8(path));
    out.diffuseTextures = parseMtl(path, materialLibraries, seed);
    return out;
}

std::string slotKey(const SourceMesh& source, std::string_view material) {
    return irrcry::tools::genericPathToUtf8(source.path) + "::" + std::string(material);
}

#if defined(IRRCRY_HLOD_HAVE_PNG) && IRRCRY_HLOD_HAVE_PNG
bool loadPng(const fs::path& path, Image& out) {
    FILE* input = nullptr;
#ifdef _WIN32
    input = _wfopen(path.c_str(), L"rb");
#else
    input = std::fopen(path.c_str(), "rb");
#endif
    if (input == nullptr) return false;
    png_image image{}; image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_stdio(&image, input)) { std::fclose(input); return false; }
    image.format = PNG_FORMAT_RGBA;
    if (image.width == 0 || image.height == 0 || image.width > 8192 || image.height > 8192) {
        png_image_free(&image); std::fclose(input); return false;
    }
    out.width = image.width; out.height = image.height;
    out.rgba.resize(static_cast<std::size_t>(PNG_IMAGE_SIZE(image)));
    if (!png_image_finish_read(&image, nullptr, out.rgba.data(), 0, nullptr)) {
        png_image_free(&image); std::fclose(input); out = {}; return false;
    }
    png_image_free(&image); std::fclose(input); return true;
}
std::vector<std::byte> encodePng(const Image& image) {
    png_image png{}; png.version = PNG_IMAGE_VERSION; png.width = image.width; png.height = image.height; png.format = PNG_FORMAT_RGBA;
    png_alloc_size_t size = 0;
    if (!png_image_write_to_memory(&png, nullptr, &size, 0, image.rgba.data(), 0, nullptr))
        throw std::runtime_error("PNG atlas size calculation failed");
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    if (!png_image_write_to_memory(&png, bytes.data(), &size, 0, image.rgba.data(), 0, nullptr))
        throw std::runtime_error("PNG atlas encoding failed");
    bytes.resize(static_cast<std::size_t>(size)); return bytes;
}
constexpr const char* kAtlasEncoding = "PNG";
#else
bool loadPng(const fs::path&, Image&) { return false; }
// Minimal 32-bit BMP encoder fallback: keeps the offline baker self-contained where libpng is absent.
std::vector<std::byte> encodePng(const Image& image) {
    const std::uint32_t rowBytes = image.width * 4u;
    const std::uint32_t pixelBytes = rowBytes * image.height;
    std::vector<std::byte> out(14u + 40u + pixelBytes, std::byte{0});
    auto put16 = [&](std::size_t off, std::uint16_t v) { out[off]=std::byte(v&255u); out[off+1]=std::byte((v>>8u)&255u); };
    auto put32 = [&](std::size_t off, std::uint32_t v) { for(unsigned i=0;i<4;++i) out[off+i]=std::byte((v>>(i*8u))&255u); };
    out[0]=std::byte{'B'}; out[1]=std::byte{'M'}; put32(2,static_cast<std::uint32_t>(out.size())); put32(10,54); put32(14,40);
    put32(18,image.width); put32(22,image.height); put16(26,1); put16(28,32); put32(34,pixelBytes);
    std::size_t dst=54;
    for (std::uint32_t y=0;y<image.height;++y) for (std::uint32_t x=0;x<image.width;++x) {
        const std::size_t src=(static_cast<std::size_t>(image.height-1-y)*image.width+x)*4;
        out[dst++]=std::byte(image.rgba[src+2]); out[dst++]=std::byte(image.rgba[src+1]); out[dst++]=std::byte(image.rgba[src]); out[dst++]=std::byte(image.rgba[src+3]);
    }
    return out;
}
constexpr const char* kAtlasEncoding = "BMP";
#endif

std::array<std::uint8_t,4> fallbackColor(std::string_view key) {
    const auto* ptr = reinterpret_cast<const std::byte*>(key.data());
    const auto hash = irrcry::assetfmt::hash64(std::span<const std::byte>(ptr,key.size()));
    return {static_cast<std::uint8_t>(64u + (hash & 0x7fu)),
            static_cast<std::uint8_t>(64u + ((hash >> 8u) & 0x7fu)),
            static_cast<std::uint8_t>(64u + ((hash >> 16u) & 0x7fu)), 255};
}

Image buildAtlas(std::vector<MaterialSlot>& slots, std::uint32_t tileSize) {
    if (slots.empty()) slots.push_back({"empty", "", "default", {}, {}});
    const auto columns = static_cast<std::uint32_t>(std::ceil(std::sqrt(static_cast<double>(slots.size()))));
    const auto rows = static_cast<std::uint32_t>((slots.size() + columns - 1u) / columns);
    if (columns * tileSize > 4096u || rows * tileSize > 4096u)
        throw std::runtime_error("HLOD atlas exceeds 4096x4096; reduce material count or tile size");
    Image atlas; atlas.width = columns * tileSize; atlas.height = rows * tileSize;
    atlas.rgba.resize(static_cast<std::size_t>(atlas.width) * atlas.height * 4u, 0);
    constexpr std::uint32_t pad = 1;
    for (std::size_t i=0;i<slots.size();++i) {
        const auto col = static_cast<std::uint32_t>(i) % columns;
        const auto row = static_cast<std::uint32_t>(i) / columns;
        const auto baseColor = fallbackColor(slots[i].key);
        Image source;
        const bool hasTexture = !slots[i].texture.empty() && loadPng(slots[i].texture, source);
        const auto dstX = col * tileSize, dstY = row * tileSize;
        for (std::uint32_t y=0;y<tileSize;++y) for (std::uint32_t x=0;x<tileSize;++x) {
            std::array<std::uint8_t,4> pixel = baseColor;
            if (hasTexture) {
                const auto sx = std::min(source.width - 1u, static_cast<std::uint32_t>((static_cast<std::uint64_t>(x) * source.width) / tileSize));
                const auto sy = std::min(source.height - 1u, static_cast<std::uint32_t>((static_cast<std::uint64_t>(y) * source.height) / tileSize));
                const auto src = (static_cast<std::size_t>(sy) * source.width + sx) * 4u;
                pixel = {source.rgba[src],source.rgba[src+1],source.rgba[src+2],source.rgba[src+3]};
            }
            const auto dst = (static_cast<std::size_t>(dstY+y) * atlas.width + (dstX+x)) * 4u;
            std::copy(pixel.begin(), pixel.end(), atlas.rgba.begin() + static_cast<std::ptrdiff_t>(dst));
        }
        const double u0 = static_cast<double>(dstX + pad) / atlas.width;
        const double u1 = static_cast<double>(dstX + tileSize - pad) / atlas.width;
        const double v0 = 1.0 - static_cast<double>(dstY + tileSize - pad) / atlas.height;
        const double v1 = 1.0 - static_cast<double>(dstY + pad) / atlas.height;
        slots[i].uvRect = {u0,v0,u1,v1};
    }
    return atlas;
}

double wrapUv(double value) {
    if (!std::isfinite(value)) return 0.5;
    return value - std::floor(value);
}
std::string makeMergedObj(const std::vector<SourceMesh>& sources,
                          const std::unordered_map<std::string,std::size_t>& slotIndices,
                          const std::vector<MaterialSlot>& slots) {
    std::ostringstream obj; obj << "# IrrCry HLOD proxy; texture UVs remapped into baked atlas\nusemtl irrcry_hlod_atlas\n";
    std::uint64_t index = 1;
    for (const auto& source : sources) {
        for (const auto& tri : source.triangles) {
            const auto key = slotKey(source, tri.material);
            const auto found = slotIndices.find(key);
            const auto slot = found == slotIndices.end() ? std::size_t{0} : found->second;
            const auto& rect = slots[slot].uvRect;
            for (const auto& corner : tri.corners) {
                obj << "v " << corner.position.x << ' ' << corner.position.y << ' ' << corner.position.z << '\n';
            }
            for (const auto& corner : tri.corners) {
                const double u = corner.hasUv ? wrapUv(corner.uv.u) : 0.5;
                const double v = corner.hasUv ? wrapUv(corner.uv.v) : 0.5;
                obj << "vt " << (rect[0] + (rect[2]-rect[0])*u) << ' '
                    << (rect[1] + (rect[3]-rect[1])*v) << '\n';
            }
            obj << "f " << index << '/' << index << ' ' << (index+1) << '/' << (index+1)
                << ' ' << (index+2) << '/' << (index+2) << '\n';
            index += 3;
        }
    }
    return obj.str();
}

std::string makeBillboardImposters(const std::vector<SourceMesh>& sources,
                                   const std::unordered_map<std::string,std::size_t>& slotIndices,
                                   const std::vector<MaterialSlot>& slots) {
    std::ostringstream obj; std::uint64_t vertex=1, uv=1;
    for (std::size_t i=0;i<sources.size();++i) {
        const auto& source = sources[i];
        const std::string material = source.materialOrder.empty() ? "default" : source.materialOrder.front();
        const auto slotIt = slotIndices.find(slotKey(source, material));
        const auto& rect = slots[slotIt == slotIndices.end() ? 0 : slotIt->second].uvRect;
        const auto& b = source.bounds;
        const double cx=(b.min.x+b.max.x)*0.5, cz=(b.min.z+b.max.z)*0.5;
        const double width=std::max({b.max.x-b.min.x,b.max.z-b.min.z,0.1});
        const double y0=b.min.y,y1=b.max.y;
        obj << "g imposter_" << i << "\nusemtl irrcry_hlod_atlas\n";
        const std::array<V3,8> positions{{{cx-width*0.5,y0,cz},{cx+width*0.5,y0,cz},{cx+width*0.5,y1,cz},{cx-width*0.5,y1,cz},
                                          {cx,y0,cz-width*0.5},{cx,y0,cz+width*0.5},{cx,y1,cz+width*0.5},{cx,y1,cz-width*0.5}}};
        for(const auto& p:positions)obj<<"v "<<p.x<<' '<<p.y<<' '<<p.z<<'\n';
        const std::array<std::array<double,2>,4> local{{{0,0},{1,0},{1,1},{0,1}}};
        for(int q=0;q<2;++q) for(const auto& t:local)
            obj << "vt " << (rect[0] + (rect[2]-rect[0])*t[0]) << ' '
                << (rect[1] + (rect[3]-rect[1])*t[1]) << '\n';
        obj<<"f "<<vertex<<'/'<<uv<<' '<<(vertex+1)<<'/'<<(uv+1)<<' '<<(vertex+2)<<'/'<<(uv+2)<<' '<<(vertex+3)<<'/'<<(uv+3)<<'\n';
        obj<<"f "<<(vertex+4)<<'/'<<(uv+4)<<' '<<(vertex+5)<<'/'<<(uv+5)<<' '<<(vertex+6)<<'/'<<(uv+6)<<' '<<(vertex+7)<<'/'<<(uv+7)<<'\n';
        vertex+=8;uv+=8;
    }
    return obj.str();
}

void addChunk(Asset& asset, std::uint32_t id, std::span<const std::byte> bytes, Compression compression) {
    Chunk chunk; chunk.id=id; chunk.bytes.assign(bytes.begin(),bytes.end());
    chunk.compression=supportsCompression(compression)?compression:Compression::None;
    asset.chunks.push_back(std::move(chunk));
}
void addTextChunk(Asset& asset, std::uint32_t id, const std::string& text, Compression compression) {
    addChunk(asset,id,std::as_bytes(std::span(text.data(),text.size())),compression);
}
}

int main(int argc,char**argv) {
    try {
        irrcry::tools::Utf8Arguments utf8Args(argc, argv); argc=utf8Args.argc(); argv=utf8Args.argv();
        fs::path output, atlasOutput; std::vector<fs::path> inputs; std::uint32_t tileSize=128;
        for(int i=1;i<argc;++i) {
            const std::string arg=argv[i];
            auto value=[&](){if(i+1>=argc)throw std::runtime_error("missing argument for "+arg);return std::string(argv[++i]);};
            if(arg=="--output")output=irrcry::tools::pathFromUtf8(value());
            else if(arg=="--atlas-output")atlasOutput=irrcry::tools::pathFromUtf8(value());
            else if(arg=="--tile-size")tileSize=static_cast<std::uint32_t>(std::stoul(value()));
            else if(arg=="--input")inputs.emplace_back(irrcry::tools::pathFromUtf8(value()));
            else if(arg=="--help"){
#if defined(IRRCRY_HLOD_HAVE_PNG) && IRRCRY_HLOD_HAVE_PNG
                constexpr const char* format="PNG";
#else
                constexpr const char* format="BMP fallback";
#endif
                std::cout<<"irrcry-hlod-baker --output proxy.easset [--atlas-output atlas.easset] [--tile-size 128] --input a.obj --input b.obj\n"
                         <<"Reads OBJ/MTL diffuse maps, creates a texture atlas ("<<format<<"), remaps proxy and imposter UVs, and writes Mesh + Texture EAST assets.\n";return 0;
            } else throw std::runtime_error("unknown option: "+arg);
        }
        if(output.empty()||inputs.empty())throw std::runtime_error("--output and at least one --input OBJ are required");
        if(tileSize<32||tileSize>512)throw std::runtime_error("--tile-size must be between 32 and 512");
        if(atlasOutput.empty()){auto atlasName=output.stem();atlasName += "_atlas.easset";atlasOutput=output.parent_path()/atlasName;}

        std::vector<SourceMesh> sources; sources.reserve(inputs.size()); std::string guidSeed;
        for(const auto& path:inputs)sources.push_back(parseObj(path,guidSeed));
        std::uint64_t triangles=0; Bounds total;
        std::vector<MaterialSlot> slots; std::unordered_map<std::string,std::size_t> slotIndices;
        for(const auto& src:sources){
            triangles+=src.triangles.size();total.add(src.bounds.min);total.add(src.bounds.max);
            for(const auto& material:src.materialOrder){
                const auto key=slotKey(src,material); if(slotIndices.contains(key))continue;
                MaterialSlot slot;slot.key=key;slot.source=irrcry::tools::genericPathToUtf8(src.path);slot.material=material;
                if(const auto it=src.diffuseTextures.find(material);it!=src.diffuseTextures.end())slot.texture=it->second;
                slotIndices.emplace(key,slots.size());slots.push_back(std::move(slot));
            }
        }
        const Image atlasImage=buildAtlas(slots,tileSize);
        const auto atlasBytes=encodePng(atlasImage);
        irrcry::core::json::Value::Array atlasSlots;
        for(std::size_t i=0;i<slots.size();++i){
            const auto&s=slots[i];irrcry::core::json::Value v(irrcry::core::json::Value::Object{});
            v["slot"]=static_cast<double>(i);v["source_material"]=s.material;v["source"]=s.source;
            v["diffuse_texture"]=irrcry::tools::genericPathToUtf8(s.texture);v["uv_rect"]=irrcry::core::json::Value::Array{s.uvRect[0],s.uvRect[1],s.uvRect[2],s.uvRect[3]};
            atlasSlots.push_back(std::move(v));
        }
        const auto mergedObj=makeMergedObj(sources,slotIndices,slots);
        const auto imposterObj=makeBillboardImposters(sources,slotIndices,slots);
        const auto atlasGuid=makeGuid(guidSeed+"::atlas");
        irrcry::core::json::Value atlasMeta(irrcry::core::json::Value::Object{});
        atlasMeta["asset_kind"]="HLODTextureAtlas";atlasMeta["width"]=static_cast<double>(atlasImage.width);atlasMeta["height"]=static_cast<double>(atlasImage.height);
        atlasMeta["encoding"]=kAtlasEncoding;atlasMeta["slot_count"]=static_cast<double>(slots.size());
        Asset atlasAsset;atlasAsset.type=AssetType::Texture;atlasAsset.guid=Guid(atlasGuid);
        addTextChunk(atlasAsset,ChunkMeta,irrcry::core::json::dump(atlasMeta,2),Compression::None);
        addChunk(atlasAsset,ChunkData,atlasBytes,Compression::None);

        irrcry::core::json::Value::Array srcNames;for(const auto&src:sources)srcNames.emplace_back(irrcry::tools::genericPathToUtf8(src.path));
        irrcry::core::json::Value meta(irrcry::core::json::Value::Object{});
        meta["asset_kind"]="HLODProxy";meta["source_count"]=static_cast<double>(sources.size());meta["triangle_count"]=static_cast<double>(triangles);
        meta["bounds_min"]=irrcry::core::json::Value::Array{total.min.x,total.min.y,total.min.z};
        meta["bounds_max"]=irrcry::core::json::Value::Array{total.max.x,total.max.y,total.max.z};
        meta["billboard_imposter_count"]=static_cast<double>(sources.size());meta["atlas_texture_generated"]=true;
        meta["atlas_texture_guid"]=atlasGuid;meta["atlas_texture_asset"]=irrcry::tools::genericPathToUtf8(atlasOutput.filename());
        meta["atlas_width"]=static_cast<double>(atlasImage.width);meta["atlas_height"]=static_cast<double>(atlasImage.height);
        meta["material_atlas_slots"]=std::move(atlasSlots);meta["sources"]=std::move(srcNames);
        Asset proxy;proxy.type=AssetType::Mesh;proxy.guid=Guid(makeGuid(guidSeed));proxy.dependencies.push_back(Guid(atlasGuid));
        addTextChunk(proxy,ChunkMeta,irrcry::core::json::dump(meta,2),Compression::None);
        addTextChunk(proxy,ChunkData,mergedObj,Compression::Zstd);
        addTextChunk(proxy,fourCC('I','M','P','T'),imposterObj,Compression::Zstd);

        if (!output.parent_path().empty()) fs::create_directories(output.parent_path());
        if (!atlasOutput.parent_path().empty()) fs::create_directories(atlasOutput.parent_path());
        std::string error;
        if(!writeEAsset(atlasOutput,atlasAsset,&error))throw std::runtime_error("atlas asset: "+error);
        if(!writeEAsset(output,proxy,&error))throw std::runtime_error("HLOD proxy: "+error);
        std::cout<<"HLOD proxy built: "<<irrcry::tools::pathToUtf8(output)<<"\nAtlas asset: "<<irrcry::tools::pathToUtf8(atlasOutput)<<"\nSources: "<<sources.size()
                 <<"; triangles: "<<triangles<<"; material slots: "<<slots.size()<<"; atlas: "<<atlasImage.width<<'x'<<atlasImage.height<<"\n";
        return 0;
    } catch(const std::exception&e) { std::cerr<<"HLOD baker: "<<e.what()<<"\n";return 1; }
}
