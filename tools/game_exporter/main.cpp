#include "assets_format/EAsset.h"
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
#endif
#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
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
    std::vector<std::pair<std::string, assetfmt::AssetType>> files;
    std::unordered_map<std::string, assetfmt::Guid> guids;
    std::unordered_map<std::string, std::string> guidPaths;
};
std::string lower(std::string s){for(char&c:s)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));return s;}
std::string readText(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("cannot open: "+tools::pathToUtf8(p));return{std::istreambuf_iterator<char>(f),{}};}
std::vector<std::byte> readBytes(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("cannot open: "+tools::pathToUtf8(p));std::string s((std::istreambuf_iterator<char>(f)),{});std::vector<std::byte>b(s.size());if(!s.empty())std::memcpy(b.data(),s.data(),s.size());return b;}
bool inside(const fs::path&root,const fs::path&p){auto ri=root.begin(),pi=p.begin();for(;ri!=root.end();++ri,++pi)if(pi==p.end()||*ri!=*pi)return false;return true;}
std::vector<std::string> strings(const core::json::Value*v){std::vector<std::string>o;if(v&&v->isArray())for(const auto&x:v->array())if(x.isString())o.push_back(x.string());return o;}
assetfmt::AssetType inferType(const fs::path&p,assetfmt::AssetType requested){auto e=lower(p.extension().string());if(e==".ematinst")return assetfmt::AssetType::MaterialInstance;if(requested!=assetfmt::AssetType::Unknown)return requested;if(e==".png"||e==".jpg"||e==".jpeg"||e==".dds"||e==".ktx2")return assetfmt::AssetType::Texture;if(e==".obj"||e==".fbx"||e==".gltf"||e==".glb")return assetfmt::AssetType::Mesh;if(e==".wav"||e==".ogg"||e==".mp3")return assetfmt::AssetType::Audio;if(e==".eshader")return assetfmt::AssetType::Shader;if(e==".eprefab")return assetfmt::AssetType::Prefab;if(e==".emat")return assetfmt::AssetType::Material;if(e==".xml"||e==".icgr")return assetfmt::AssetType::Graph;if(e==".scene"||e==".crylevel")return assetfmt::AssetType::Scene;return assetfmt::AssetType::RawFile;}
ProjectData loadProject(const fs::path&p){ProjectData d;const fs::path root=p.parent_path();if(lower(p.extension().string())==".eproj"){project::Project x;project::Diagnostic e;if(!project::load(p,x,&e))throw std::runtime_error(".eproj validation error: "+e.message);d.name=x.name;d.version=x.version;d.start=x.startScene;d.worldManifest=x.worldManifest;for(const auto&a:x.assets){d.files.emplace_back(a.path,a.type);d.guids.emplace(a.path,a.guid);}for(const auto&a:x.materialFiles)d.files.emplace_back(a,assetfmt::AssetType::Unknown);for(const auto&a:x.inputMaps)d.files.emplace_back(a,assetfmt::AssetType::InputActions);}else{auto j=core::json::Parser(readText(p)).parse();if(!j.isObject())throw std::runtime_error("manifest root must be a JSON object");if(!core::json::asString(j.get("name"),d.name)||!core::json::asString(j.get("version"),d.version))throw std::runtime_error("manifest requires name and version");if(!core::json::asString(j.get("start_scene"),d.start))core::json::asString(j.get("startScene"),d.start);if(!core::json::asString(j.get("world_manifest"),d.worldManifest))core::json::asString(j.get("worldManifest"),d.worldManifest);if(const auto* settings=j.get("settings");settings&&settings->isObject())core::json::asString(settings->get("worldManifest"),d.worldManifest);for(const auto&s:strings(j.get("assets")))d.files.emplace_back(s,assetfmt::AssetType::Unknown);if(auto pa=j.get("project_assets");pa&&pa->isArray())for(const auto&v:pa->array()){std::string path,guid;if(core::json::asString(v.get("path"),path)){d.files.emplace_back(path,assetfmt::AssetType::Unknown);if(core::json::asString(v.get("guid"),guid))d.guids.emplace(path,assetfmt::Guid(guid));}}}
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
 if(ext==".eshader"){const auto source=readText(file);const auto compiled=shader::compile(source,target=="kepler_gl33"?shader::Target::KeplerGL33:shader::Target::LegacyGL21);if(!compiled.success)throw std::runtime_error(".eshader compile error "+relative+":"+std::to_string(compiled.diagnostic.line)+":"+std::to_string(compiled.diagnostic.column)+": "+compiled.diagnostic.message);std::string code=compiled.vertexSource+"\n/* FRAGMENT STAGE */\n"+compiled.fragmentSource;payload.resize(code.size());std::memcpy(payload.data(),code.data(),code.size());asset.type=assetfmt::AssetType::ShaderCache;}else
#endif
#if IRRCRY_EXPORT_MATERIAL_COMPILER
 if(ext==".emat"){material::Graph graph;std::string graphError;if(!material::loadGraphJson(file,graph,&graphError))throw std::runtime_error(".emat parse error "+relative+": "+graphError);material::Compiler compiler;auto compiled=compiler.compile(graph,target=="kepler_gl33"?shader::Target::KeplerGL33:shader::Target::LegacyGL21);if(!compiled.shader.success)throw std::runtime_error(".emat compile error "+relative+": "+(compiled.diagnostics.empty()?std::string("unknown error"):compiled.diagnostics.front()));std::string code=compiled.shader.vertexSource+"\n/* FRAGMENT STAGE */\n"+compiled.shader.fragmentSource;payload.resize(code.size());std::memcpy(payload.data(),code.data(),code.size());asset.type=assetfmt::AssetType::Material;}else if(ext==".ematinst"){material::Instance instance;std::string instanceError;if(!material::parseInstanceJson(readText(file),instance,&instanceError))throw std::runtime_error(".ematinst parse error "+relative+": "+instanceError);asset.type=assetfmt::AssetType::MaterialInstance;asset.dependencies.push_back(instance.parent);const auto json=material::serializeInstanceJson(instance);payload.resize(json.size());std::memcpy(payload.data(),json.data(),json.size());}else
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
}
int main(int argc,char**argv){try{tools::Utf8Arguments utf8Args(argc, argv); argc=utf8Args.argc(); argv=utf8Args.argv(); Options opt;for(int i=1;i<argc;++i){std::string a=argv[i];auto val=[&](){if(i+1>=argc)throw std::runtime_error("missing value for "+a);return std::string(argv[++i]);};if(a=="--project"||a=="--manifest")opt.project=tools::pathFromUtf8(val());else if(a=="--output")opt.output=tools::pathFromUtf8(val());else if(a=="--runtime")opt.runtime=tools::pathFromUtf8(val());else if(a=="--mode")opt.mode=val();else if(a=="--profile")opt.profile=val();else if(a=="--target")opt.target=val();else if(a=="--platform")opt.platform=val();else if(a=="--no-smoke-test")opt.runSmoke=false;else if(a=="--help"){std::cout<<"Usage: irrcry-game-exporter --project game.eproj --output DIR [--mode development|shipping|editable-vs] [--platform host|windows|linux|macos] [--profile legacy|kepler|avx] [--target legacy_gl21|kepler_gl33] [--runtime FILE]\n";return 0;}else throw std::runtime_error("unknown argument: "+a);}if(opt.project.empty())throw std::runtime_error("--project is required");if(opt.mode!="development"&&opt.mode!="shipping"&&opt.mode!="editable-vs")throw std::runtime_error("mode must be development, shipping or editable-vs");if(opt.profile!="legacy"&&opt.profile!="kepler"&&opt.profile!="avx")throw std::runtime_error("profile must be legacy, kepler or avx");if(opt.target!="legacy_gl21"&&opt.target!="kepler_gl33")throw std::runtime_error("unsupported shader target");if(opt.platform!="host"&&opt.platform!="windows"&&opt.platform!="linux"&&opt.platform!="macos")throw std::runtime_error("platform must be host, windows, linux or macos");
 const auto projectFile=fs::absolute(opt.project),root=fs::weakly_canonical(projectFile.parent_path()),output=fs::absolute(opt.output);if(inside(root,output)||inside(output,root))throw std::runtime_error("export output must be outside project root and must not contain it");auto project=loadProject(projectFile);
#if IRRCRY_EXPORT_OPEN_WORLD
 if(!project.worldManifest.empty()){
     const auto manifestRelative=pathFromUtf8(project.worldManifest);
     if(manifestRelative.is_absolute()||manifestRelative.has_root_name())throw std::runtime_error("absolute world manifest path rejected");
     for(const auto& part:manifestRelative)if(part=="..")throw std::runtime_error("world manifest path traversal rejected");
     const auto manifestPath=fs::weakly_canonical(root/manifestRelative);
     if(!inside(root,manifestPath)||!fs::is_regular_file(manifestPath))throw std::runtime_error("world manifest is missing or outside project root: "+project.worldManifest);
     streaming::WorldManifest world;std::string manifestError;
     if(!streaming::loadWorldManifest(manifestPath,world,&manifestError))throw std::runtime_error("world manifest validation failed: "+manifestError);
     project.files.emplace_back(project.worldManifest,assetfmt::AssetType::RawFile);
     for(const auto& cell:world.cells){for(const auto& lod:cell.lods)project.files.emplace_back(lod.asset,assetfmt::AssetType::Unknown);if(!cell.hlodProxy.empty())project.files.emplace_back(cell.hlodProxy,assetfmt::AssetType::Unknown);if(!cell.billboardAtlas.empty())project.files.emplace_back(cell.billboardAtlas,assetfmt::AssetType::Unknown);}
     for(const auto& tile:world.navTiles)project.files.emplace_back(tile.asset,assetfmt::AssetType::Unknown);
     std::sort(project.files.begin(),project.files.end(),[](const auto&a,const auto&b){return a.first<b.first;});
     project.files.erase(std::unique(project.files.begin(),project.files.end(),[](const auto&a,const auto&b){return a.first==b.first;}),project.files.end());
 }
#else
 if(!project.worldManifest.empty())throw std::runtime_error("world manifest export requires IRRCRY_ENABLE_OPEN_WORLD=ON");
#endif
 discoverEAssetDependencies(root,project);
#if IRRCRY_EXPORT_PREFABS
 {
     std::vector<prefab::PrefabDefinition> pending;
     for (const auto& [relative, type] : project.files) {
         if (type != assetfmt::AssetType::Prefab) continue;
         prefab::PrefabDefinition definition; prefab::Diagnostic diagnostic;
         if (!prefab::load(root / pathFromUtf8(relative), definition, &diagnostic))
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
         if (!progress) {
             const auto& unresolved = pending.front();
             throw std::runtime_error("prefab inheritance/nesting cycle or unresolved prefab GUID near " + unresolved.guid);
         }
     }
 }
#endif
 fs::remove_all(output);fs::create_directories(output);
 std::vector<std::pair<std::string,assetfmt::AssetType>> queue=project.files;
 std::vector<assetfmt::EpakSource>sources;sources.reserve(project.files.size());
 std::set<std::string>seenPaths;std::set<std::string>seenGuids;
 for(std::size_t cursor=0;cursor<queue.size();++cursor){
     const auto& [path,type]=queue[cursor];
     if(!seenPaths.insert(path).second)continue;
     std::vector<assetfmt::Guid> dependencies;
     auto source=cookAsset(root,path,type,project.guids,opt.target,&dependencies);
     if(!seenGuids.insert(source.guid.toString()).second)throw std::runtime_error("duplicate asset GUID while cooking: "+source.guid.toString());
     sources.push_back(std::move(source));
     for(const auto& dependency:dependencies){
         const auto key=dependency.toString();
         if(seenGuids.contains(key))continue;
         const auto found=project.guidPaths.find(key);
         if(found==project.guidPaths.end())throw std::runtime_error("unresolved asset dependency GUID: "+key+" (not found in project assets or .easset files)");
         if(!seenPaths.contains(found->second))queue.emplace_back(found->second,assetfmt::AssetType::Unknown);
     }
 }
 const auto pakPath=output/"game.epak";std::string err;if(!assetfmt::writeEpak(pakPath,sources,&err))throw std::runtime_error("EPAK pack failed: "+err);assetfmt::Epak pak;if(!assetfmt::readEpak(pakPath,pak,&err))throw std::runtime_error("EPAK verification failed: "+err);for(const auto&s:sources){auto*entry=pak.find(s.guid);if(!entry)throw std::runtime_error("EPAK GUID index is incomplete");auto tmp=fs::temp_directory_path()/("irrcry-pack-check-"+s.guid.toString()+".easset");{std::ofstream f(tmp,std::ios::binary);f.write(reinterpret_cast<const char*>(s.bytes.data()),static_cast<std::streamsize>(s.bytes.size()));}assetfmt::Asset a;if(!assetfmt::readEAsset(tmp,a,&err)){fs::remove(tmp);throw std::runtime_error("packed asset integrity check failed: "+err);}fs::remove(tmp);for(const auto&dep:a.dependencies)if(!pak.find(dep))throw std::runtime_error("unresolved packaged dependency: "+dep.toString());}
 const std::string start="assets/"+tools::genericPathToUtf8(tools::pathFromUtf8(project.start));if(!smokeTest(pak,start,err))throw std::runtime_error("export smoke-test: "+err);core::json::Value manifest(core::json::Value::Object{});manifest["formatVersion"]=1;manifest["name"]=project.name;manifest["version"]=project.version;manifest["mode"]=opt.mode;manifest["targetPlatform"]=opt.platform;manifest["profile"]=opt.profile;manifest["shaderTarget"]=opt.target;manifest["start_scene"]=start;manifest["pack"]="game.epak";manifest["asset_count"]=static_cast<double>(sources.size());manifest["requiresQt"]=false;manifest["requiresEditor"]=false;manifest["worldManifest"]=project.worldManifest;manifest["openWorldAssetsIncluded"]=!project.worldManifest.empty();{std::ofstream f(output/"game.export.json");f<<core::json::dump(manifest,2);}{std::ofstream f(output/"build_info.json");f<<"{\n  \"engine\": \"IrrCry Editor\",\n  \"name\": \""<<project.name<<"\",\n  \"version\": \""<<project.version<<"\",\n  \"profile\": \""<<opt.profile<<"\",\n  \"asset_count\": "<<sources.size()<<"\n}\n";}{std::ofstream f(output/"LICENSES.txt");f<<"IrrCry Editor export license notices\nIrrlicht: zlib license (when included)\nJolt Physics: MIT (when included)\nBox2D: MIT (when included)\nQt6/editor/test tools are excluded from the runtime package.\n";}
#ifdef IRRCRY_DEFAULT_RUNTIME_PATH
 if(opt.runtime.empty())opt.runtime=IRRCRY_DEFAULT_RUNTIME_PATH;
#endif
 fs::path runtimeDest;
#ifdef _WIN32
 runtimeDest=output/"IrrCryGame.exe";
#else
 runtimeDest=output/"IrrCryGame";
#endif
 if (opt.runtime.empty() && opt.runSmoke)
     throw std::runtime_error("standalone runtime path is not configured; pass --runtime or build with IRCRY_DEFAULT_RUNTIME_PATH");
 if (!opt.runtime.empty()) {
     if (!fs::is_regular_file(opt.runtime))
         throw std::runtime_error("standalone runtime executable does not exist: " + tools::pathToUtf8(opt.runtime));
     fs::copy_file(opt.runtime, runtimeDest, fs::copy_options::overwrite_existing);
 }
 const auto epakHash=core::Sha256::hex(readBytes(pakPath));{std::ofstream f(output/"SHA256SUMS.txt");f<<epakHash<<"  game.epak\n";}
 if (opt.runSmoke && !opt.runtime.empty()) {
     if (!fs::is_regular_file(runtimeDest))
         throw std::runtime_error("standalone runtime was not copied to export directory: " + tools::pathToUtf8(runtimeDest));
     std::string launchDiagnostic;
     const int runtimeExit = runRuntimeSmoke(runtimeDest, output / "game.export.json", pakPath, launchDiagnostic);
     if (runtimeExit != 0) {
         std::string message = "standalone game runtime smoke test failed (exit code " + std::to_string(runtimeExit) + ")";
         if (!launchDiagnostic.empty()) message += ": " + launchDiagnostic;
         message += ". Runtime: " + tools::pathToUtf8(runtimeDest) + "; manifest: " + tools::pathToUtf8(output / "game.export.json") + "; package: " + tools::pathToUtf8(pakPath);
         throw std::runtime_error(message);
     }
 }
 if (opt.mode == "editable-vs") {
#ifdef IRRCRY_SOURCE_DIR
     exportEditableVisualStudioProject(pathFromUtf8(IRRCRY_SOURCE_DIR), root, output / "EditableSource", opt.platform, opt.profile);
#else
     throw std::runtime_error("editable-vs mode was built without IRRCRY_SOURCE_DIR");
#endif
 }
 std::vector<ZipItem>zipItems;for(const auto&entry:fs::recursive_directory_iterator(output)){if(!entry.is_regular_file())continue;const auto rel=tools::genericPathToUtf8(fs::relative(entry.path(),output));if(rel=="game.zip"||rel=="package.sha256")continue;zipItems.push_back({rel,readBytes(entry.path())});}const auto zipPath=output/"game.zip";if(!writeZipStore(zipPath,zipItems,err))throw std::runtime_error(err);{std::ofstream f(output/"package.sha256");f<<core::Sha256::hex(readBytes(zipPath))<<"  game.zip\n";}
 std::cout<<"Export successful: "<<output<<"\nAssets cooked: "<<sources.size()<<"\nStart scene: "<<start<<"\nPackage: "<<zipPath<<"\n";return 0;
 }catch(const std::exception&e){std::cerr<<"Export failed: "<<e.what()<<"\n";return 1;}}
