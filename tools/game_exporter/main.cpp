#include "assets_format/EAsset.h"
#include "assets/AssetDatabase.h"
#include "build/BuildPipeline.h"
#include "plugins/DynamicGamePluginLoader.h"
#include "plugins/PluginRuntime.h"
#include "core/Json.h"
#include "core/Sha256.h"
#include "graph/GraphCompiler.h"
#include "graph/GraphSerializer.h"
#include "project/ProjectFile.h"
#include "../common/ToolArgs.h"
#if IRRCRY_EXPORT_PREFABS
#include "prefab/PrefabSystem.h"
#endif
#if IRRCRY_EXPORT_OPEN_WORLD
#include "streaming/WorldManifest.h"
#endif
#if IRRCRY_EXPORT_MATERIAL_COMPILER
#include "material/MaterialGraph.h"
#endif
#if IRRCRY_EXPORT_SHADER_COMPILER
#include "shader_lang/ShaderCompiler.h"
#include "shader_lang/ShaderIncludes.h"
#endif
#if IRRCRY_EXPORT_ECLASS_CODEGEN
#include "scripting/EClass.h"
#endif
#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <map>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_set>
#include <sstream>
#include <unordered_map>
#ifdef _WIN32
#  define NOMINMAX
#  include <windows.h>
#else
#  include <cerrno>
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#endif

namespace fs=std::filesystem;
namespace {
using namespace irrcry;
using tools::pathFromUtf8;
struct Options {
    fs::path project, output{"export"}, runtime;
    std::string mode{"shipping"}, profile{"legacy"}, target{"legacy_gl21"}, platform{"host"};
    bool runSmoke{true};
};
struct ProjectData {
    std::string name, version, start, worldManifest;
    std::vector<project::BuildScene> scenes;
    std::vector<std::pair<std::string, assetfmt::AssetType>> files;
    std::unordered_map<std::string, assetfmt::Guid> guids;
    std::unordered_map<std::string, std::string> guidPaths;
    std::set<std::string> explicitGuidPaths;
};
std::string lower(std::string s){for(char&c:s)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));return s;}
std::string readText(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("cannot open: "+tools::pathToUtf8(p));return{std::istreambuf_iterator<char>(f),{}};}
std::vector<std::byte> readBytes(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("cannot open: "+tools::pathToUtf8(p));std::string s((std::istreambuf_iterator<char>(f)),{});std::vector<std::byte>b(s.size());if(!s.empty())std::memcpy(b.data(),s.data(),s.size());return b;}
bool inside(const fs::path&root,const fs::path&p){auto ri=root.begin(),pi=p.begin();for(;ri!=root.end();++ri,++pi)if(pi==p.end()||*ri!=*pi)return false;return true;}
std::vector<std::string> strings(const core::json::Value*v){std::vector<std::string>o;if(v&&v->isArray())for(const auto&x:v->array())if(x.isString())o.push_back(x.string());return o;}
assetfmt::AssetType inferType(const fs::path&p,assetfmt::AssetType requested){auto e=lower(p.extension().string());if(e==".ematinst")return assetfmt::AssetType::MaterialInstance;if(requested!=assetfmt::AssetType::Unknown)return requested;if(e==".png"||e==".jpg"||e==".jpeg"||e==".dds"||e==".ktx2")return assetfmt::AssetType::Texture;if(e==".obj"||e==".fbx"||e==".gltf"||e==".glb")return assetfmt::AssetType::Mesh;if(e==".wav"||e==".ogg"||e==".mp3")return assetfmt::AssetType::Audio;if(e==".eshader")return assetfmt::AssetType::Shader;if(e==".eprefab")return assetfmt::AssetType::Prefab;if(e==".emat")return assetfmt::AssetType::Material;if(e==".xml"||e==".icgr")return assetfmt::AssetType::Graph;if(e==".elevel"||e==".elbin"||e==".scene"||e==".crylevel")return assetfmt::AssetType::Scene;return assetfmt::AssetType::RawFile;}
ProjectData loadProject(const fs::path&p){ProjectData d;const fs::path root=p.parent_path();if(lower(p.extension().string())==".eproj"){project::Project x;project::Diagnostic e;if(!project::load(p,x,&e))throw std::runtime_error(".eproj validation error: "+e.message);d.name=x.name;d.version=x.version;d.start=x.startScene;d.worldManifest=x.worldManifest;d.scenes=x.scenes;for(const auto& scene:x.scenes)if(scene.enabled)d.files.emplace_back(scene.path,assetfmt::AssetType::Scene);for(const auto&a:x.assets){d.files.emplace_back(a.path,a.type);if(!a.guid.isZero()){d.guids.emplace(a.path,a.guid);d.explicitGuidPaths.insert(a.path);}}for(const auto&a:x.materialFiles)d.files.emplace_back(a,assetfmt::AssetType::Unknown);for(const auto&a:x.inputMaps)d.files.emplace_back(a,assetfmt::AssetType::InputActions);}else{auto j=core::json::Parser(readText(p)).parse();if(!j.isObject())throw std::runtime_error("manifest root must be a JSON object");if(!core::json::asString(j.get("name"),d.name)||!core::json::asString(j.get("version"),d.version))throw std::runtime_error("manifest requires name and version");if(!core::json::asString(j.get("start_scene"),d.start))core::json::asString(j.get("startScene"),d.start);if(!core::json::asString(j.get("world_manifest"),d.worldManifest))core::json::asString(j.get("worldManifest"),d.worldManifest);if(const auto* settings=j.get("settings");settings&&settings->isObject())core::json::asString(settings->get("worldManifest"),d.worldManifest);for(const auto&s:strings(j.get("assets")))d.files.emplace_back(s,assetfmt::AssetType::Unknown);if(auto pa=j.get("project_assets");pa&&pa->isArray())for(const auto&v:pa->array()){std::string path,guid;if(core::json::asString(v.get("path"),path)){d.files.emplace_back(path,assetfmt::AssetType::Unknown);if(core::json::asString(v.get("guid"),guid)){d.guids.emplace(path,assetfmt::Guid(guid));d.explicitGuidPaths.insert(path);}}}if(!d.start.empty()){d.scenes.push_back({d.start,true});}}
 if(d.name.empty()||d.version.empty()||d.start.empty())throw std::runtime_error("project requires name, version and start scene");
 if(std::none_of(d.files.begin(),d.files.end(),[&](const auto&f){return f.first==d.start;}))d.files.emplace_back(d.start,assetfmt::AssetType::Scene);
 std::sort(d.files.begin(),d.files.end(),[](const auto&a,const auto&b){return a.first<b.first;});
 d.files.erase(std::unique(d.files.begin(),d.files.end(),[](const auto&a,const auto&b){return a.first==b.first;}),d.files.end());
 for (const auto& [path, type] : d.files) {
     (void)type;
     auto it = d.guids.find(path);
     if (it == d.guids.end()) it = d.guids.emplace(path, assetfmt::Guid("asset:" + path)).first;
     d.guidPaths.emplace(it->second.toString(), path);
 }
 return d;
}
std::vector<std::byte> compileGraph(const fs::path&p){graph::Graph g;std::string e;if(!graph::GraphSerializer::loadFromFile(tools::pathToUtf8(p),g,&e))throw std::runtime_error("graph XML parse failed: "+e);std::vector<std::uint8_t>b;if(!graph::GraphCompiler::compile(g,b,&e))throw std::runtime_error("graph compile failed: "+e);std::vector<std::byte>o(b.size());if(!b.empty())std::memcpy(o.data(),b.data(),b.size());return o;}
std::string assetTypeName(assetfmt::AssetType t){switch(t){case assetfmt::AssetType::Mesh:return"Mesh";case assetfmt::AssetType::Texture:return"Texture";case assetfmt::AssetType::Material:return"Material";case assetfmt::AssetType::MaterialInstance:return"MaterialInstance";case assetfmt::AssetType::Shader:return"Shader";case assetfmt::AssetType::ShaderCache:return"ShaderCache";case assetfmt::AssetType::Scene:return"Scene";case assetfmt::AssetType::Graph:return"Graph";case assetfmt::AssetType::InputActions:return"InputActions";case assetfmt::AssetType::UILayout:return"UILayout";case assetfmt::AssetType::Prefab:return"Prefab";default:return"RawFile";}}
assetfmt::EpakSource cookAsset(const fs::path&root,const std::string&relative,assetfmt::AssetType requested,const std::unordered_map<std::string,assetfmt::Guid>&guidMap,const std::string&target,std::vector<assetfmt::Guid>*dependencies=nullptr){fs::path rel=pathFromUtf8(relative);if(rel.is_absolute()||rel.has_root_name())throw std::runtime_error("absolute asset path rejected: "+relative);for(const auto&part:rel)if(part=="..")throw std::runtime_error("path traversal rejected: "+relative);const auto rootReal=fs::weakly_canonical(root),file=fs::weakly_canonical(root/rel);if(!inside(rootReal,file))throw std::runtime_error("asset resolves outside project root: "+relative);if(!fs::is_regular_file(file))throw std::runtime_error("missing referenced asset: "+relative);assetfmt::Asset asset;std::string err;const bool isContainer=lower(file.extension().string())==".easset";if(isContainer){if(!assetfmt::readEAsset(file,asset,&err))throw std::runtime_error("invalid .easset "+relative+": "+err);auto expected=guidMap.find(relative);if(expected!=guidMap.end()&&expected->second!=asset.guid)throw std::runtime_error(".eproj GUID does not match embedded EAsset GUID: "+relative);}else{asset.type=inferType(file,requested);auto gi=guidMap.find(relative);asset.guid=gi==guidMap.end()?assetfmt::Guid("asset:"+tools::genericPathToUtf8(rel)):gi->second;auto ext=lower(file.extension().string());std::vector<std::byte>payload;
#if IRRCRY_EXPORT_PREFABS
 if(ext==".eprefab"){
     prefab::PrefabDefinition definition; prefab::Diagnostic diagnostic;
     if(!prefab::load(file,definition,&diagnostic))throw std::runtime_error(".eprefab validation error "+relative+": "+diagnostic.message);
     const auto embeddedGuid=assetfmt::Guid(definition.guid);
     const auto expected=guidMap.find(relative);
     if(expected!=guidMap.end()&&expected->second!=embeddedGuid)throw std::runtime_error(".eproj GUID does not match embedded prefab GUID: "+relative);
     asset.guid=embeddedGuid; asset.type=assetfmt::AssetType::Prefab;
     const auto addPrefabDependency = [&](const std::string& guid) {
         if (guid.empty()) return;
         const assetfmt::Guid dependency(guid);
         if (std::find(asset.dependencies.begin(), asset.dependencies.end(), dependency) == asset.dependencies.end())
             asset.dependencies.push_back(dependency);
     };
     addPrefabDependency(definition.basePrefabGuid);
     for (const auto& nested : definition.nestedPrefabs) addPrefabDependency(nested.prefabGuid);
     payload=readBytes(file);
 }else
#endif
#if IRRCRY_EXPORT_SHADER_COMPILER
 if(ext==".eshader"){
     shader::IncludeOptions includeOptions; includeOptions.allowedRoot = root;
     const auto expanded = shader::preprocessFile(file, includeOptions);
     if(!expanded.success) throw std::runtime_error(".eshader include error " + tools::pathToUtf8(expanded.diagnostic.file) + ":" + std::to_string(expanded.diagnostic.line) + ": " + expanded.diagnostic.message);
     const auto compiled=shader::compile(expanded.source,target=="legacy_gl21"?shader::Target::LegacyGL21:(target=="nvidia_kepler_gl33"?shader::Target::KeplerGL33Nvidia:shader::Target::KeplerGL33));
     if(!compiled.success)throw std::runtime_error(".eshader compile error "+relative+":"+std::to_string(compiled.diagnostic.line)+":"+std::to_string(compiled.diagnostic.column)+": "+compiled.diagnostic.message);
     std::string code=compiled.vertexSource+"\n/* FRAGMENT STAGE */\n"+compiled.fragmentSource;payload.resize(code.size());std::memcpy(payload.data(),code.data(),code.size());asset.type=assetfmt::AssetType::ShaderCache;
 }else
#endif
#if IRRCRY_EXPORT_MATERIAL_COMPILER
 if(ext==".emat"){material::Graph graph;std::string graphError;if(!material::loadGraphJson(file,graph,&graphError))throw std::runtime_error(".emat parse error "+relative+": "+graphError);material::Compiler compiler;auto compiled=compiler.compile(graph,target=="legacy_gl21"?shader::Target::LegacyGL21:(target=="nvidia_kepler_gl33"?shader::Target::KeplerGL33Nvidia:shader::Target::KeplerGL33));if(!compiled.shader.success)throw std::runtime_error(".emat compile error "+relative+": "+(compiled.diagnostics.empty()?std::string("unknown error"):compiled.diagnostics.front()));std::string code=compiled.shader.vertexSource+"\n/* FRAGMENT STAGE */\n"+compiled.shader.fragmentSource;payload.resize(code.size());std::memcpy(payload.data(),code.data(),code.size());asset.type=assetfmt::AssetType::Material;}else if(ext==".ematinst"){material::Instance instance;std::string instanceError;if(!material::parseInstanceJson(readText(file),instance,&instanceError))throw std::runtime_error(".ematinst parse error "+relative+": "+instanceError);asset.type=assetfmt::AssetType::MaterialInstance;asset.dependencies.push_back(instance.parent);const auto json=material::serializeInstanceJson(instance);payload.resize(json.size());std::memcpy(payload.data(),json.data(),json.size());}else
#endif
 if(ext==".graph.xml"||ext==".flow.xml"){
     payload=compileGraph(file);asset.type=assetfmt::AssetType::Graph;
 } else {
     payload=readBytes(file);
 }
 assetfmt::Chunk meta;meta.id=assetfmt::ChunkMeta;const std::string metaText="source="+tools::genericPathToUtf8(rel)+"\ntype="+assetTypeName(asset.type);meta.bytes.resize(metaText.size());std::memcpy(meta.bytes.data(),metaText.data(),metaText.size());asset.chunks.push_back(std::move(meta));assetfmt::Chunk data;data.id=asset.type==assetfmt::AssetType::Graph?assetfmt::fourCC('I','C','G','R'):(asset.type==assetfmt::AssetType::Material||asset.type==assetfmt::AssetType::ShaderCache?assetfmt::ChunkShader:assetfmt::ChunkData);data.alignment=16;data.bytes=std::move(payload);
 // Rev. 7 dual codec policy: hot streaming payloads favor fast LZ4 decompression;
 // cold/less latency-sensitive payloads favor Zstd. Raw fallback is deterministic
 // when the optional codec is unavailable at configure time.
 const bool hotAsset = asset.type==assetfmt::AssetType::Mesh || asset.type==assetfmt::AssetType::Texture || asset.type==assetfmt::AssetType::Audio;
 const auto preferredCodec = hotAsset ? assetfmt::Compression::LZ4 : assetfmt::Compression::Zstd;
 if (assetfmt::supportsCompression(preferredCodec)) data.compression = preferredCodec;
 asset.chunks.push_back(std::move(data));}
 if (dependencies) *dependencies = asset.dependencies;
 auto temp=fs::temp_directory_path()/("irrcry-cook-"+asset.guid.toString()+".easset");if(!assetfmt::writeEAsset(temp,asset,&err))throw std::runtime_error("cannot cook asset "+relative+": "+err);auto bytes=readBytes(temp);fs::remove(temp);assetfmt::EpakSource out;out.guid=asset.guid;out.path="assets/"+tools::genericPathToUtf8(rel);out.bytes=std::move(bytes);return out;}
