#include "graph/NodeRegistry.h"
#include <algorithm>
#include <cmath>
#include <utility>
namespace irrcry::graph {
namespace {
NodeDescriptor node(std::string id,std::string title,std::string description,std::vector<PortSpec> in,std::vector<PortSpec> out,NodeExecuteCallback fn){NodeDescriptor d;d.typeId=std::move(id);d.title=std::move(title);d.category="Color";d.description=std::move(description);d.isPureDataNode=true;d.inputs=std::move(in);d.outputs=std::move(out);d.execute=std::move(fn);return d;}
core::Vec4 clampColor(core::Vec4 c){return {std::clamp(c.x,0.0f,1.0f),std::clamp(c.y,0.0f,1.0f),std::clamp(c.z,0.0f,1.0f),std::clamp(c.w,0.0f,1.0f)};}
core::Vec4 hsvToRgb(core::Vec4 c){float h=c.x-std::floor(c.x),s=std::clamp(c.y,0.0f,1.0f),v=std::clamp(c.z,0.0f,1.0f);const float i=std::floor(h*6.0f),f=h*6.0f-i,p=v*(1-s),q=v*(1-f*s),t=v*(1-(1-f)*s);switch(static_cast<int>(i)%6){case 0:return {v,t,p,c.w};case 1:return {q,v,p,c.w};case 2:return {p,v,t,c.w};case 3:return {p,q,v,c.w};case 4:return {t,p,v,c.w};default:return {v,p,q,c.w};}}
core::Vec4 rgbToHsv(core::Vec4 c){const float mx=std::max({c.x,c.y,c.z}),mn=std::min({c.x,c.y,c.z}),d=mx-mn;float h=0;if(d>1e-8f){if(mx==c.x)h=std::fmod((c.y-c.z)/d,6.0f);else if(mx==c.y)h=(c.z-c.x)/d+2.0f;else h=(c.x-c.y)/d+4.0f;h/=6.0f;if(h<0)h+=1;}return {h,mx<=1e-8f?0.0f:d/mx,mx,c.w};}
}
void registerColorMathNodes(NodeRegistry& r){
 r.registerNode(node("Color:RGBA","Combine Color","Construct an RGBA color from normalized channels.",{PortSpec::floating("R",0),PortSpec::floating("G",0),PortSpec::floating("B",0),PortSpec::floating("A",1)},{PortSpec::vec4("Color",{0,0,0,1})},[](NodeExecutionContext& c){c.setOutput("Color",PortValue::makeVec4(clampColor({c.getInput("R").asFloat(),c.getInput("G").asFloat(),c.getInput("B").asFloat(),c.getInput("A").asFloat()})));}));
 r.registerNode(node("Color:Separate","Separate Color","Split RGBA channels.",{PortSpec::vec4("Color",{1,1,1,1})},{PortSpec::floating("R",1),PortSpec::floating("G",1),PortSpec::floating("B",1),PortSpec::floating("A",1)},[](NodeExecutionContext& c){auto v=c.getInput("Color").asVec4();c.setOutput("R",PortValue::makeFloat(v.x));c.setOutput("G",PortValue::makeFloat(v.y));c.setOutput("B",PortValue::makeFloat(v.z));c.setOutput("A",PortValue::makeFloat(v.w));}));
 r.registerNode(node("Color:Mix","Mix Color","Linearly interpolate two RGBA colors.",{PortSpec::vec4("A",{0,0,0,1}),PortSpec::vec4("B",{1,1,1,1}),PortSpec::floating("Factor",0.5f)},{PortSpec::vec4("Color",{0.5f,0.5f,0.5f,1})},[](NodeExecutionContext& c){auto a=c.getInput("A").asVec4(),b=c.getInput("B").asVec4();float t=std::clamp(c.getInput("Factor").asFloat(),0.0f,1.0f);c.setOutput("Color",PortValue::makeVec4({a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,a.w+(b.w-a.w)*t}));}));
 r.registerNode(node("Color:HSVToRGB","HSV to RGB","Convert normalized HSV color to RGB.",{PortSpec::vec4("HSV",{0,0,1,1})},{PortSpec::vec4("RGBA",{1,1,1,1})},[](NodeExecutionContext& c){c.setOutput("RGBA",PortValue::makeVec4(hsvToRgb(c.getInput("HSV").asVec4())));}));
 r.registerNode(node("Color:RGBToHSV","RGB to HSV","Convert RGB color to normalized HSV.",{PortSpec::vec4("RGBA",{1,1,1,1})},{PortSpec::vec4("HSV",{0,0,1,1})},[](NodeExecutionContext& c){c.setOutput("HSV",PortValue::makeVec4(rgbToHsv(c.getInput("RGBA").asVec4())));}));
 r.registerNode(node("Color:BrightnessContrast","Brightness Contrast","Adjust color brightness and contrast around middle gray.",{PortSpec::vec4("Color",{0.5f,0.5f,0.5f,1}),PortSpec::floating("Brightness",0),PortSpec::floating("Contrast",1)},{PortSpec::vec4("Color",{0.5f,0.5f,0.5f,1})},[](NodeExecutionContext& c){auto v=c.getInput("Color").asVec4();const float b=c.getInput("Brightness").asFloat(),k=std::max(0.0f,c.getInput("Contrast").asFloat());auto adjust=[&](float x){return std::clamp((x-0.5f)*k+0.5f+b,0.0f,1.0f);};c.setOutput("Color",PortValue::makeVec4({adjust(v.x),adjust(v.y),adjust(v.z),v.w}));}));
}
} // namespace irrcry::graph
