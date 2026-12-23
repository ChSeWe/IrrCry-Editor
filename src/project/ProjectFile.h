#pragma once
#include "assets_format/EAsset.h"
#include "core/Json.h"
#include "project/journal/DeltaJournal.h"
#include "project/journal/BinarySnapshot.h"
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <cstdint>
#include <vector>

namespace irrcry::project {
inline constexpr std::uint32_t CurrentSchemaVersion=3;
using MigrationHook = std::function<bool(core::json::Value&, std::string&)>;
// Register a pure JSON schema migration from version N to N+1. Registration is thread-safe.
bool registerMigration(std::uint32_t fromVersion, MigrationHook hook);
bool migrateDocument(core::json::Value& root, std::string* error=nullptr);
struct ProjectAsset final { assetfmt::Guid guid{}; std::string path; assetfmt::AssetType type{assetfmt::AssetType::Unknown}; };
/** Ordered Build Settings entry. The vector position is the stable build index: 0 is the startup scene. */
struct BuildScene final { std::string path; bool enabled{true}; };
struct Project final {
    std::uint32_t schemaVersion{CurrentSchemaVersion};
    assetfmt::Guid projectId{};
    std::string name{"Untitled"};
    std::string version{"0.1.0"};
    std::string startScene;
    std::vector<BuildScene> scenes; // Unity-style Build Settings order; scene 0 is always the startup scene.
    std::string worldManifest; // Optional Rev.7 streaming manifest, relative to the project root.
    std::vector<ProjectAsset> assets;
    std::vector<std::string> inputMaps;
    std::vector<std::string> materialFiles;
};
struct Diagnostic final { std::size_t line{1},column{1};std::string message; };
/** Validate and normalize the ordered scene list. If an older project has no list, startScene becomes index 0. */
bool normalizeBuildScenes(Project&, std::string* error=nullptr);
/** Resolve an enabled scene by its stable Build Settings index. */
[[nodiscard]] const BuildScene* buildSceneAt(const Project&, std::size_t buildIndex, bool enabledOnly=true) noexcept;
[[nodiscard]] std::optional<std::size_t> buildIndexForScene(const Project&, std::string_view path) noexcept;
std::string serialize(const Project&);
bool deserialize(std::string_view,Project&,Diagnostic* error=nullptr);
bool load(const std::filesystem::path&,Project&,Diagnostic* error=nullptr);
bool saveAtomic(const std::filesystem::path&,const Project&,std::string* error=nullptr);

class ProjectLock final {
public:
    ProjectLock()=default;ProjectLock(const ProjectLock&)=delete;ProjectLock&operator=(const ProjectLock&)=delete;
    ProjectLock(ProjectLock&&) noexcept;ProjectLock&operator=(ProjectLock&&) noexcept;~ProjectLock();
    bool acquire(const std::filesystem::path& projectFile,std::string* error=nullptr);
    void release() noexcept;[[nodiscard]] bool owns()const noexcept{return owns_;}
private:std::filesystem::path path_;bool owns_{};
};
class ProjectStore final {
public:
    explicit ProjectStore(std::filesystem::path projectFile,std::size_t autosaveCount=5);
    bool open(Project&,std::string* error=nullptr);
    bool save(const Project&,std::string* error=nullptr);
    bool autosave(const Project&,std::string* error=nullptr);
    bool appendDelta(journal::DeltaRecord record,std::uint64_t* sequence=nullptr,std::string* error=nullptr);
    bool recoverDeltas(journal::Snapshot& state,std::string* error=nullptr) const;
    bool compactDeltas(journal::Snapshot state,std::string* error=nullptr);
    bool recover(Project&,std::string* recoveredFrom=nullptr,std::string* error=nullptr);
    [[nodiscard]] std::optional<std::filesystem::path> latestAutosavePath() const;
    bool acquireLock(std::string* error=nullptr){return lock_.acquire(path_,error);}
    void releaseLock() noexcept{lock_.release();}
    [[nodiscard]] const std::filesystem::path& path()const noexcept{return path_;}
private:std::filesystem::path path_;std::size_t autosaveCount_;ProjectLock lock_;journal::DeltaJournal journal_;std::filesystem::path snapshotPath_;
};
} // namespace irrcry::project
