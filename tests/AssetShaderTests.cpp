#include "assets_format/EAsset.h"
#if IRRCRY_TEST_SHADER
#include "shader_lang/ShaderCompiler.h"
#endif
#if IRRCRY_TEST_MATERIAL
#include "material/MaterialGraph.h"
#endif
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
int main(){using namespace irrcry;namespace fs=std::filesystem;auto dir=fs::temp_directory_path()/"irrcry_rev6_asset_tests";fs::remove_all(dir);fs::create_directories(dir);std::string err;
 assetfmt::Asset a;a.type=assetfmt::AssetType::Texture;a.guid=assetfmt::Guid("12345678-1234-4234-9234-123456789abc");a.dependencies.emplace_back("aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee");assetfmt::Chunk c;c.id=assetfmt::ChunkData;c.alignment=16;c.bytes={std::byte{1},std::byte{2},std::byte{3}};a.chunks.push_back(c);assetfmt::Chunk meta;meta.id=assetfmt::ChunkMeta;meta.alignment=8;meta.bytes={std::byte{9},std::byte{8}};a.chunks.push_back(meta);auto assetPath=dir/"test.easset";assert(assetfmt::writeEAsset(assetPath,a,&err));assetfmt::Asset b;assert(assetfmt::readEAsset(assetPath,b,&err));assert(b.guid==a.guid&&b.dependencies==a.dependencies&&b.chunks.size()==2);assert(b.chunks[0].bytes.size()==3&&b.chunks[1].id==assetfmt::ChunkMeta);/* DEPS round-trips through Asset::dependencies, not chunks: rewriting must work. */const auto rewritePath=dir/"rewrite.easset";assert(assetfmt::writeEAsset(rewritePath,b,&err));assetfmt::Asset b2;assert(assetfmt::readEAsset(rewritePath,b2,&err));assert(b2.dependencies==a.dependencies&&b2.chunks.size()==2);
 // New asset-domain IDs are serialized without changing the existing v1 container header.
 for (const auto type : {assetfmt::AssetType::Sprite, assetfmt::AssetType::SpriteAtlas,
                         assetfmt::AssetType::TileSet, assetfmt::AssetType::TileMapLayer,
                         assetfmt::AssetType::ShaderInclude, assetfmt::AssetType::ShadowMesh,
                         assetfmt::AssetType::AudioInteractive, assetfmt::AssetType::DataAsset,
                         assetfmt::AssetType::NavigationPolygon, assetfmt::AssetType::VegetationSet}) {
   assetfmt::Asset typed; typed.type=type;
   typed.guid=assetfmt::Guid("33333333-4444-4555-8666-777777777777");
   assetfmt::Chunk payload; payload.id=assetfmt::ChunkData; payload.bytes={std::byte{0x2a}};
   typed.chunks.push_back(payload);
   const auto typedPath=dir/("typed-"+std::to_string(static_cast<unsigned>(type))+".easset");
   assert(assetfmt::writeEAsset(typedPath,typed,&err));
   assetfmt::Asset typedRead; assert(assetfmt::readEAsset(typedPath,typedRead,&err));
   assert(typedRead.type==type && typedRead.chunks.size()==1 && typedRead.chunks[0].bytes==payload.bytes);
 }
 assetfmt::Asset noDeps;noDeps.type=assetfmt::AssetType::RawFile;noDeps.guid=assetfmt::Guid("22222222-3333-4444-8555-666666666666");noDeps.headerFlags=assetfmt::HasDependencies;assetfmt::Chunk noDepsData;noDepsData.id=assetfmt::ChunkData;noDepsData.bytes={std::byte{7}};noDeps.chunks.push_back(noDepsData);const auto noDepsPath=dir/"no-deps.easset";assert(assetfmt::writeEAsset(noDepsPath,noDeps,&err));assetfmt::Asset noDepsRead;assert(assetfmt::readEAsset(noDepsPath,noDepsRead,&err));assert((noDepsRead.headerFlags&assetfmt::HasDependencies)==0);
 for (const auto codec : {assetfmt::Compression::LZ4, assetfmt::Compression::Zstd}) {
   if (!assetfmt::supportsCompression(codec)) continue;
   assetfmt::Asset compressed; compressed.type=assetfmt::AssetType::RawFile; compressed.guid=assetfmt::Guid(codec==assetfmt::Compression::LZ4?"11111111-2222-4333-8444-555555555555":"66666666-7777-4888-8999-aaaaaaaaaaaa");
   assetfmt::Chunk packed; packed.id=assetfmt::ChunkData; packed.compression=codec; const std::string repetitive(8192,'R'); packed.bytes.resize(repetitive.size()); std::memcpy(packed.bytes.data(),repetitive.data(),repetitive.size()); compressed.chunks.push_back(packed);
   const auto compressedPath=dir/(codec==assetfmt::Compression::LZ4?"lz4.easset":"zstd.easset"); assert(assetfmt::writeEAsset(compressedPath,compressed,&err)); assetfmt::Asset decoded; assert(assetfmt::readEAsset(compressedPath,decoded,&err)); assert(decoded.chunks.size()==1&&decoded.chunks[0].compression==codec&&decoded.chunks[0].bytes==packed.bytes);
 }

 std::vector<assetfmt::EpakSource>sources;assetfmt::EpakSource s1;s1.guid=a.guid;s1.path="Textures/albedo.easset";{std::ifstream f(assetPath,std::ios::binary);std::string raw((std::istreambuf_iterator<char>(f)),{});s1.bytes.resize(raw.size());std::memcpy(s1.bytes.data(),raw.data(),raw.size());}sources.push_back(s1);assetfmt::EpakSource s2;s2.guid=assetfmt::Guid("bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb");s2.path="Scenes/Main.scene";s2.bytes={std::byte{4},std::byte{5}};sources.push_back(s2);auto pakPath=dir/"game.epak";assert(assetfmt::writeEpak(pakPath,sources,&err));assetfmt::Epak pak;assert(assetfmt::readEpak(pakPath,pak,&err));assert(pak.entries.size()==2);auto e=pak.findPath("textures/ALBEDO.EASSET");assert(e);std::vector<std::byte>bytes;assert(pak.read(*e,bytes,&err));assert(bytes==s1.bytes);
 // EPAK parser rejects non-zero reserved fields and overlapping payload ranges.
 auto readFile=[](const fs::path& p){std::ifstream f(p,std::ios::binary);std::string raw((std::istreambuf_iterator<char>(f)),{});return raw;};
 auto writeFile=[](const fs::path& p,const std::string& raw){std::ofstream f(p,std::ios::binary|std::ios::trunc);f.write(raw.data(),static_cast<std::streamsize>(raw.size()));};
 auto u64=[](const std::string& raw,std::size_t off){std::uint64_t v=0;for(unsigned i=0;i<8;++i)v|=std::uint64_t(static_cast<unsigned char>(raw[off+i]))<<(i*8);return v;};
 const auto originalPak=readFile(pakPath);assert(originalPak.size()>=24+2*44);
 auto badReserved=originalPak;badReserved[6]=1;const auto badReservedPath=dir/"bad-reserved.epak";writeFile(badReservedPath,badReserved);assetfmt::Epak rejected;assert(!assetfmt::readEpak(badReservedPath,rejected,&err));
 auto badOverlap=originalPak;const auto indexOffset=static_cast<std::size_t>(u64(originalPak,12));const auto firstPayloadOffset=u64(originalPak,indexOffset+24);for(unsigned i=0;i<8;++i)badOverlap[indexOffset+44+24+i]=static_cast<char>((firstPayloadOffset>>(i*8))&0xffu);const auto badOverlapPath=dir/"bad-overlap.epak";writeFile(badOverlapPath,badOverlap);assert(!assetfmt::readEpak(badOverlapPath,rejected,&err));
#if IRRCRY_TEST_SHADER
 const char*src=R"(shader_type spatial;
render_mode unshaded, cull_disabled;
uniform float speed : hint_range(0.0, 10.0) = 1.0;
uniform vec4 tint_color : source_color = vec4(1.0);
void vertex() { VERTEX.x += speed * TIME; }
void fragment() { ALBEDO = tint_color.rgb; ROUGHNESS = 0.6; }
)";auto sh=shader::compile(src,shader::Target::KeplerGL33);assert(sh.success&&!sh.vertexSource.empty()&&!sh.fragmentSource.empty());assert(sh.vertexSource.find("irrcry_vertex.x += speed * irrcry_time")!=std::string::npos);assert(sh.fragmentSource.find("irrcry_albedo = tint_color.rgb")!=std::string::npos);assert(sh.uniforms.size()==2);const auto wind=shader::compile("shader_type spatial; void vertex(){ VERTEX.x += sin(TIME + WORLD_POSITION.x); } void fragment(){ ALBEDO=vec3(1.0); }",shader::Target::KeplerGL33);assert(wind.success&&wind.vertexSource.find("irrcry_world_position=(irrcry_model*vec4(irrcry_vertex,1.0)).xyz")!=std::string::npos&&wind.vertexSource.find("irrcry_world_position.x")!=std::string::npos);auto old=shader::compile(src,shader::Target::LegacyGL21);assert(old.success&&old.fragmentSource.find("#version 120")!=std::string::npos);auto bad=shader::compile("shader_type unknown;",shader::Target::LegacyGL21);assert(!bad.success);auto commentBad=shader::compile("shader_type spatial; /* missing end",shader::Target::LegacyGL21);assert(!commentBad.success&&commentBad.diagnostic.message=="unterminated block comment");auto dup=shader::compile("shader_type spatial; uniform float x; uniform float x; void fragment(){}",shader::Target::KeplerGL33);assert(!dup.success);auto stageBad=shader::compile("shader_type spatial; void vertex(){ ALBEDO=vec3(1.0); }",shader::Target::KeplerGL33);assert(!stageBad.success);auto hintBad=shader::compile("shader_type spatial; uniform sampler2D x : wrong_hint; void fragment(){}",shader::Target::KeplerGL33);assert(!hintBad.success);auto hintGood=shader::compile("shader_type canvas_item; uniform sampler2D tex : filter_linear_mipmap, repeat_enable; void fragment(){ ALBEDO=texture(tex,UV).rgb; }",shader::Target::LegacyGL21);assert(hintGood.success);
#endif
#if IRRCRY_TEST_MATERIAL
 material::Graph g;material::Node scalar;scalar.id=1;scalar.kind=material::NodeKind::Parameter;scalar.parameterName="roughness";scalar.type.name="float";scalar.value={0.45f};assert(g.addNode(scalar));material::Node color;color.id=2;color.kind=material::NodeKind::Vector3;color.value={0.2f,0.5f,0.8f};assert(g.addNode(color));material::Node output;output.id=3;output.kind=material::NodeKind::Output;assert(g.addNode(output));g.outputNode=3;assert(g.connect({1,3,"Roughness"},&err));assert(g.connect({2,3,"BaseColor"},&err));material::Compiler mc;auto cm=mc.compile(g,shader::Target::KeplerGL33);assert(cm.shader.success&&cm.cacheKey!=0); auto featureGraph=g;featureGraph.blendMode=material::BlendMode::Additive;featureGraph.shadingModel=material::ShadingModel::Unlit;featureGraph.doubleSided=true;auto featureMaterial=mc.compile(featureGraph,shader::Target::KeplerGL33);assert(featureMaterial.shader.success);assert(featureMaterial.shader.renderModes=="blend_add,unshaded,cull_disabled");auto graphJson=material::serializeGraphJson(g);material::Graph parsedGraph;std::string graphError;assert(material::parseGraphJson(graphJson,parsedGraph,&graphError));assert(parsedGraph.nodes.size()==g.nodes.size()&&parsedGraph.outputNode==g.outputNode);material::MaterialBinding binding;binding.setBase(cm);material::Instance instance;instance.parent=assetfmt::Guid("12345678-1234-4234-9234-123456789abc");material::Parameter roughness;roughness.name="roughness";roughness.type="float";roughness.value={0.25f};instance.overrides.emplace(roughness.name,roughness);assert(binding.apply(instance,&err));assert(binding.values().at("roughness").value[0]==0.25f);const auto instanceJson=material::serializeInstanceJson(instance);material::Instance decodedInstance;assert(material::parseInstanceJson(instanceJson,decodedInstance,&err));assert(decodedInstance.parent==instance.parent&&decodedInstance.overrides.at("roughness").value[0]==0.25f);const auto instancePath=dir/"roughness.ematinst.easset";const auto instanceGuid=assetfmt::Guid("99999999-8888-4777-8666-555555555555");assert(material::saveInstanceAsset(instancePath,instanceGuid,instance,&err));material::Instance fileInstance;assetfmt::Guid fileGuid;assert(material::loadInstanceAsset(instancePath,fileInstance,&fileGuid,&err));assert(fileGuid==instanceGuid&&fileInstance.parent==instance.parent&&fileInstance.overrides.size()==1);
#endif
 fs::remove_all(dir);return 0;}
