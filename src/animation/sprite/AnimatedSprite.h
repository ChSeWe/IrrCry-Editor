#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
namespace irrcry::animation::sprite {
enum class PlaybackMode : std::uint8_t { Loop, PingPong, OneShot };
struct Frame { std::string texture; float u0{0},v0{0},u1{1},v1{1}; float duration{0}; std::vector<std::string> events; };
struct Clip { std::string name; float fps{12}; PlaybackMode mode{PlaybackMode::Loop}; int startFrame{0}; std::vector<Frame> frames; };
struct SpriteFrames { std::uint32_t version{1}; std::vector<Clip> clips; const Clip* find(const std::string& n) const; bool validate(std::string* error=nullptr) const; std::string toJson() const; static bool fromJson(const std::string&,SpriteFrames&,std::string* error=nullptr); };
struct Player { int frame{0}; int direction{1}; float accumulator{0}; bool playing{false}; bool flipH{false},flipV{false}; };
using EventCallback=std::function<void(const std::string&)>;
void play(const Clip&,Player&,bool restart=true);
void advance(const Clip&,Player&,float deltaSeconds,const EventCallback& emit = EventCallback{});
} // namespace
