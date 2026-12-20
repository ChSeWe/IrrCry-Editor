#pragma once
#include "core/Types.h"
#include <cstdint>
#include <vector>
namespace irrcry::scene2d {
struct SpriteRect { std::uint32_t id{}; int width{},height{}; int x{},y{}; };
struct AtlasResult { int width{},height{}; std::vector<SpriteRect> sprites; bool valid{}; };
AtlasResult packAtlas(std::vector<SpriteRect> sprites,int maxWidth=2048,int maxHeight=2048,int padding=2);
std::vector<core::Vec2> gridSlice(int textureWidth,int textureHeight,int cellWidth,int cellHeight);
std::vector<SpriteRect> gridSliceRects(int textureWidth, int textureHeight, int cellWidth, int cellHeight, std::uint32_t firstId = 0);
std::vector<core::Vec2> nineSliceQuad(float width,float height,float left,float top,float right,float bottom);
} // namespace