void discoverEAssetDependencies(const fs::path& root, ProjectData& project) {
    const std::set<std::string> excluded{".git", "build", ".autosave", "node_modules", ".cache", "export", "exports"};
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    for (; it != end; it.increment(ec)) {
        if (ec) { ec.clear(); continue; }
        if (it->is_directory(ec)) {
            const auto name = lower(tools::pathToUtf8(it->path().filename()));
            if (excluded.contains(name)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        const auto extension = lower(tools::pathToUtf8(it->path().extension()));
        if (extension != ".easset" && extension != ".eprefab") continue;
        const auto canonical = fs::weakly_canonical(it->path(), ec);
        if (ec || !inside(root, canonical)) { ec.clear(); continue; }
        const auto relative = tools::genericPathToUtf8(fs::relative(canonical, root, ec));
        if (ec) { ec.clear(); continue; }
        assetfmt::Guid guid;
        if (extension == ".easset") {
            assetfmt::Asset asset;
            std::string error;
            if (!assetfmt::readEAsset(canonical, asset, &error))
                throw std::runtime_error("invalid discovered .easset " + tools::pathToUtf8(canonical) + ": " + error);
            guid = asset.guid;
        } else {
#if IRRCRY_EXPORT_PREFABS
            prefab::PrefabDefinition definition; prefab::Diagnostic diagnostic;
            if (!prefab::load(canonical, definition, &diagnostic))
                throw std::runtime_error("invalid discovered .eprefab " + tools::pathToUtf8(canonical) + ": " + diagnostic.message);
            guid = assetfmt::Guid(definition.guid);
            project.files.emplace_back(relative, assetfmt::AssetType::Prefab);
#else
            throw std::runtime_error("project contains .eprefab assets but prefab export support is disabled: " + relative);
#endif
        }
        const auto key = guid.toString();
        const auto existing = project.guidPaths.find(key);
        if (existing != project.guidPaths.end() && existing->second != relative)
            throw std::runtime_error("ambiguous asset GUID " + key + " in " + existing->second + " and " + relative);
        project.guidPaths[key] = relative;
        project.guids[relative] = guid;
    }
}

void put16(std::ostream&o,std::uint16_t v){char b[2]{char(v),char(v>>8)};o.write(b,2);}void put32(std::ostream&o,std::uint32_t v){char b[4]{char(v),char(v>>8),char(v>>16),char(v>>24)};o.write(b,4);}
struct ZipItem{std::string name;std::vector<std::byte>bytes;};
bool writeZipStore(const fs::path&p,const std::vector<ZipItem>&items,std::string&err){try{if(items.size()>65535)throw std::runtime_error("ZIP32 entry count limit exceeded");struct CD{std::string name;std::uint32_t crc,size,offset;};std::ofstream f(p,std::ios::binary|std::ios::trunc);if(!f)throw std::runtime_error("cannot create ZIP");std::vector<CD>cd;for(const auto&i:items){if(i.bytes.size()>0xffffffffu||f.tellp()>0xffffffff)throw std::runtime_error("ZIP32 size limit exceeded");CD c{i.name,assetfmt::crc32(i.bytes),static_cast<std::uint32_t>(i.bytes.size()),static_cast<std::uint32_t>(f.tellp())};put32(f,0x04034b50);put16(f,20);put16(f,0x0800);put16(f,0);put16(f,0);put16(f,0);put32(f,c.crc);put32(f,c.size);put32(f,c.size);put16(f,static_cast<std::uint16_t>(c.name.size()));put16(f,0);f.write(c.name.data(),static_cast<std::streamsize>(c.name.size()));if(c.size)f.write(reinterpret_cast<const char*>(i.bytes.data()),c.size);cd.push_back(std::move(c));}const auto cdOffset=static_cast<std::uint32_t>(f.tellp());for(const auto&c:cd){put32(f,0x02014b50);put16(f,20);put16(f,20);put16(f,0x0800);put16(f,0);put16(f,0);put16(f,0);put32(f,c.crc);put32(f,c.size);put32(f,c.size);put16(f,static_cast<std::uint16_t>(c.name.size()));put16(f,0);put16(f,0);put16(f,0);put16(f,0);put32(f,0);put32(f,c.offset);f.write(c.name.data(),static_cast<std::streamsize>(c.name.size()));}const auto cdSize=static_cast<std::uint32_t>(f.tellp())-cdOffset;put32(f,0x06054b50);put16(f,0);put16(f,0);put16(f,static_cast<std::uint16_t>(cd.size()));put16(f,static_cast<std::uint16_t>(cd.size()));put32(f,cdSize);put32(f,cdOffset);put16(f,0);f.flush();if(!f)throw std::runtime_error("ZIP write failed");return true;}catch(const std::exception&e){err=e.what();return false;}}
#ifdef _WIN32
std::wstring quoteWindowsArgument(const std::wstring& value) {
    std::wstring result = L"\"";
    std::size_t slashes = 0;
    for (wchar_t ch : value) {
        if (ch == L'\\') { ++slashes; continue; }
        if (ch == L'\"') {
            result.append(slashes * 2 + 1, L'\\');
            result.push_back(L'\"');
        } else {
            result.append(slashes, L'\\');
            result.push_back(ch);
        }
        slashes = 0;
    }
    result.append(slashes * 2, L'\\');
    result.push_back(L'\"');
    return result;
}

std::wstring pathWide(const fs::path& path) { return path.native(); }
#endif

int runRuntimeSmoke(const fs::path& executable, const fs::path& manifest, const fs::path& package,
                    std::string& diagnostic) {
#ifdef _WIN32
    std::wstring command = quoteWindowsArgument(pathWide(executable)) + L" --manifest " +
        quoteWindowsArgument(pathWide(manifest)) + L" --package " +
        quoteWindowsArgument(pathWide(package)) + L" --smoke-test";
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');
    STARTUPINFOW startup{}; startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    const auto workingDirectory = pathWide(manifest.parent_path());
    if (!CreateProcessW(pathWide(executable).c_str(), mutableCommand.data(), nullptr, nullptr, FALSE,
                        CREATE_UNICODE_ENVIRONMENT, nullptr, workingDirectory.c_str(), &startup, &process)) {
        diagnostic = "CreateProcessW failed (Win32 error " + std::to_string(GetLastError()) +
            ") while launching standalone runtime: " + tools::pathToUtf8(executable);
        return -1;
    }
    CloseHandle(process.hThread);
    const DWORD waitResult = WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exitCode = 0;
    const bool gotExitCode = GetExitCodeProcess(process.hProcess, &exitCode) != FALSE;
    CloseHandle(process.hProcess);
    if (waitResult != WAIT_OBJECT_0 || !gotExitCode) {
        diagnostic = "could not collect standalone runtime process result (Win32 error " +
            std::to_string(GetLastError()) + ")";
        return -1;
    }
    return static_cast<int>(exitCode);
#else
    const pid_t child = fork();
    if (child < 0) { diagnostic = "fork failed: " + std::string(std::strerror(errno)); return -1; }
    if (child == 0) {
        const auto exe = tools::pathToUtf8(executable), man = tools::pathToUtf8(manifest), pak = tools::pathToUtf8(package);
        execl(exe.c_str(), exe.c_str(), "--manifest", man.c_str(), "--package", pak.c_str(), "--smoke-test", (char*)nullptr);
        _exit(127);
    }
    int status = 0;
    while (waitpid(child, &status, 0) < 0) {
        if (errno == EINTR) continue;
        diagnostic = "waitpid failed: " + std::string(std::strerror(errno)); return -1;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) { diagnostic = "runtime terminated by signal " + std::to_string(WTERMSIG(status)); return 128 + WTERMSIG(status); }
    diagnostic = "runtime ended unexpectedly";
    return -1;
#endif
}

bool skippedSourceDirectory(const fs::path& relative) {
    for (const auto& component : relative) {
        const auto name = tools::pathToUtf8(component);
        if (name == ".git" || name == ".vs" || name == ".idea" || name == "out" ||
            name == "CMakeFiles" || name == "Testing" || name == ".autosave" ||
            name == "node_modules" || name == "__pycache__") return true;
        if (name == "build" || name.rfind("build-", 0) == 0 || name.rfind("build_", 0) == 0) return true;
    }
    return false;
}

void copyEditableTree(const fs::path& source, const fs::path& destination) {
    if (!fs::is_directory(source)) return;
    fs::create_directories(destination);
    for (fs::recursive_directory_iterator it(source), end; it != end; ++it) {
        const auto relative = fs::relative(it->path(), source);
        if (skippedSourceDirectory(relative)) {
            if (it->is_directory()) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file()) continue;
        const auto target = destination / relative;
        fs::create_directories(target.parent_path());
        fs::copy_file(it->path(), target, fs::copy_options::overwrite_existing);
    }
}

void exportEditableVisualStudioProject(const fs::path& engineSource, const fs::path& gameRoot,
                                       const fs::path& destination, std::string_view platform,
                                       std::string_view profile) {
    if (engineSource.empty() || !fs::exists(engineSource / "CMakeLists.txt"))
        throw std::runtime_error("editable-vs mode requires a source build containing CMakeLists.txt");
    const auto engineDest = destination / "Engine";
    const auto gameDest = destination / "GameProject";
    copyEditableTree(engineSource, engineDest);
    copyEditableTree(gameRoot, gameDest);
    std::ofstream readme(destination / "README_EDITABLE_VS.md", std::ios::binary | std::ios::trunc);
    if (!readme) throw std::runtime_error("cannot write editable Visual Studio export README");
    readme << "# IrrCry Editor — editable Visual Studio export\n\n"
           << "This package contains the editable engine source under `Engine/` and the game project under `GameProject/`.\n\n"
           << "## Windows / Visual Studio\n\n"
           << "- Visual Studio 2022: open `Engine/CMakeLists.txt` or select preset `windows-vs2022-editor-release-legacy`.\n"
           << "- Visual Studio 2026: select `windows-vs2026-editor-release-legacy`; this preset needs CMake 4.2 or newer.\n"
           << "- Set Qt6 and Irrlicht SDK locations in `CMakeUserPresets.json` or the CMake cache; this file is local and is not included.\n\n"
           << "## Linux / macOS\n\n"
           << "Linux uses the Visual Studio C++ Linux workload with a configured SSH/WSL toolchain, or the provided CMake cross preset with explicit compilers/sysroot.\n"
           << "macOS requires a remote macOS host with Xcode/Clang and a valid macOS SDK; Windows alone does not provide the Apple SDK.\n\n"
           << "## Export metadata\n\n"
           << "Requested platform: `" << platform << "`\n\n"
           << "CPU profile: `" << profile << "`\n\n"
           << "This is editable source, not a claim that a foreign-platform binary has already been compiled. Reconfigure and build on the selected target/toolchain.\n";
    if (!readme) throw std::runtime_error("failed writing editable Visual Studio export README");
}

bool smokeTest(const assetfmt::Epak&pak,const std::string&start,std::string&err){auto*e=pak.findPath(start);if(!e){err="start scene missing from EPAK";return false;}std::vector<std::byte>b;if(!pak.read(*e,b,&err))return false;if(b.size()<4||std::to_integer<char>(b[0])!='E'||std::to_integer<char>(b[1])!='A'||std::to_integer<char>(b[2])!='S'||std::to_integer<char>(b[3])!='T'){err="start scene is not an EAsset";return false;}return true;}
struct EClassArtifact final {
#if IRRCRY_EXPORT_ECLASS_CODEGEN
    scripting::ScriptClassDefinition definition;
#endif
    fs::path sourceFile;
    fs::path luaFile;
    fs::path headerFile;
    fs::path sourceCppFile;
    assetfmt::Guid packagedGuid{};
    std::string packagePath;
};

struct ExportPluginPackage final {
    plugins::PluginManifest manifest;
    fs::path manifestPath;
    fs::path packageRoot;
    fs::path modulePath;
    std::vector<fs::path> packageFiles;
};

struct ExportBuildState final {
    Options options;
    fs::path projectFile;
    fs::path projectRoot;
    fs::path outputRoot;
    fs::path runtimeOutput;
    ProjectData project;
    std::vector<EClassArtifact> eclasses;
    std::vector<ExportPluginPackage> plugins;
    std::vector<fs::path> cookInputs;
    std::vector<fs::path> codegenOutputs;
    std::vector<std::string> customStepIds;
    std::string pluginCacheIdentity;
    std::string startAssetPath;
};

class LambdaBuildStep final : public build::IBuildStep {
public:
    using PathList = std::function<std::vector<fs::path>(const build::BuildContext&)>;
    using Execute = std::function<void(const build::BuildContext&)>;
    LambdaBuildStep(std::string id, build::BuildPhase phase, std::vector<std::string> dependencies,
                    PathList inputs, PathList outputs, Execute execute, std::string version = "1")
        : id_(std::move(id)), phase_(phase), dependencies_(std::move(dependencies)),
          inputs_(std::move(inputs)), outputs_(std::move(outputs)), execute_(std::move(execute)),
          version_(std::move(version)) {}
    std::string id() const override { return id_; }
    std::string version() const override { return version_; }
    build::BuildPhase phase() const noexcept override { return phase_; }
    std::vector<std::string> dependencies() const override { return dependencies_; }
    std::vector<fs::path> inputs(const build::BuildContext& context) const override {
        return inputs_ ? inputs_(context) : std::vector<fs::path>{};
    }
    std::vector<fs::path> outputs(const build::BuildContext& context) const override {
        return outputs_ ? outputs_(context) : std::vector<fs::path>{};
    }
    build::StepExecution execute(const build::BuildContext& context) override {
        build::StepExecution result;
        try {
            execute_(context);
        } catch (const std::exception& exception) {
            result.success = false;
            result.diagnostics.push_back({build::DiagnosticSeverity::Error, id_, exception.what(), {}, 0, 0});
        } catch (...) {
            result.success = false;
            result.diagnostics.push_back({build::DiagnosticSeverity::Error, id_, "unknown exception in exporter build step", {}, 0, 0});
        }
        return result;
    }
private:
    std::string id_;
    build::BuildPhase phase_;
    std::vector<std::string> dependencies_;
    PathList inputs_;
    PathList outputs_;
    Execute execute_;
    std::string version_;
};

void writeTextFile(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    const fs::path temporary = path.string() + ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("cannot create build output: " + tools::pathToUtf8(temporary));
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
        output.flush();
        if (!output) throw std::runtime_error("cannot write build output: " + tools::pathToUtf8(temporary));
    }
    std::error_code ec;
    fs::rename(temporary, path, ec);
    if (ec) {
        fs::remove(path, ec);
        ec.clear();
        fs::rename(temporary, path, ec);
    }
    if (ec) throw std::runtime_error("cannot atomically publish build output " + tools::pathToUtf8(path) + ": " + ec.message());
}

std::string safeIdentifier(std::string value) {
    for (char& ch : value) {
        const auto c = static_cast<unsigned char>(ch);
        if (!(std::isalnum(c) || ch == '_' || ch == '-')) ch = '_';
    }
    if (value.empty()) value = "GeneratedClass";
    return value;
}

void preserveBuildCacheAndCleanDistribution(const fs::path& outputRoot) {
    fs::create_directories(outputRoot);
    std::error_code ec;
    for (fs::directory_iterator it(outputRoot, fs::directory_options::skip_permission_denied, ec), end;
         it != end; it.increment(ec)) {
        if (ec) throw std::runtime_error("cannot enumerate old export directory: " + ec.message());
        const auto name = it->path().filename();
        if (name == ".irrcry" || name == ".irrcry-pipeline") continue;
        fs::remove_all(it->path(), ec);
        if (ec) throw std::runtime_error("cannot clean stale export output " + tools::pathToUtf8(it->path()) + ": " + ec.message());
    }
}

void updateProjectGuidsFromDatabase(ExportBuildState& state) {
    assets::AssetDatabase database(state.projectRoot);
    assets::AssetDatabaseDiagnostic diagnostic;
    if (!database.open(&diagnostic)) throw std::runtime_error("Asset GUID registry open failed: " + diagnostic.message);

    // Seed a new registry from GUIDs explicitly stored in .eproj. Existing
    // registry values are authoritative and mismatches are rejected rather than
    // silently changing the meaning of GUID references.
    for (const auto& path : state.project.explicitGuidPaths) {
        const auto requested = state.project.guids.find(path);
        if (requested == state.project.guids.end()) continue;
        if (const auto* existing = database.findByPath(path)) {
            if (existing->guid != requested->second)
                throw std::runtime_error("project GUID differs from the central AssetRegistry for '" + path + "': " +
                    requested->second.toString() + " != " + existing->guid.toString());
        } else {
            const auto type = std::find_if(state.project.files.begin(), state.project.files.end(),
                [&](const auto& item) { return item.first == path; });
            const auto assetType = type == state.project.files.end() ? assetfmt::AssetType::Unknown : type->second;
            if (!database.registerAsset(path, assetType, requested->second, &diagnostic)) {
                // Embedded-GUID containers are seeded from their contents by refresh().
                const auto ext = lower(pathFromUtf8(path).extension().string());
                if (ext != ".easset" && ext != ".eprefab")
                    throw std::runtime_error("cannot seed central AssetRegistry for '" + path + "': " + diagnostic.message);
            }
        }
    }
    if (!database.refresh(&diagnostic)) throw std::runtime_error("Asset GUID registry refresh failed: " + diagnostic.message);
    if (!database.save(&diagnostic)) throw std::runtime_error("Asset GUID registry save failed: " + diagnostic.message);

    // Every project asset now uses exactly the same persistent GUID that the
    // Asset Browser uses. This also repairs legacy path-hash GUID placeholders.
    for (auto& [path, type] : state.project.files) {
        (void)type;
        if (const auto* record = database.findByPath(path)) {
            const auto explicitIt = state.project.explicitGuidPaths.find(path);
            if (explicitIt != state.project.explicitGuidPaths.end() && state.project.guids[path] != record->guid)
                throw std::runtime_error("embedded or registered GUID differs from .eproj for asset '" + path + "'");
            state.project.guids.insert_or_assign(path, record->guid);
        }
    }
    state.project.guidPaths.clear();
    for (const auto& record : database.records()) {
        const auto [it, inserted] = state.project.guidPaths.emplace(record.guid.toString(), record.relativePath);
        if (!inserted && it->second != record.relativePath)
            throw std::runtime_error("central AssetRegistry duplicate GUID " + record.guid.toString());
    }

    // Graph classes are valid project resources even in older .eproj files that
    // predate their explicit asset-list field.
    for (const auto& record : database.records()) {
        if (lower(pathFromUtf8(record.relativePath).extension().string()) == ".eclass") {
            const bool exists = std::any_of(state.project.files.begin(), state.project.files.end(),
                [&](const auto& item) { return item.first == record.relativePath; });
            if (!exists) state.project.files.emplace_back(record.relativePath, assetfmt::AssetType::RawFile);
            state.project.guids.insert_or_assign(record.relativePath, record.guid);
        }
    }
    std::sort(state.project.files.begin(), state.project.files.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    state.project.files.erase(std::unique(state.project.files.begin(), state.project.files.end(),
        [](const auto& a, const auto& b) { return a.first == b.first; }), state.project.files.end());
    discoverEAssetDependencies(state.projectRoot, state.project);
    // Re-check all manifest references against the now authoritative registry.
    for (const auto& [path, type] : state.project.files) {
        (void)type;
        if (const auto* record = database.findByPath(path)) state.project.guids.insert_or_assign(path, record->guid);
    }
    state.project.guidPaths.clear();
    for (const auto& record : database.records()) state.project.guidPaths.emplace(record.guid.toString(), record.relativePath);
    for (const auto& [path, guid] : state.project.guids) state.project.guidPaths.insert_or_assign(guid.toString(), path);
}

void validateWorldManifest(ExportBuildState& state) {
#if IRRCRY_EXPORT_OPEN_WORLD
    if (!state.project.worldManifest.empty()) {
        const auto relative = pathFromUtf8(state.project.worldManifest);
        if (relative.is_absolute() || relative.has_root_name()) throw std::runtime_error("absolute world manifest path rejected");
        for (const auto& component : relative) if (component == "..") throw std::runtime_error("world manifest path traversal rejected");
        const auto manifestPath = fs::weakly_canonical(state.projectRoot / relative);
        if (!inside(state.projectRoot, manifestPath) || !fs::is_regular_file(manifestPath))
            throw std::runtime_error("world manifest is missing or outside project root: " + state.project.worldManifest);
        streaming::WorldManifest world;
        std::string error;
        if (!streaming::loadWorldManifest(manifestPath, world, &error))
            throw std::runtime_error("world manifest validation failed: " + error);
        state.project.files.emplace_back(state.project.worldManifest, assetfmt::AssetType::RawFile);
        for (const auto& cell : world.cells) {
            for (const auto& lod : cell.lods) state.project.files.emplace_back(lod.asset, assetfmt::AssetType::Unknown);
            if (!cell.hlodProxy.empty()) state.project.files.emplace_back(cell.hlodProxy, assetfmt::AssetType::Unknown);
            if (!cell.billboardAtlas.empty()) state.project.files.emplace_back(cell.billboardAtlas, assetfmt::AssetType::Unknown);
        }
        for (const auto& tile : world.navTiles) state.project.files.emplace_back(tile.asset, assetfmt::AssetType::Unknown);
    }
#else
    if (!state.project.worldManifest.empty())
        throw std::runtime_error("world manifest export requires IRRCRY_ENABLE_OPEN_WORLD=ON");
#endif
    std::sort(state.project.files.begin(), state.project.files.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    state.project.files.erase(std::unique(state.project.files.begin(), state.project.files.end(),
        [](const auto& a, const auto& b) { return a.first == b.first; }), state.project.files.end());
}

void validatePrefabGraph(const ExportBuildState& state) {
#if IRRCRY_EXPORT_PREFABS
    std::vector<prefab::PrefabDefinition> pending;
    for (const auto& [relative, type] : state.project.files) {
        if (type != assetfmt::AssetType::Prefab && lower(pathFromUtf8(relative).extension().string()) != ".eprefab") continue;
        prefab::PrefabDefinition definition;
        prefab::Diagnostic diagnostic;
        if (!prefab::load(state.projectRoot / pathFromUtf8(relative), definition, &diagnostic))
            throw std::runtime_error("prefab load failed before export: " + relative + ": " + diagnostic.message);
        pending.push_back(std::move(definition));
    }
    prefab::PrefabRegistry registry;
    while (!pending.empty()) {
        bool progress = false;
        for (auto it = pending.begin(); it != pending.end();) {
            const bool baseReady = it->basePrefabGuid.empty() || registry.find(it->basePrefabGuid) != nullptr;
            const bool nestedReady = std::all_of(it->nestedPrefabs.begin(), it->nestedPrefabs.end(),
                [&](const prefab::NestedPrefab& nested) { return registry.find(nested.prefabGuid) != nullptr; });
            if (!baseReady || !nestedReady) { ++it; continue; }
            prefab::Diagnostic diagnostic;
            if (!registry.registerPrefab(*it, &diagnostic))
                throw std::runtime_error("prefab graph validation failed for " + it->guid + ": " + diagnostic.message);
            it = pending.erase(it); progress = true;
        }
        if (!progress) throw std::runtime_error("prefab inheritance/nesting cycle or unresolved prefab GUID near " + pending.front().guid);
    }
#else
    for (const auto& [path, type] : state.project.files) {
        (void)type;
        if (lower(pathFromUtf8(path).extension().string()) == ".eprefab")
            throw std::runtime_error("project contains .eprefab assets but prefab export support is disabled: " + path);
    }
#endif
}

void collectEClassDefinitions(ExportBuildState& state) {
    state.eclasses.clear();
    for (const auto& [relative, type] : state.project.files) {
        (void)type;
        if (lower(pathFromUtf8(relative).extension().string()) != ".eclass") continue;
#if IRRCRY_EXPORT_ECLASS_CODEGEN
        EClassArtifact artifact;
        artifact.sourceFile = pathFromUtf8(relative);
        std::string error;
        if (!scripting::loadEClass(state.projectRoot / artifact.sourceFile, artifact.definition, &error))
            throw std::runtime_error(".eclass parse/validation failed for " + relative + ": " + error);
        const auto safe = safeIdentifier(artifact.definition.name);
        const auto base = fs::path(".irrcry-pipeline") / "generated";
        if (artifact.definition.backend == scripting::ScriptBackend::Lua) {
            artifact.luaFile = base / "lua" / (safe + ".lua");
            artifact.packagedGuid = assetfmt::Guid("irrcry-generated-lua:" + artifact.definition.classGuid.toString());
            artifact.packagePath = "scripts/generated/" + safe + ".lua";
        } else {
            artifact.headerFile = base / "cpp" / (safe + ".generated.h");
            artifact.sourceCppFile = base / "cpp" / (safe + ".generated.cpp");
        }
        state.eclasses.push_back(std::move(artifact));
#else
        throw std::runtime_error("project contains .eclass files but this exporter was built without EClass code generation: " + relative);
#endif
    }
#if IRRCRY_EXPORT_ECLASS_CODEGEN
    std::set<std::string> names;
    std::set<std::string> guids;
    for (const auto& artifact : state.eclasses) {
        if (!names.insert(artifact.definition.name).second)
            throw std::runtime_error("duplicate .eclass class name in project: " + artifact.definition.name);
        if (!guids.insert(artifact.definition.classGuid.toString()).second)
            throw std::runtime_error("duplicate .eclass GUID in project: " + artifact.definition.classGuid.toString());
    }
#endif
}

std::vector<fs::path> discoverPluginManifests(const fs::path& root) {
    std::vector<fs::path> result;
    const std::array<fs::path, 4> locations{root / "Plugins", root / "plugins", root / "GamePlugins", root / "Content" / "Plugins"};
    std::set<std::string> seen;
    for (const auto& location : locations) {
        std::error_code ec;
        if (!fs::is_directory(location, ec)) continue;
        fs::recursive_directory_iterator it(location, fs::directory_options::skip_permission_denied, ec), end;
        for (; it != end; it.increment(ec)) {
            if (ec) throw std::runtime_error("cannot scan game-plugin directory " + tools::pathToUtf8(location) + ": " + ec.message());
            if (it->is_symlink(ec)) { if (it->is_directory(ec)) it.disable_recursion_pending(); continue; }
            if (it->is_regular_file(ec) && lower(it->path().extension().string()) == ".eplugin") {
                const auto canonical = fs::weakly_canonical(it->path(), ec);
                if (ec || !inside(root, canonical)) throw std::runtime_error("plugin manifest resolves outside the project: " + tools::pathToUtf8(it->path()));
                const auto key = tools::genericPathToUtf8(canonical);
                if (seen.insert(key).second) result.push_back(canonical);
            }
        }
    }
    std::sort(result.begin(), result.end(), [](const fs::path& a, const fs::path& b) {
        return tools::genericPathToUtf8(a) < tools::genericPathToUtf8(b);
    });
    return result;
}

void loadGamePlugins(ExportBuildState& state, plugins::DynamicGamePluginLoader& loader,
                     plugins::GamePluginManager& manager) {
    const auto manifests = discoverPluginManifests(state.projectRoot);
    for (const auto& manifestPath : manifests) {
        plugins::PluginManifest manifest;
        plugins::ManifestDiagnostic manifestError;
        if (!plugins::loadManifest(manifestPath, manifest, &manifestError, loader.expectedAbiHash(), false))
            throw std::runtime_error("invalid game plugin manifest " + tools::pathToUtf8(manifestPath) + ": " + manifestError.message);
        if (!manifest.hasGameModule()) continue; // Editor-only plugins do not enter a game export.
        plugins::LoadedGamePlugin loaded;
        plugins::PluginLoadDiagnostic diagnostic;
        if (!loader.load(manifestPath, loaded, &diagnostic))
            throw std::runtime_error("cannot load game plugin " + manifest.id + ": " + diagnostic.message);
        std::string registrationError;
        if (!manager.registerPlugin(loaded.instance, loaded.manifest.dependencies, &registrationError))
            throw std::runtime_error("cannot register game plugin " + manifest.id + ": " + registrationError);

        ExportPluginPackage package;
        package.manifest = manifest;
        package.manifestPath = manifestPath;
        package.packageRoot = manifestPath.parent_path();
        package.modulePath = loaded.modulePath;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(package.packageRoot, fs::directory_options::skip_permission_denied, ec), end;
             it != end; it.increment(ec)) {
            if (ec) throw std::runtime_error("cannot enumerate plugin package " + tools::pathToUtf8(package.packageRoot) + ": " + ec.message());
            if (it->is_symlink(ec)) { if (it->is_directory(ec)) it.disable_recursion_pending(); continue; }
            if (it->is_regular_file(ec)) package.packageFiles.push_back(it->path());
        }
        std::sort(package.packageFiles.begin(), package.packageFiles.end(), [](const fs::path& a, const fs::path& b) {
            return tools::genericPathToUtf8(a) < tools::genericPathToUtf8(b);
        });
        state.pluginCacheIdentity += "|plugin:" + manifest.id + "@" + manifest.version + ":" +
            core::Sha256::hex(readBytes(manifestPath)) + ":" + core::Sha256::hex(readBytes(package.modulePath));
        state.plugins.push_back(std::move(package));
    }
    if (!manager.initializeAll()) {
        std::string failures;
        for (const auto& status : manager.statuses()) {
            if (status.state == plugins::PluginState::Failed)
                failures += (failures.empty() ? "" : "; ") + status.id + ": " + status.error;
        }
        manager.shutdownAll();
        throw std::runtime_error("one or more game plugins failed to initialize: " + failures);
    }
}

void prepareExportState(ExportBuildState& state) {
    state.project = loadProject(state.projectFile);
    if(state.project.scenes.empty() && !state.project.start.empty()) state.project.scenes.push_back({state.project.start,true});
    if(state.project.scenes.empty() || !state.project.scenes.front().enabled || state.project.scenes.front().path!=state.project.start)
        throw std::runtime_error("Build Settings must contain an enabled scene at index 0 matching start_scene");
    for(const auto& scene:state.project.scenes) if(scene.enabled)
        state.project.files.emplace_back(scene.path,assetfmt::AssetType::Scene);
    updateProjectGuidsFromDatabase(state);
    validateWorldManifest(state);
    validatePrefabGraph(state);
    collectEClassDefinitions(state);

    // Build an exact input set for the cook graph: explicit project assets plus
    // dependency-indexed embedded containers referenced by GUID.
    std::set<std::string> paths;
    for (const auto& item : state.project.files) paths.insert(item.first);
    for (const auto& [guid, path] : state.project.guidPaths) { (void)guid; paths.insert(path); }
    state.cookInputs.clear();
    for (const auto& path : paths) {
        const fs::path relative = pathFromUtf8(path);
        if (relative.is_absolute() || relative.has_root_name()) throw std::runtime_error("absolute project asset path rejected: " + path);
        for (const auto& component : relative) if (component == "..") throw std::runtime_error("project asset path traversal rejected: " + path);
        const auto canonical = fs::weakly_canonical(state.projectRoot / relative);
        if (!inside(state.projectRoot, canonical) || !fs::is_regular_file(canonical))
            throw std::runtime_error("project references a missing or external asset: " + path);
        state.cookInputs.push_back(relative);
    }
    std::sort(state.cookInputs.begin(), state.cookInputs.end());

    state.startAssetPath = "assets/" + tools::genericPathToUtf8(pathFromUtf8(state.project.start));
    if (state.options.runtime.empty()) {
#ifdef IRRCRY_DEFAULT_RUNTIME_PATH
        state.options.runtime = IRRCRY_DEFAULT_RUNTIME_PATH;
#endif
    }
#ifdef _WIN32
    state.runtimeOutput = state.outputRoot / "IrrCryGame.exe";
#else
    state.runtimeOutput = state.outputRoot / "IrrCryGame";
#endif
    if (state.options.runSmoke && state.options.runtime.empty())
        throw std::runtime_error("standalone runtime path is not configured; pass --runtime or build with IRRCRY_DEFAULT_RUNTIME_PATH");
    if (!state.options.runtime.empty() && !fs::is_regular_file(state.options.runtime))
        throw std::runtime_error("standalone runtime executable does not exist: " + tools::pathToUtf8(state.options.runtime));
}

void writeGeneratedEClassCode(const ExportBuildState& state) {
#if IRRCRY_EXPORT_ECLASS_CODEGEN
    std::vector<scripting::ScriptClassDefinition> nativeDefinitions;
    core::json::Value manifest(core::json::Value::Object{});
    manifest["schemaVersion"] = 1;
    core::json::Value::Array records;
    for (const auto& artifact : state.eclasses) {
        core::json::Value record(core::json::Value::Object{});
        record["guid"] = artifact.definition.classGuid.toString();
        record["name"] = artifact.definition.name;
        record["source"] = tools::genericPathToUtf8(artifact.sourceFile);
        record["backend"] = artifact.definition.backend == scripting::ScriptBackend::Lua ? "lua" : "native-cpp";
        if (artifact.definition.backend == scripting::ScriptBackend::Lua) {
            std::string generated, error;
            if (!scripting::generateLuaClass(artifact.definition, generated, &error))
                throw std::runtime_error("Lua code generation failed for " + artifact.definition.name + ": " + error);
            writeTextFile(state.outputRoot / artifact.luaFile, generated);
            record["output"] = tools::genericPathToUtf8(artifact.luaFile);
        } else {
            scripting::CppClassCodegen generated;
            std::string error;
            if (!scripting::generateCppClass(artifact.definition, generated, &error))
                throw std::runtime_error("C++ code generation failed for " + artifact.definition.name + ": " + error);
            writeTextFile(state.outputRoot / artifact.headerFile, generated.header);
            writeTextFile(state.outputRoot / artifact.sourceCppFile, generated.source);
            nativeDefinitions.push_back(artifact.definition);
            record["header"] = tools::genericPathToUtf8(artifact.headerFile);
            record["source"] = tools::genericPathToUtf8(artifact.sourceCppFile);
        }
        records.push_back(std::move(record));
    }
    if (!nativeDefinitions.empty()) {
        std::string module, error;
        if (!scripting::generateCppModule(nativeDefinitions, module, &error))
            throw std::runtime_error("native .eclass module aggregation failed: " + error);
        writeTextFile(state.outputRoot / ".irrcry-pipeline/generated/cpp/GameScripts.generated.cpp", module);
    }
    manifest["classes"] = std::move(records);
    writeTextFile(state.outputRoot / ".irrcry-pipeline/generated/codegen.manifest.json", core::json::dump(manifest, 2));
#else
    (void)state;
#endif
}

std::vector<assetfmt::EpakSource> readCookedSources(const ExportBuildState& state, const fs::path& cookedPak) {
    assetfmt::Epak pak;
    std::string error;
    if (!assetfmt::readEpak(cookedPak, pak, &error)) throw std::runtime_error("cannot read cooked intermediate EPAK: " + error);
    std::vector<assetfmt::EpakSource> sources;
    sources.reserve(pak.entries.size() + state.eclasses.size());
    for (const auto& entry : pak.entries) {
        std::vector<std::byte> bytes;
        if (!pak.read(entry, bytes, &error)) throw std::runtime_error("cannot read cooked intermediate asset: " + error);
        const auto pathIt = state.project.guidPaths.find(entry.guid.toString());
        if (pathIt == state.project.guidPaths.end()) throw std::runtime_error("cooked asset GUID is not registered: " + entry.guid.toString());
        sources.push_back({entry.guid, "assets/" + tools::genericPathToUtf8(pathFromUtf8(pathIt->second)), std::move(bytes), entry.flags});
    }
#if IRRCRY_EXPORT_ECLASS_CODEGEN
    for (const auto& artifact : state.eclasses) {
        if (artifact.definition.backend != scripting::ScriptBackend::Lua) continue;
        const auto sourcePath = state.outputRoot / artifact.luaFile;
        const auto payload = readBytes(sourcePath);
        assetfmt::Asset generated;
        generated.guid = artifact.packagedGuid;
        generated.type = assetfmt::AssetType::RawFile;
        assetfmt::Chunk meta;
        meta.id = assetfmt::ChunkMeta;
        const std::string info = "generatedFrom=" + artifact.definition.classGuid.toString() + "\ntype=LuaSource";
        meta.bytes.resize(info.size());
        std::memcpy(meta.bytes.data(), info.data(), info.size());
        generated.chunks.push_back(std::move(meta));
        assetfmt::Chunk data;
        data.id = assetfmt::ChunkData;
        data.alignment = 16;
        data.bytes = payload;
        generated.chunks.push_back(std::move(data));
        const auto temp = state.outputRoot / ".irrcry-pipeline/generated/lua" / (artifact.packagedGuid.toString() + ".easset");
        if (!assetfmt::writeEAsset(temp, generated, &error)) throw std::runtime_error("cannot cook generated Lua class: " + error);
        sources.push_back({generated.guid, artifact.packagePath, readBytes(temp), 0});
    }
#endif
    return sources;
}

std::vector<fs::path> generatedEClassOutputs(const ExportBuildState& state) {
    std::vector<fs::path> outputs;
    outputs.emplace_back(".irrcry-pipeline/generated/codegen.manifest.json");
#if IRRCRY_EXPORT_ECLASS_CODEGEN
    bool hasNative = false;
    for (const auto& artifact : state.eclasses) {
        if (artifact.definition.backend == scripting::ScriptBackend::Lua) outputs.push_back(artifact.luaFile);
        else {
            outputs.push_back(artifact.headerFile);
            outputs.push_back(artifact.sourceCppFile);
            hasNative = true;
        }
    }
    if (hasNative) outputs.emplace_back(".irrcry-pipeline/generated/cpp/GameScripts.generated.cpp");
#endif
    return outputs;
}

void copyGamePluginPackages(const ExportBuildState& state) {
    for (const auto& plugin : state.plugins) {
        const auto destinationRoot = state.outputRoot / "GamePlugins" / safeIdentifier(plugin.manifest.id);
        for (const auto& source : plugin.packageFiles) {
            const auto relative = fs::relative(source, plugin.packageRoot);
            const auto destination = destinationRoot / relative;
            fs::create_directories(destination.parent_path());
            fs::copy_file(source, destination, fs::copy_options::overwrite_existing);
        }
    }
}

void createPackageManifest(const ExportBuildState& state) {
    core::json::Value manifest(core::json::Value::Object{});
    manifest["formatVersion"] = 1;
    manifest["name"] = state.project.name;
    manifest["version"] = state.project.version;
    manifest["mode"] = state.options.mode;
    manifest["targetPlatform"] = state.options.platform;
    manifest["profile"] = state.options.profile;
    manifest["shaderTarget"] = state.options.target;
    manifest["start_scene"] = state.startAssetPath;
    core::json::Value::Array buildScenes;
    std::size_t enabledBuildIndex = 0;
    for(const auto& scene:state.project.scenes) {
        core::json::Value entry(core::json::Value::Object{});
        entry["path"] = scene.path;
        entry["enabled"] = scene.enabled;
        if(scene.enabled) {
            entry["buildIndex"] = static_cast<double>(enabledBuildIndex++);
            entry["asset"] = "assets/" + tools::genericPathToUtf8(pathFromUtf8(scene.path));
        }
        buildScenes.push_back(std::move(entry));
    }
    manifest["scenes"] = std::move(buildScenes);
    manifest["pack"] = "game.epak";
    manifest["asset_count"] = static_cast<double>(state.project.files.size());
    manifest["requiresQt"] = false;
    manifest["requiresEditor"] = false;
    manifest["worldManifest"] = state.project.worldManifest;
    manifest["openWorldAssetsIncluded"] = !state.project.worldManifest.empty();
    core::json::Value::Array pluginRecords;
    for (const auto& plugin : state.plugins) {
        core::json::Value record(core::json::Value::Object{});
        record["id"] = plugin.manifest.id;
        record["version"] = plugin.manifest.version;
        record["package"] = "GamePlugins/" + safeIdentifier(plugin.manifest.id) + "/" + tools::pathToUtf8(plugin.manifestPath.filename());
        pluginRecords.push_back(std::move(record));
    }
    manifest["gamePlugins"] = std::move(pluginRecords);
    writeTextFile(state.outputRoot / "game.export.json", core::json::dump(manifest, 2));

    std::ostringstream buildInfo;
    buildInfo << "{\n  \"engine\": \"IrrCry Editor\",\n  \"name\": \"" << state.project.name
              << "\",\n  \"version\": \"" << state.project.version << "\",\n  \"profile\": \""
              << state.options.profile << "\",\n  \"asset_count\": " << state.project.files.size()
              << ",\n  \"game_plugin_count\": " << state.plugins.size() << "\n}\n";
    writeTextFile(state.outputRoot / "build_info.json", buildInfo.str());
    writeTextFile(state.outputRoot / "LICENSES.txt",
        "IrrCry Editor export license notices\nIrrlicht: zlib license (when included)\nJolt Physics: MIT (when included)\nBox2D: MIT (when included)\nQt6/editor/test tools are excluded from the runtime package.\n");
}

void runPostPackage(const ExportBuildState& state) {
    const auto pakPath = state.outputRoot / "game.epak";
    const auto epakHash = core::Sha256::hex(readBytes(pakPath));
    writeTextFile(state.outputRoot / "SHA256SUMS.txt", epakHash + "  game.epak\n");
    if (!state.options.runtime.empty()) {
        fs::copy_file(state.options.runtime, state.runtimeOutput, fs::copy_options::overwrite_existing);
    }
    if (state.options.runSmoke && !state.options.runtime.empty()) {
        std::string diagnostic;
        const int exitCode = runRuntimeSmoke(state.runtimeOutput, state.outputRoot / "game.export.json", pakPath, diagnostic);
        if (exitCode != 0) {
            std::string error = "standalone game runtime smoke test failed (exit code " + std::to_string(exitCode) + ")";
            if (!diagnostic.empty()) error += ": " + diagnostic;
            throw std::runtime_error(error);
        }
    }

    std::vector<ZipItem> items;
    for (fs::recursive_directory_iterator it(state.outputRoot), end; it != end; ++it) {
        const auto relative = fs::relative(it->path(), state.outputRoot);
        const auto first = relative.begin();
        if (first != relative.end() && (*first == ".irrcry" || *first == ".irrcry-pipeline")) {
            if (it->is_directory()) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file()) continue;
        const auto name = tools::genericPathToUtf8(relative);
        if (name == "game.zip" || name == "package.sha256") continue;
        items.push_back({name, readBytes(it->path())});
    }
    std::sort(items.begin(), items.end(), [](const ZipItem& a, const ZipItem& b) { return a.name < b.name; });
    std::string error;
    const auto zipPath = state.outputRoot / "game.zip";
    if (!writeZipStore(zipPath, items, error)) throw std::runtime_error("final ZIP package failed: " + error);
    writeTextFile(state.outputRoot / "package.sha256", core::Sha256::hex(readBytes(zipPath)) + "  game.zip\n");
}

void registerExportBuildSteps(build::BuildPipeline& pipeline, ExportBuildState& state) {
    const auto statePtr = &state;
    std::string error;
    const bool registered =
        pipeline.addStep(std::make_shared<LambdaBuildStep>(
            "export.prevalidate", build::BuildPhase::PreValidate, std::vector<std::string>{},
            [statePtr](const build::BuildContext&) { return std::vector<fs::path>{statePtr->projectFile}; },
            [](const build::BuildContext&) { return std::vector<fs::path>{".irrcry-pipeline/validation.json"}; },
            [statePtr](const build::BuildContext&) {
                core::json::Value report(core::json::Value::Object{});
                report["schemaVersion"] = 1;
                report["valid"] = true;
                report["assetCount"] = static_cast<double>(statePtr->cookInputs.size());
                report["gamePluginCount"] = static_cast<double>(statePtr->plugins.size());
                report["eclassCount"] = static_cast<double>(statePtr->eclasses.size());
                writeTextFile(statePtr->outputRoot / ".irrcry-pipeline/validation.json", core::json::dump(report, 2));
            }, "2"), &error);
    if (!registered) throw std::runtime_error("cannot register pre-validation step: " + error);

    if (!pipeline.addStep(std::make_shared<LambdaBuildStep>(
        "export.assets.cook", build::BuildPhase::AssetImportCook, std::vector<std::string>{"export.prevalidate"},
        [statePtr](const build::BuildContext&) { return statePtr->cookInputs; },
        [](const build::BuildContext&) { return std::vector<fs::path>{".irrcry-pipeline/cooked.epak"}; },
        [statePtr](const build::BuildContext&) {
            std::vector<std::pair<std::string, assetfmt::AssetType>> queue = statePtr->project.files;
            std::vector<assetfmt::EpakSource> sources;
            sources.reserve(queue.size());
            std::set<std::string> seenPaths, seenGuids;
            for (std::size_t cursor = 0; cursor < queue.size(); ++cursor) {
                const auto& [path, type] = queue[cursor];
                if (!seenPaths.insert(path).second) continue;
                std::vector<assetfmt::Guid> dependencies;
                auto source = cookAsset(statePtr->projectRoot, path, type, statePtr->project.guids,
                                        statePtr->options.target, &dependencies);
                if (!seenGuids.insert(source.guid.toString()).second)
                    throw std::runtime_error("duplicate asset GUID while cooking: " + source.guid.toString());
                sources.push_back(std::move(source));
                for (const auto& dependency : dependencies) {
                    const auto key = dependency.toString();
                    if (seenGuids.contains(key)) continue;
                    const auto found = statePtr->project.guidPaths.find(key);
                    if (found == statePtr->project.guidPaths.end())
                        throw std::runtime_error("unresolved asset dependency GUID: " + key + " (not found in central AssetRegistry)");
                    if (!seenPaths.contains(found->second)) queue.emplace_back(found->second, assetfmt::AssetType::Unknown);
                }
            }
            std::string cookError;
            const auto path = statePtr->outputRoot / ".irrcry-pipeline/cooked.epak";
            if (!assetfmt::writeEpak(path, sources, &cookError)) throw std::runtime_error("intermediate asset cook failed: " + cookError);
        }, "3"), &error)) throw std::runtime_error("cannot register asset cook step: " + error);

    if (!pipeline.addStep(std::make_shared<LambdaBuildStep>(
        "export.eclass.codegen", build::BuildPhase::CodeGeneration, std::vector<std::string>{"export.assets.cook"},
        [statePtr](const build::BuildContext&) {
            std::vector<fs::path> result;
            for (const auto& item : statePtr->eclasses) result.push_back(item.sourceFile);
            return result;
        },
        [statePtr](const build::BuildContext&) { return generatedEClassOutputs(*statePtr); },
        [statePtr](const build::BuildContext&) { writeGeneratedEClassCode(*statePtr); }, "2"), &error))
        throw std::runtime_error("cannot register EClass codegen step: " + error);
}

void registerPostCodegenSteps(build::BuildPipeline& pipeline, ExportBuildState& state,
                              const std::vector<std::string>& pluginStepIds) {
    std::string error;
    std::vector<std::string> customDependencies{"export.eclass.codegen"};
    customDependencies.insert(customDependencies.end(), pluginStepIds.begin(), pluginStepIds.end());
    if (!pipeline.addStep(std::make_shared<LambdaBuildStep>(
        "export.custom.complete", build::BuildPhase::Custom, std::move(customDependencies),
        [](const build::BuildContext&) { return std::vector<fs::path>{}; },
        [](const build::BuildContext&) { return std::vector<fs::path>{".irrcry-pipeline/custom-complete.json"}; },
        [&state](const build::BuildContext&) {
            core::json::Value result(core::json::Value::Object{});
            result["completed"] = true;
            result["pluginBuildSteps"] = static_cast<double>(state.customStepIds.size());
            writeTextFile(state.outputRoot / ".irrcry-pipeline/custom-complete.json", core::json::dump(result, 2));
        }, "2"), &error)) throw std::runtime_error("cannot register custom build barrier: " + error);

    if (!pipeline.addStep(std::make_shared<LambdaBuildStep>(
        "export.package", build::BuildPhase::Package,
        std::vector<std::string>{"export.assets.cook", "export.eclass.codegen", "export.custom.complete"},
        [&state](const build::BuildContext&) {
            // BuildPipeline inputs are resolved from projectRoot, so intermediate
            // products from earlier phases must be passed as absolute buildRoot paths.
            std::vector<fs::path> result{
                state.outputRoot / ".irrcry-pipeline/cooked.epak",
                state.outputRoot / ".irrcry-pipeline/generated/codegen.manifest.json"};
#if IRRCRY_EXPORT_ECLASS_CODEGEN
            for (const auto& item : state.eclasses)
                if (item.definition.backend == scripting::ScriptBackend::Lua)
                    result.push_back(state.outputRoot / item.luaFile);
#endif
            for (const auto& plugin : state.plugins) {
                result.push_back(fs::relative(plugin.manifestPath, state.projectRoot));
                for (const auto& file : plugin.packageFiles) result.push_back(fs::relative(file, state.projectRoot));
            }
            return result;
        },
        [&state](const build::BuildContext&) {
            std::vector<fs::path> result{"game.epak", ".irrcry-pipeline/package-verification.json"};
            for (const auto& plugin : state.plugins) {
                const auto destRoot = fs::path("GamePlugins") / safeIdentifier(plugin.manifest.id);
                for (const auto& file : plugin.packageFiles) result.push_back(destRoot / fs::relative(file, plugin.packageRoot));
            }
            return result;
        },
        [&state](const build::BuildContext&) {
            const auto cooked = state.outputRoot / ".irrcry-pipeline/cooked.epak";
            auto sources = readCookedSources(state, cooked);
            std::string error;
            const auto pakPath = state.outputRoot / "game.epak";
            if (!assetfmt::writeEpak(pakPath, sources, &error)) throw std::runtime_error("EPAK pack failed: " + error);
            assetfmt::Epak pak;
            if (!assetfmt::readEpak(pakPath, pak, &error)) throw std::runtime_error("EPAK verification failed: " + error);
            for (const auto& source : sources) {
                const auto* entry = pak.find(source.guid);
                if (!entry) throw std::runtime_error("EPAK GUID index is incomplete: " + source.guid.toString());
                std::vector<std::byte> bytes;
                if (!pak.read(*entry, bytes, &error)) throw std::runtime_error("EPAK asset payload read failed: " + error);
                assetfmt::Asset asset;
                if (!assetfmt::readEAssetBytes(bytes, asset, &error)) throw std::runtime_error("packed asset integrity check failed: " + error);
                for (const auto& dependency : asset.dependencies) if (!pak.find(dependency))
                    throw std::runtime_error("unresolved packaged dependency: " + dependency.toString());
            }
            std::string smokeError;
            if (!smokeTest(pak, state.startAssetPath, smokeError)) throw std::runtime_error("export smoke test failed: " + smokeError);
            copyGamePluginPackages(state);
            core::json::Value verify(core::json::Value::Object{});
            verify["verified"] = true;
            verify["assetCount"] = static_cast<double>(sources.size());
            verify["gamePluginCount"] = static_cast<double>(state.plugins.size());
            writeTextFile(state.outputRoot / ".irrcry-pipeline/package-verification.json", core::json::dump(verify, 2));
        }, "3"), &error)) throw std::runtime_error("cannot register package build step: " + error);

    if (!pipeline.addStep(std::make_shared<LambdaBuildStep>(
        "export.ide-project", build::BuildPhase::IdeProjectGeneration, std::vector<std::string>{"export.package"},
        [&state](const build::BuildContext&) {
            std::vector<fs::path> result{state.projectFile};
            for (const auto& output : generatedEClassOutputs(state)) result.push_back(state.outputRoot / output);
            return result;
        },
        [&state](const build::BuildContext&) {
            std::vector<fs::path> result{".irrcry-pipeline/ide-export.json"};
            if (state.options.mode == "editable-vs") {
                result.emplace_back("EditableSource/README_EDITABLE_VS.md");
#if IRRCRY_EXPORT_ECLASS_CODEGEN
                for (const auto& item : state.eclasses) {
                    if (item.definition.backend == scripting::ScriptBackend::NativeCpp) {
                        result.push_back(fs::path("EditableSource/GameProject/GameScripts/Generated") / item.headerFile.filename());
                        result.push_back(fs::path("EditableSource/GameProject/GameScripts/Generated") / item.sourceCppFile.filename());
                    }
                }
                const bool hasNative = std::any_of(state.eclasses.begin(), state.eclasses.end(), [](const EClassArtifact& item) {
                    return item.definition.backend == scripting::ScriptBackend::NativeCpp;
                });
                if (hasNative) result.emplace_back("EditableSource/GameProject/GameScripts/Generated/GameScripts.generated.cpp");
#endif
            }
            return result;
        },
        [&state](const build::BuildContext&) {
            if (state.options.mode == "editable-vs") {
#ifdef IRRCRY_SOURCE_DIR
                exportEditableVisualStudioProject(pathFromUtf8(IRRCRY_SOURCE_DIR), state.projectRoot,
                    state.outputRoot / "EditableSource", state.options.platform, state.options.profile);
#else
                throw std::runtime_error("editable-vs mode was built without IRRCRY_SOURCE_DIR");
#endif
#if IRRCRY_EXPORT_ECLASS_CODEGEN
                const auto generatedRoot = state.outputRoot / "EditableSource/GameProject/GameScripts/Generated";
                for (const auto& item : state.eclasses) {
                    if (item.definition.backend != scripting::ScriptBackend::NativeCpp) continue;
                    fs::create_directories(generatedRoot);
                    fs::copy_file(state.outputRoot / item.headerFile, generatedRoot / item.headerFile.filename(), fs::copy_options::overwrite_existing);
                    fs::copy_file(state.outputRoot / item.sourceCppFile, generatedRoot / item.sourceCppFile.filename(), fs::copy_options::overwrite_existing);
                }
                const auto aggregator = state.outputRoot / ".irrcry-pipeline/generated/cpp/GameScripts.generated.cpp";
                if (fs::is_regular_file(aggregator)) fs::copy_file(aggregator, generatedRoot / aggregator.filename(), fs::copy_options::overwrite_existing);
#endif
            }
            core::json::Value ide(core::json::Value::Object{});
            ide["generated"] = state.options.mode == "editable-vs";
            ide["mode"] = state.options.mode;
            writeTextFile(state.outputRoot / ".irrcry-pipeline/ide-export.json", core::json::dump(ide, 2));
        }, "2"), &error)) throw std::runtime_error("cannot register IDE project generation step: " + error);

    if (!pipeline.addStep(std::make_shared<LambdaBuildStep>(
        "export.postpackage", build::BuildPhase::PostPackage, std::vector<std::string>{"export.ide-project"},
        [&state](const build::BuildContext&) {
            std::vector<fs::path> result{
                state.outputRoot / "game.epak",
                state.outputRoot / ".irrcry-pipeline/ide-export.json"};
            if (!state.options.runtime.empty()) result.push_back(state.options.runtime);
            for (const auto& plugin : state.plugins) {
                for (const auto& file : plugin.packageFiles) result.push_back(file);
            }
            return result;
        },
        [&state](const build::BuildContext&) {
            std::vector<fs::path> result{"game.export.json", "build_info.json", "LICENSES.txt",
                                        "SHA256SUMS.txt", "game.zip", "package.sha256"};
            if (!state.options.runtime.empty()) result.push_back(fs::relative(state.runtimeOutput, state.outputRoot));
            return result;
        },
        [&state](const build::BuildContext&) {
            createPackageManifest(state);
            runPostPackage(state);
        }, "3"), &error)) throw std::runtime_error("cannot register post-package build step: " + error);
}

int runExportPipeline(Options options) {
    ExportBuildState state;
    state.options = std::move(options);
    state.projectFile = fs::absolute(state.options.project);
    state.projectRoot = fs::weakly_canonical(state.projectFile.parent_path());
    state.outputRoot = fs::absolute(state.options.output);
    if (inside(state.projectRoot, state.outputRoot) || inside(state.outputRoot, state.projectRoot))
        throw std::runtime_error("export output must be outside project root and must not contain it");

    // Parse and validate source metadata before the DAG is constructed. Individual
    // expensive transforms, cooks, packaging and export finalization are all graph
    // steps and therefore use content-hash caching and structured diagnostics.
    prepareExportState(state);
    preserveBuildCacheAndCleanDistribution(state.outputRoot);

    build::BuildPipeline pipeline;
    registerExportBuildSteps(pipeline, state);
    plugins::TypeRegistry pluginTypes;
    plugins::GamePluginManager pluginManager(pluginTypes, &pipeline);
    plugins::DynamicGamePluginLoader pluginLoader;
    loadGamePlugins(state, pluginLoader, pluginManager);

    const std::set<std::string> builtInIds{
        "export.prevalidate", "export.assets.cook", "export.eclass.codegen"
    };
    std::string orderError;
    const auto beforeBarrier = pipeline.orderedStepIds(&orderError);
    if (!orderError.empty()) throw std::runtime_error("invalid exporter/plugin build graph: " + orderError);
    for (const auto& id : beforeBarrier) if (!builtInIds.contains(id)) state.customStepIds.push_back(id);
    std::sort(state.customStepIds.begin(), state.customStepIds.end());
    registerPostCodegenSteps(pipeline, state, state.customStepIds);

    const std::string identity = "irrcry-game-export-v3|" + state.options.target + "|" +
        state.options.platform + "|" + state.options.profile + "|" + state.pluginCacheIdentity;
    build::BuildContext context;
    context.projectRoot = state.projectRoot;
    context.buildRoot = state.outputRoot;
    context.targetPlatform = state.options.platform;
    context.configuration = state.options.mode;
    context.targetProfile = state.options.profile;
    context.cacheIdentity = identity;
    const auto report = pipeline.run(context);
    for (const auto& step : report.steps) {
        std::cout << "[" << (step.cacheHit ? "CACHE" : (step.success ? "PASS" : "FAIL")) << "] "
                  << build::toString(step.phase) << " :: " << step.id << "\n";
        for (const auto& diagnostic : step.diagnostics)
            std::cerr << "  " << diagnostic.message << "\n";
    }
    if (!report.success) {
        std::string message = "export build graph failed";
        for (const auto& diagnostic : report.diagnostics) message += "\n - " + diagnostic.stepId + ": " + diagnostic.message;
        pluginManager.shutdownAll();
        throw std::runtime_error(message);
    }
    pluginManager.shutdownAll();
    std::cout << "Export successful: " << state.outputRoot << "\n"
              << "Build steps executed: " << report.executedSteps() << "; cache hits: " << report.cacheHits() << "\n"
              << "Start scene: " << state.startAssetPath << "\n"
              << "Package: " << (state.outputRoot / "game.zip") << "\n";
    return 0;
}

}
int main(int argc, char** argv) {
    try {
        tools::Utf8Arguments utf8Args(argc, argv);
        argc = utf8Args.argc();
        argv = utf8Args.argv();
        Options options;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            auto value = [&]() {
                if (i + 1 >= argc) throw std::runtime_error("missing value for " + arg);
                return std::string(argv[++i]);
            };
            if (arg == "--project" || arg == "--manifest") options.project = tools::pathFromUtf8(value());
            else if (arg == "--output") options.output = tools::pathFromUtf8(value());
            else if (arg == "--runtime") options.runtime = tools::pathFromUtf8(value());
            else if (arg == "--mode") options.mode = value();
            else if (arg == "--profile") options.profile = value();
            else if (arg == "--target") options.target = value();
            else if (arg == "--platform") options.platform = value();
            else if (arg == "--no-smoke-test") options.runSmoke = false;
            else if (arg == "--help") {
                std::cout << "Usage: irrcry-game-exporter --project game.eproj --output DIR "
                             "[--mode development|shipping|editable-vs] "
                             "[--platform host|windows|linux|macos] "
                             "[--profile legacy|kepler|avx] "
                             "[--target legacy_gl21|kepler_gl33|nvidia_kepler_gl33] [--runtime FILE] [--no-smoke-test]\n";
                return 0;
            } else throw std::runtime_error("unknown argument: " + arg);
        }
        if (options.project.empty()) throw std::runtime_error("--project is required");
        if (options.mode != "development" && options.mode != "shipping" && options.mode != "editable-vs")
            throw std::runtime_error("mode must be development, shipping or editable-vs");
        if (options.profile != "legacy" && options.profile != "kepler" && options.profile != "avx")
            throw std::runtime_error("profile must be legacy, kepler or avx");
        if (options.target != "legacy_gl21" && options.target != "kepler_gl33" && options.target != "nvidia_kepler_gl33")
            throw std::runtime_error("unsupported shader target");
        if (options.platform != "host" && options.platform != "windows" &&
            options.platform != "linux" && options.platform != "macos")
            throw std::runtime_error("platform must be host, windows, linux or macos");
        return runExportPipeline(std::move(options));
    } catch (const std::exception& exception) {
        std::cerr << "Export failed: " << exception.what() << "\n";
        return 1;
    }
}
