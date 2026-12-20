#pragma once
#include "core/Types.h"
#include "assets_format/EAsset.h"
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <filesystem>
#include <unordered_map>
#include <vector>
namespace irrcry::runtime {
using WidgetId=std::uint32_t;
enum class WidgetEventType:std::uint8_t{PointerEnter,PointerLeave,PointerDown,PointerUp,Click,FocusGained,FocusLost,ValueChanged};
enum class WidgetType:std::uint8_t{Canvas,Panel,Image,Text,Button,Toggle,Slider,ProgressBar,InputField,Dropdown,ScrollView,VerticalBox,HorizontalBox,GridLayout,Overlay};
struct WidgetEvent{WidgetEventType type{WidgetEventType::Click};WidgetId widget{};float x{},y{};};
struct Insets{float left{},top{},right{},bottom{};};
struct UIAnchor{core::Vec2 min{0,0},max{0,0},pivot{0,0};};
struct RuntimeWidget final{
 WidgetId id{},parent{};core::Rect2D bounds{};int zOrder{};bool visible{true},enabled{true},hitTestVisible{true};std::string name;
 WidgetType type{WidgetType::Panel};UIAnchor anchors{};Insets margins{},padding{};core::Vec2 preferredSize{100,30};float flexGrow{};std::uint32_t gridColumns{2};
 std::string text,texture;core::ColorRGBA color{255,255,255,255};bool focusable{false},focused{false},checked{false};float value{},minValue{},maxValue{1};bool nineSlice{false};Insets slice{};
};
struct UITheme final{core::ColorRGBA panel{36,39,45,245},text{235,238,242,255},accent{70,135,220,255},disabled{120,120,125,180};float fontSize{16};float spacing{4};};
struct UIVertex final{float x{},y{},u{},v{};core::ColorRGBA color{};};
struct UIBatch final{std::string texture;std::vector<UIVertex>vertices;std::vector<std::uint32_t>indices;};
struct UITextCommand final{core::Rect2D rect;std::string text;core::ColorRGBA color;float fontSize{};};
class RuntimeUI final{
public:
 using EventCallback=std::function<void(const WidgetEvent&)>;
 WidgetId addWidget(RuntimeWidget);bool removeWidget(WidgetId);bool setVisible(WidgetId,bool);bool setEnabled(WidgetId,bool);bool setBounds(WidgetId,core::Rect2D);bool setText(WidgetId,std::string);bool setValue(WidgetId,float);void setEventCallback(EventCallback cb){callback_=std::move(cb);}void setTheme(UITheme t){theme_=t;markDirty();}const UITheme&theme()const noexcept{return theme_;}
 void setViewport(float width,float height);bool layout();void pointerMove(float x,float y);void pointerDown(float x,float y);void pointerUp(float x,float y);void clear();
 [[nodiscard]]WidgetId hitTest(float x,float y)const noexcept;[[nodiscard]]const RuntimeWidget*find(WidgetId id)const noexcept;[[nodiscard]]std::size_t widgetCount()const noexcept{return widgets_.size();}
 [[nodiscard]]const std::vector<UIBatch>&buildBatches();[[nodiscard]]const std::vector<UITextCommand>&textCommands()const noexcept{return textCommands_;}
 bool focus(WidgetId);bool focusNext(bool reverse=false);[[nodiscard]]WidgetId focused()const noexcept{return focused_;}
 [[nodiscard]]std::string serializeLayout()const;bool deserializeLayout(std::string_view,std::string*error=nullptr);bool saveLayoutAsset(const std::filesystem::path&,assetfmt::Guid,std::string*error=nullptr)const;
private:
 void emitEvent(WidgetEventType,WidgetId,float,float)const;bool visibleThroughParents(const RuntimeWidget&)const noexcept;void markDirty();void layoutChildren(WidgetId,const core::Rect2D&);void addQuad(UIBatch&,const core::Rect2D&,core::ColorRGBA,float u0=0,float v0=0,float u1=1,float v1=1);void addNineSlice(UIBatch&,const RuntimeWidget&,core::ColorRGBA);std::unordered_map<WidgetId,RuntimeWidget>widgets_;WidgetId nextId_{1},hovered_{},pressed_{},focused_{};EventCallback callback_;UITheme theme_{};float viewportW_{1280},viewportH_{720};bool layoutDirty_{true},batchDirty_{true};std::vector<UIBatch>batches_;std::vector<UITextCommand>textCommands_;
};
} // namespace irrcry::runtime
