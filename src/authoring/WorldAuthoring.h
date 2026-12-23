#pragma once
#include "world_tools/WorldAuthoring.h"
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace irrcry::authoring::terrain {
struct Tile final { std::uint32_t x{},z{}; std::uint32_t detailLevel{}; std::string material; bool dirty{true}; };
class Document final {
public: worldtools::HeightField heightfield; std::uint32_t tileCells{32};
    void refineTiles(); bool setTileMaterial(std::uint32_t tileX,std::uint32_t tileZ,std::string material);
    [[nodiscard]] std::string toJson() const;
    bool fromJson(std::string_view json,std::string* error=nullptr);
    bool exportObj(const std::filesystem::path& path,float cellSize=1.0f,std::string* error=nullptr)const;
    [[nodiscard]] const std::vector<Tile>& tiles()const noexcept{return tiles_;}
private:std::vector<Tile>tiles_;
};
}

namespace irrcry::authoring::vegetation {
struct Instance final { std::uint64_t id{}; std::string asset; core::Vec3 position{}; float yaw{}; float scale{1}; float bend{}; };
struct Settings final { worldtools::ScatterSettings scatter{}; float touchBendRadius{1.5f}; float touchBendStrength{1.0f}; float windBendStrength{0.25f}; float windFrequency{1.0f}; std::size_t maximumInstances{250000}; };
class Layer final {
public: bool configure(std::string asset,Settings settings); std::size_t paint(const worldtools::HeightField& terrain,core::Vec3 center,std::size_t count,const worldtools::ScalarSampler& mask={}); std::size_t erase(core::Vec3 center,float radius);
    void touch(core::Vec3 position,float strength); void updateWind(float timeSeconds,core::Vec3 direction,float strength);
    void conformToTerrain(const worldtools::HeightField& terrain);
    [[nodiscard]] std::string toJson() const;
    bool fromJson(std::string_view json,std::string* error=nullptr);
    [[nodiscard]] const std::vector<Instance>& instances()const noexcept{return instances_;}
    [[nodiscard]] std::string_view asset()const noexcept{return asset_;}
private:std::string asset_;Settings settings_{};std::vector<Instance>instances_;std::uint64_t nextId_{1};
};
}
