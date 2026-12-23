#include "core/Utf8Path.h"
#include "project/ProjectFile.h"
#include "project/journal/DeltaPayload.h"
#include "core/Json.h"
#include <algorithm>
#include <chrono>
#include <algorithm>
#include <cctype>
#include <set>
#include <charconv>
#include <fstream>
#include <cstring>
#include <sstream>
#include <mutex>
#include <map>
#include <system_error>
#ifdef _WIN32
# define NOMINMAX
# include <windows.h>
# include <process.h>
#else
# include <cerrno>
# include <fcntl.h>
# include <unistd.h>
#endif

namespace irrcry::project { namespace fs=std::filesystem; namespace {
using core::json::Value;
std::string readText(const fs::path&p){std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("cannot open project: "+core::pathToUtf8(p));std::ostringstream s;s<<f.rdbuf();if(!f.good()&&!f.eof())throw std::runtime_error("project read failed");return s.str();}
void syncPath(const fs::path&p){
#ifdef _WIN32
 HANDLE h=CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(h!=INVALID_HANDLE_VALUE){FlushFileBuffers(h);CloseHandle(h);}
#else
 int fd=::open(p.c_str(),O_RDONLY);if(fd>=0){(void)::fsync(fd);::close(fd);}
#endif
}
bool replaceFile(const fs::path&tmp,const fs::path&dst,std::string*err){
#ifdef _WIN32
 if(!MoveFileExW(tmp.c_str(),dst.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){if(err)*err="MoveFileExW failed: "+std::to_string(GetLastError());return false;}return true;
#else
 std::error_code ec;fs::rename(tmp,dst,ec);if(ec){if(err)*err=ec.message();return false;}auto parent=dst.parent_path().empty()?fs::path("."):dst.parent_path();int fd=::open(parent.c_str(),O_RDONLY|O_DIRECTORY);if(fd>=0){(void)::fsync(fd);::close(fd);}return true;
#endif
}
Value stringArray(const std::vector<std::string>&v){Value::Array a;for(auto&s:v)a.emplace_back(s);return a;}
std::vector<std::string> getStringArray(const Value*v){std::vector<std::string>r;if(v&&v->isArray())for(auto&x:v->array())if(x.isString())r.push_back(x.string());return r;}
std::mutex& migrationMutex(){static std::mutex m;return m;}
std::map<std::uint32_t,MigrationHook>& migrationHooks(){static std::map<std::uint32_t,MigrationHook> h;return h;}
struct AutosaveCandidate { fs::path path; std::string name; std::uint64_t stamp{}; fs::file_time_type written; };
std::string normalizeSceneRelativePath(std::string path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.empty() || path.front()=='/' || path.starts_with("//") || path.find(':')!=std::string::npos)
        throw std::runtime_error("scene path must be relative to the project root");
    std::vector<std::string> parts;
    std::size_t begin=0;
    while(begin<=path.size()) {
        const auto end=path.find('/',begin);
        const auto part=path.substr(begin,end==std::string::npos?std::string::npos:end-begin);
        if(part=="..") throw std::runtime_error("scene path traversal is not allowed: "+path);
        if(!part.empty() && part!=".") parts.push_back(part);
        if(end==std::string::npos) break;
        begin=end+1;
    }
    if(parts.empty()) throw std::runtime_error("scene path is empty");
    std::string normalized;
    for(const auto& part:parts) { if(!normalized.empty()) normalized+='/'; normalized+=part; }
    auto extension=fs::path(normalized).extension().string();
    std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    if(extension!=".elevel" && extension!=".tscn" && extension!=".crylevel" && extension!=".scene" && extension!=".xml")
        throw std::runtime_error("unsupported build-scene format: "+extension);
    return normalized;
}
std::string lowerAscii(std::string value) {
    std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    return value;
}
[[nodiscard]] std::vector<AutosaveCandidate> collectAutosaves(const fs::path& projectFile){
    std::vector<AutosaveCandidate> items; const auto prefix=core::pathToUtf8(projectFile.stem())+".";
    std::error_code ec;
    for(fs::directory_iterator it(projectFile.parent_path()/".autosave",ec),end;!ec&&it!=end;it.increment(ec)){
        if(!it->is_regular_file(ec)||ec)continue;
        const auto name=core::pathToUtf8(it->path().filename());
        // Only genuine autosave snapshots: exclude .bak/.tmp/.lock siblings of a
        // collision or a torn atomic write, which recover() must never pick up.
        if(!name.starts_with(prefix)||it->path().extension()!=".autosave")continue;
        AutosaveCandidate c;c.path=it->path();c.name=name;c.written=it->last_write_time(ec);
        std::uint64_t parsed{};const auto digits=std::string_view(name).substr(prefix.size());
        auto [ptr,ok]=std::from_chars(digits.data(),digits.data()+digits.size(),parsed);
        if(ok==std::errc{})c.stamp=parsed;
        items.push_back(std::move(c));
    }
    // The filename stamp is authoritative and monotonic; mtime and name only break ties
    // deterministically (same-millisecond writes make mtime alone ambiguous).
    std::sort(items.begin(),items.end(),[](const AutosaveCandidate&a,const AutosaveCandidate&b){
        if(a.stamp!=b.stamp)return a.stamp>b.stamp;
        if(a.written!=b.written)return a.written>b.written;
        return a.name>b.name;});
    return items;
}
}
bool registerMigration(std::uint32_t fromVersion, MigrationHook hook){
    if(fromVersion==0 || !hook || fromVersion>=CurrentSchemaVersion) return false;
    std::lock_guard lock(migrationMutex());
    return migrationHooks().emplace(fromVersion,std::move(hook)).second;
}
bool migrateDocument(Value& root, std::string* error){
    try {
        if(!root.isObject()) throw std::runtime_error("project root must be a JSON object");
        std::uint32_t version{};
        if(!core::json::asUInt(root.get("schemaVersion"),version)) throw std::runtime_error("missing or invalid schemaVersion");
        if(version==0) throw std::runtime_error("schemaVersion 0 is invalid");
        if(version>CurrentSchemaVersion) throw std::runtime_error("project schema is newer than this engine");
        while(version<CurrentSchemaVersion){
            // Built-in migration: v1 -> v2 introduced explicit input/material dependency lists and settings.
            if(version==1){
                if(!root.get("inputMaps")) root["inputMaps"]=Value(Value::Array{});
                if(!root.get("materials")) root["materials"]=Value(Value::Array{});
                if(!root.get("settings")) root["settings"]=Value(Value::Object{});
            } else if(version==2) {
                // v3 adds Unity-style ordered Build Settings. Existing startScene becomes index 0.
                if(!root.get("scenes")) {
                    Value::Array scenes;
                    std::string start;
                    if(core::json::asString(root.get("startScene"),start) && !start.empty()) {
                        Value scene(Value::Object{}); scene["path"]=start; scene["enabled"]=true; scenes.push_back(std::move(scene));
                    }
                    root["scenes"]=Value(std::move(scenes));
                }
            } else {
                MigrationHook hook;
                { std::lock_guard lock(migrationMutex()); auto it=migrationHooks().find(version); if(it!=migrationHooks().end()) hook=it->second; }
                if(!hook) throw std::runtime_error("no migration registered for project schema " + std::to_string(version));
                std::string migrationError;
                if(!hook(root,migrationError)) throw std::runtime_error(migrationError.empty()?"project migration failed":migrationError);
            }
            ++version;
            root["schemaVersion"]=Value(static_cast<int>(version));
        }
        return true;
    } catch(const std::exception& e){ if(error)*error=e.what(); return false; }
}

bool normalizeBuildScenes(Project& project, std::string* error) {
    try {
        if(project.scenes.empty() && !project.startScene.empty())
            project.scenes.push_back({project.startScene,true});
        if(project.scenes.empty()) throw std::runtime_error("project must contain at least one build scene");
        std::set<std::string> unique;
        for(auto& scene:project.scenes) {
            scene.path=normalizeSceneRelativePath(std::move(scene.path));
            const auto key=lowerAscii(scene.path);
            if(!unique.insert(key).second) throw std::runtime_error("duplicate scene in Build Settings: "+scene.path);
        }
        if(!project.scenes.front().enabled) throw std::runtime_error("Build Settings scene index 0 is the startup scene and cannot be disabled");
        project.startScene=project.scenes.front().path;
        return true;
    } catch(const std::exception& e) { if(error)*error=e.what(); return false; }
}
const BuildScene* buildSceneAt(const Project& project, std::size_t index, bool enabledOnly) noexcept {
    if (!enabledOnly) return index < project.scenes.size() ? &project.scenes[index] : nullptr;
    std::size_t buildIndex = 0;
    for (const auto& scene : project.scenes) {
        if (!scene.enabled) continue;
        if (buildIndex == index) return &scene;
        ++buildIndex;
    }
    return nullptr;
}
std::optional<std::size_t> buildIndexForScene(const Project& project, std::string_view path) noexcept {
    try {
        const auto normalized=normalizeSceneRelativePath(std::string(path));
        const auto key=lowerAscii(normalized);
        std::size_t buildIndex = 0;
        for (const auto& scene : project.scenes) {
            if (!scene.enabled) continue;
            if (lowerAscii(scene.path) == key) return buildIndex;
            ++buildIndex;
        }
    } catch(...) {}
    return std::nullopt;
}
std::string serialize(const Project& input){
    Project p=input; std::string sceneError;
    if(!normalizeBuildScenes(p,&sceneError)) throw std::runtime_error(sceneError);
    Value root(Value::Object{});root["schemaVersion"]=Value(static_cast<int>(CurrentSchemaVersion));root["projectId"]=p.projectId.toString();root["name"]=p.name;root["version"]=p.version;root["startScene"]=p.startScene;
    Value::Array scenes; std::size_t buildIndex=0; for(const auto& scene:p.scenes){Value v(Value::Object{});v["path"]=scene.path;v["enabled"]=scene.enabled;v["index"]=scene.enabled?static_cast<double>(buildIndex++):-1.0;scenes.push_back(std::move(v));}root["scenes"]=std::move(scenes);
    Value::Array assets;for(const auto&a:p.assets){Value v(Value::Object{});v["guid"]=a.guid.toString();v["path"]=a.path;v["type"]=Value(static_cast<double>(a.type));assets.push_back(std::move(v));}root["assets"]=std::move(assets);root["inputMaps"]=stringArray(p.inputMaps);root["materials"]=stringArray(p.materialFiles);Value settings(Value::Object{});if(!p.worldManifest.empty())settings["worldManifest"]=p.worldManifest;root["settings"]=std::move(settings);return core::json::dump(root,2);
}
bool deserialize(std::string_view text,Project&out,Diagnostic*diag){try{auto root=core::json::Parser(text).parse();std::string migrationError;if(!migrateDocument(root,&migrationError))throw std::runtime_error(migrationError);Project p;std::uint32_t schema{};if(!core::json::asUInt(root.get("schemaVersion"),schema))throw std::runtime_error("missing or invalid schemaVersion");std::string x;if(!core::json::asString(root.get("projectId"),x)||!assetfmt::Guid::parseUuid(x,p.projectId))throw std::runtime_error("projectId must be a valid non-zero UUID");if(!core::json::asString(root.get("name"),p.name)||p.name.empty())throw std::runtime_error("project name is required");if(!core::json::asString(root.get("version"),p.version)||p.version.empty())p.version="0.1.0";if(!core::json::asString(root.get("startScene"),p.startScene))throw std::runtime_error("startScene is required");
    if(const auto* scenes=root.get("scenes")) { if(!scenes->isArray()) throw std::runtime_error("scenes must be an array"); for(const auto& entry:scenes->array()) { if(!entry.isObject()) throw std::runtime_error("scene entry must be an object"); BuildScene scene; if(!core::json::asString(entry.get("path"),scene.path)) throw std::runtime_error("build scene path is required"); if(const auto* enabled=entry.get("enabled")) { if(!enabled->isBool()) throw std::runtime_error("scene.enabled must be a boolean"); scene.enabled=enabled->boolean(); } p.scenes.push_back(std::move(scene)); } }

 if(auto a=root.get("assets")){if(!a->isArray())throw std::runtime_error("assets must be an array");for(const auto&v:a->array()){if(!v.isObject())throw std::runtime_error("asset entry must be an object");ProjectAsset asset;if(!core::json::asString(v.get("guid"),x))throw std::runtime_error("asset GUID missing");asset.guid=x;if(asset.guid.isZero())throw std::runtime_error("asset GUID invalid");if(!core::json::asString(v.get("path"),asset.path)||asset.path.empty())throw std::runtime_error("asset path missing");std::uint32_t type{};if(core::json::asUInt(v.get("type"),type))asset.type=static_cast<assetfmt::AssetType>(type);p.assets.push_back(std::move(asset));}}
 p.inputMaps=getStringArray(root.get("inputMaps"));p.materialFiles=getStringArray(root.get("materials"));if(const auto* settings=root.get("settings")){if(!settings->isObject())throw std::runtime_error("settings must be an object");if(const auto* world=settings->get("worldManifest")){if(!world->isString())throw std::runtime_error("settings.worldManifest must be a string");p.worldManifest=world->string();}}std::string sceneError;if(!normalizeBuildScenes(p,&sceneError))throw std::runtime_error(sceneError);p.schemaVersion=CurrentSchemaVersion;out=std::move(p);return true;
 }catch(const core::json::ParseError&e){if(diag){diag->message=e.what();diag->line=1;diag->column=e.offset+1;}return false;}catch(const std::exception&e){if(diag)diag->message=e.what();return false;}}
bool load(const fs::path&p,Project&out,Diagnostic*d){try{return deserialize(readText(p),out,d);}catch(const std::exception&e){if(d)d->message=e.what();return false;}}
bool saveAtomic(const fs::path&p,const Project&project,std::string*error){try{if(project.projectId.isZero())throw std::runtime_error("projectId must be a non-zero UUID");if(project.name.empty()||project.startScene.empty())throw std::runtime_error("project name and startScene are required");Project normalized=project;std::string sceneError;if(!normalizeBuildScenes(normalized,&sceneError))throw std::runtime_error(sceneError);if(!p.parent_path().empty())fs::create_directories(p.parent_path());auto tmp=p;tmp += ".tmp";auto bak=p;bak += ".bak";const auto json=serialize(normalized);{std::ofstream f(tmp,std::ios::binary|std::ios::trunc);if(!f)throw std::runtime_error("cannot create temporary project file");f.write(json.data(),static_cast<std::streamsize>(json.size()));f.flush();if(!f)throw std::runtime_error("project write failed");}syncPath(tmp);if(fs::exists(p)){std::error_code ec;fs::copy_file(p,bak,fs::copy_options::overwrite_existing,ec);if(ec)throw std::runtime_error("backup failed: "+ec.message());syncPath(bak);}std::string e;if(!replaceFile(tmp,p,&e))throw std::runtime_error(e);return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}
ProjectLock::ProjectLock(ProjectLock&&o)noexcept:path_(std::move(o.path_)),owns_(o.owns_){o.owns_=false;}ProjectLock&ProjectLock::operator=(ProjectLock&&o)noexcept{if(this!=&o){release();path_=std::move(o.path_);owns_=o.owns_;o.owns_=false;}return *this;}ProjectLock::~ProjectLock(){release();}
bool ProjectLock::acquire(const fs::path&projectFile,std::string*error){if(owns_)return true;path_=projectFile;path_ += ".lock";try{if(!path_.parent_path().empty())fs::create_directories(path_.parent_path());
#ifdef _WIN32
 HANDLE h=CreateFileW(path_.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);if(h==INVALID_HANDLE_VALUE){if(error)*error="project is already locked (or stale lock exists)";return false;}const auto msg="pid="+std::to_string(_getpid())+"\n";DWORD written=0;WriteFile(h,msg.data(),static_cast<DWORD>(msg.size()),&written,nullptr);FlushFileBuffers(h);CloseHandle(h);
#else
 int fd=::open(path_.c_str(),O_WRONLY|O_CREAT|O_EXCL,0644);if(fd<0){if(error)*error=errno==EEXIST?"project is already locked (or stale lock exists)":std::string("lock create failed: ")+std::strerror(errno);return false;}const auto msg="pid="+std::to_string(::getpid())+"\n";(void)::write(fd,msg.data(),msg.size());(void)::fsync(fd);::close(fd);
#endif
 owns_=true;return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}
void ProjectLock::release()noexcept{if(owns_){std::error_code ec;fs::remove(path_,ec);owns_=false;}}
ProjectStore::ProjectStore(fs::path p,std::size_t count)
    :path_(std::move(p)),autosaveCount_(std::max<std::size_t>(1,count)),journal_(core::pathFromUtf8(core::pathToUtf8(path_)+".journal")),snapshotPath_(core::pathFromUtf8(core::pathToUtf8(path_)+".snapshot")) {
#if IRRCRY_ENABLE_PROJECT_DELTA_JOURNAL
    journal::Snapshot base;std::string ignored;if(journal::BinarySnapshot::read(snapshotPath_,base,&ignored))journal_.setSequenceBase(base.lastSequence);
#endif
}
bool ProjectStore::open(Project&out,std::string*error){Diagnostic d;if(!load(path_,out,&d)){if(error)*error=d.message;return false;}return true;}
bool ProjectStore::save(const Project&p,std::string*error){return saveAtomic(path_,p,error);}
bool ProjectStore::appendDelta(journal::DeltaRecord record,std::uint64_t*sequence,std::string*error){
#if IRRCRY_ENABLE_PROJECT_DELTA_JOURNAL
    return journal_.append(std::move(record),sequence,error);
#else
    (void)record;(void)sequence;if(error)*error="project delta journaling is disabled";return false;
#endif
}
bool ProjectStore::recoverDeltas(journal::Snapshot&state,std::string*error) const {
#if IRRCRY_ENABLE_PROJECT_DELTA_JOURNAL
    state={};std::string why;if(fs::exists(snapshotPath_)&&!journal::BinarySnapshot::read(snapshotPath_,state,&why)){if(error)*error=why;return false;}
    auto replay=journal_.replay(state.lastSequence,&why);if(!why.empty()){if(error)*error=why;return false;}
    for(auto&delta:replay.records){
        if(delta.kind==journal::DeltaKind::DeleteEntity){state.records.erase(std::remove_if(state.records.begin(),state.records.end(),[&](const auto&r){return r.entityId==delta.entityId;}),state.records.end());continue;}
        if(delta.kind==journal::DeltaKind::PrefabBatch &&
           (delta.key=="prefab.batch.v1" || delta.key=="entity.batch.v1")){
            std::string batchError;
            const auto batch=journal::parsePrefabBatch(delta.payload,&batchError);
            if(!batch){if(error)*error="invalid atomic entity batch journal record: "+batchError;return false;}
            if(batch->operation==journal::PrefabBatchOperation::Delete){
                for(const auto&entity:batch->entities)
                    state.records.erase(std::remove_if(state.records.begin(),state.records.end(),[&](const auto&r){return r.entityId==entity.entityId;}),state.records.end());
            }else{
                for(const auto&entity:batch->entities){
                    auto create=journal::makeEntityCreateRecord(entity);
                    auto it=std::find_if(state.records.begin(),state.records.end(),[&](const auto&r){return r.entityId==create.entityId&&r.kind==create.kind&&r.key==create.key;});
                    if(it==state.records.end())state.records.push_back(std::move(create));else *it=std::move(create);
                }
            }
            continue;
        }
        auto it=std::find_if(state.records.begin(),state.records.end(),[&](const auto&r){return r.entityId==delta.entityId&&r.kind==delta.kind&&r.key==delta.key;});
        if(it==state.records.end())state.records.push_back(delta);else *it=delta;
    }
    state.lastSequence=std::max(state.lastSequence,replay.lastSequence);return true;
#else
    (void)state;if(error)*error="project delta journaling is disabled";return false;
#endif
}
bool ProjectStore::compactDeltas(journal::Snapshot state,std::string*error){
#if IRRCRY_ENABLE_PROJECT_DELTA_JOURNAL
    const auto highWater=journal_.lastSequence();state.lastSequence=std::max(state.lastSequence,highWater);
    if(!journal::BinarySnapshot::writeAtomic(snapshotPath_,state,error))return false;
    return journal_.reset(state.lastSequence,error);
#else
    (void)state;if(error)*error="project delta journaling is disabled";return false;
#endif
}
bool ProjectStore::autosave(const Project&p,std::string*error){try{auto dir=path_.parent_path()/".autosave";fs::create_directories(dir);auto stamp=static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    // Two autosaves inside one clock millisecond would map to the same file name; the
    // colliding save then rolls the older snapshot to a .bak and breaks newest-first
    // recovery. Bump the stamp until the name is free so names stay strictly monotonic.
    auto file=dir/core::pathFromUtf8(core::pathToUtf8(path_.stem())+"."+std::to_string(stamp)+".eproj.autosave");
    for(std::uint64_t bump=0;fs::exists(file)&&bump<1000;++bump){++stamp;file=dir/core::pathFromUtf8(core::pathToUtf8(path_.stem())+"."+std::to_string(stamp)+".eproj.autosave");}
    if(fs::exists(file))throw std::runtime_error("autosave name collision could not be resolved");
    if(!saveAtomic(file,p,error))return false;
    auto items=collectAutosaves(path_);
    for(std::size_t i=autosaveCount_;i<items.size();++i){std::error_code ec;fs::remove(items[i].path,ec);}
    return true;}catch(const std::exception&e){if(error)*error=e.what();return false;}}
bool ProjectStore::recover(Project&out,std::string*from,std::string*error){try{auto items=collectAutosaves(path_);
    if(items.empty())throw std::runtime_error("no valid autosave snapshot found");
    for(const auto&candidate:items){Diagnostic d;if(load(candidate.path,out,&d)){if(from)*from=core::pathToUtf8(candidate.path);return true;}}
    throw std::runtime_error("no valid autosave snapshot found");}catch(const std::exception&e){if(error)*error=e.what();return false;}}
std::optional<fs::path> ProjectStore::latestAutosavePath() const {
    try {
        const auto items = collectAutosaves(path_);
        if (items.empty()) return std::nullopt;
        return items.front().path;
    } catch (...) {
        return std::nullopt;
    }
}
} // namespace irrcry::project
