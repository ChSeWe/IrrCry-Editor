#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace irrcry::authoring::facial {
struct Key final { float time{}; float value{}; };
struct MorphTarget final { std::string name; float minimum{}; float maximum{1.0f}; };
struct Track final { std::string morph; std::vector<Key> keys; };
struct Expression final { std::string name; std::map<std::string,float,std::less<>> weights; };
struct Sequence final { std::string name; float duration{1.0f}; std::vector<Track> tracks; };
class FaceRig final {
public: bool addMorph(MorphTarget morph); bool addExpression(Expression expression); bool setSequence(Sequence sequence);
    [[nodiscard]] std::optional<float> sample(std::string_view morph,float time)const;
    [[nodiscard]] std::map<std::string,float,std::less<>> samplePose(float time,const std::vector<std::pair<std::string,float>>& activeExpressions={})const;
    [[nodiscard]] std::string toJson()const;
    bool fromJson(std::string_view json,std::string* error=nullptr);
    [[nodiscard]] std::vector<std::string> validate()const;
    [[nodiscard]] const std::vector<MorphTarget>& morphs()const noexcept{return morphs_;}
    [[nodiscard]] const std::vector<Expression>& expressions()const noexcept{return expressions_;}
private: std::vector<MorphTarget>morphs_;std::vector<Expression>expressions_;std::optional<Sequence>sequence_;
};
}

namespace irrcry::authoring::mannequin {
struct Tag final { std::string name; bool global{true}; };
struct Option final { std::string name; std::vector<std::string> animationClips; std::vector<std::string> requiredTags; std::vector<std::string> forbiddenTags; float duration{0.0f}; };
struct Fragment final { std::string name; std::vector<Option> options; };
struct Request final { std::string fragment; std::vector<std::string> activeTags; std::uint32_t variationSeed{}; };
struct Selection final { std::string fragment; std::string option; std::vector<std::string> clips; float duration{}; };
class FragmentDatabase final {
public: bool addTag(Tag tag); bool addFragment(Fragment fragment); bool removeFragment(std::string_view name);
    [[nodiscard]] std::optional<Selection> select(const Request& request)const;
    [[nodiscard]] std::vector<std::string> validate()const;
    [[nodiscard]] std::string toJson()const;
    bool fromJson(std::string_view json,std::string* error=nullptr);
    [[nodiscard]] const std::vector<Fragment>& fragments()const noexcept{return fragments_;}
private: std::vector<Tag>tags_;std::vector<Fragment>fragments_;
};
}
