#include "graph/NodeRegistry.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <utility>

namespace irrcry::graph {
namespace {
constexpr float kEpsilon = 1.0e-7f;
float length(core::Vec3 v) noexcept { return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z); }
core::Vec3 normalize(core::Vec3 v) noexcept { const float n=length(v); return n>kEpsilon?v*(1.0f/n):core::Vec3{}; }
core::Vec3 cross(core::Vec3 a, core::Vec3 b) noexcept { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
core::Vec3 rotateXYZ(core::Vec3 v, core::Vec3 r) noexcept {
    constexpr float k=0.01745329251994329577f;
    const float sx=std::sin(r.x*k),cx=std::cos(r.x*k),sy=std::sin(r.y*k),cy=std::cos(r.y*k),sz=std::sin(r.z*k),cz=std::cos(r.z*k);
    const core::Vec3 a{v.x,v.y*cx-v.z*sx,v.y*sx+v.z*cx};
    const core::Vec3 b{a.x*cy+a.z*sy,a.y,-a.x*sy+a.z*cy};
    return {b.x*cz-b.y*sz,b.x*sz+b.y*cz,b.z};
}
NodeDescriptor makeNode(std::string id,std::string title,std::string category,std::string description,
                         std::vector<PortSpec> inputs,std::vector<PortSpec> outputs,NodeExecuteCallback fn) {
    NodeDescriptor d; d.typeId=std::move(id);d.title=std::move(title);d.category=std::move(category);d.description=std::move(description);
    d.isPureDataNode=true;d.inputs=std::move(inputs);d.outputs=std::move(outputs);d.execute=std::move(fn);return d;
}
GeometryPtr cloneGeometry(const GeometryPtr& src) { return src?std::make_shared<GeometryData>(*src):std::make_shared<GeometryData>(); }
void calculateNormals(GeometryData& g) {
    g.normals.assign(g.positions.size(),{});
    for(std::size_t i=0;i+2<g.indices.size();i+=3){const auto a=g.indices[i],b=g.indices[i+1],c=g.indices[i+2];const auto n=cross(g.positions[b]-g.positions[a],g.positions[c]-g.positions[a]);g.normals[a]=g.normals[a]+n;g.normals[b]=g.normals[b]+n;g.normals[c]=g.normals[c]+n;}
    for(auto& n:g.normals)n=normalize(n);
}
GeometryPtr makeCube(float size) {
    const float h=std::max(0.0001f,std::abs(size))*0.5f;
    auto g=std::make_shared<GeometryData>();
    g->positions={{-h,-h,-h},{h,-h,-h},{h,h,-h},{-h,h,-h},{-h,-h,h},{h,-h,h},{h,h,h},{-h,h,h}};
    g->indices={0,2,1,0,3,2,4,5,6,4,6,7,0,1,5,0,5,4,2,3,7,2,7,6,1,2,6,1,6,5,3,0,4,3,4,7};
    calculateNormals(*g);return g;
}
GeometryPtr makeGrid(int xs,int zs,float width,float depth) {
    xs=std::clamp(xs,1,256);zs=std::clamp(zs,1,256);
    auto g=std::make_shared<GeometryData>();g->positions.reserve(static_cast<std::size_t>(xs + 1) * static_cast<std::size_t>(zs + 1));g->indices.reserve(static_cast<std::size_t>(xs) * static_cast<std::size_t>(zs) * 6u);
    for(int z=0;z<=zs;++z)for(int x=0;x<=xs;++x)g->positions.emplace_back((static_cast<float>(x) / static_cast<float>(xs)-0.5f)*width,0.0f,(static_cast<float>(z) / static_cast<float>(zs)-0.5f)*depth);
    for(int z=0;z<zs;++z)for(int x=0;x<xs;++x){const auto a=static_cast<std::uint32_t>(z*(xs+1)+x),b=a+1,c=a+static_cast<std::uint32_t>(xs+1),d=c+1;g->indices.insert(g->indices.end(),{a,c,b,b,c,d});}
    calculateNormals(*g);return g;
}
GeometryPtr makeSphere(unsigned segments,unsigned rings,float radius) {
    segments=std::clamp(segments,3u,128u);rings=std::clamp(rings,2u,64u);radius=std::max(0.0001f,std::abs(radius));
    auto g=std::make_shared<GeometryData>();
    constexpr float pi=3.14159265358979323846f;
    for(unsigned y=0;y<=rings;++y){const float v=static_cast<float>(y) / static_cast<float>(rings),phi=v*pi;for(unsigned x=0;x<=segments;++x){const float u=static_cast<float>(x) / static_cast<float>(segments),theta=u*2*pi;g->positions.emplace_back(radius*std::sin(phi)*std::cos(theta),radius*std::cos(phi),radius*std::sin(phi)*std::sin(theta));}}
    for(unsigned y=0;y<rings;++y)for(unsigned x=0;x<segments;++x){const auto a=y*(segments+1)+x,b=a+1,c=a+segments+1,d=c+1;g->indices.insert(g->indices.end(),{a,c,b,b,c,d});}
    calculateNormals(*g);return g;
}
GeometryPtr makeCylinder(unsigned segments,float radius,float depth,bool cone){
    segments=std::clamp(segments,3u,128u);radius=std::max(0.0001f,std::abs(radius));depth=std::max(0.0001f,std::abs(depth));auto g=std::make_shared<GeometryData>();constexpr float pi=3.14159265358979323846f;const float h=depth*0.5f;
    for(unsigned i=0;i<segments;++i){const float a=2.0f*pi*static_cast<float>(i) / static_cast<float>(segments);const float x=std::cos(a)*radius,z=std::sin(a)*radius;g->positions.emplace_back(x,-h,z);if(!cone)g->positions.emplace_back(x,h,z);}
    if(cone){const auto apex=static_cast<std::uint32_t>(g->positions.size());g->positions.emplace_back(0,h,0);for(unsigned i=0;i<segments;++i){const auto next=(i+1)%segments;g->indices.insert(g->indices.end(),{i,next,apex});}}
    else for(unsigned i=0;i<segments;++i){const auto next=(i+1)%segments;const auto a=2*i,b=2*next,c=a+1,d=b+1;g->indices.insert(g->indices.end(),{a,c,b,b,c,d});}
    const auto center=static_cast<std::uint32_t>(g->positions.size());g->positions.emplace_back(0,-h,0);for(unsigned i=0;i<segments;++i){const auto next=(i+1)%segments;g->indices.insert(g->indices.end(),{center,static_cast<std::uint32_t>(cone?i:2*i),static_cast<std::uint32_t>(cone?next:2*next)});}
    if(!cone){const auto topCenter=static_cast<std::uint32_t>(g->positions.size());g->positions.emplace_back(0,h,0);for(unsigned i=0;i<segments;++i){const auto next=(i+1)%segments;g->indices.insert(g->indices.end(),{topCenter,static_cast<std::uint32_t>(2*next+1),static_cast<std::uint32_t>(2*i+1)});}}
    calculateNormals(*g);return g;
}
GeometryPtr makeIcosphere(unsigned subdivisions,float radius){
    radius=std::max(0.0001f,std::abs(radius));subdivisions=std::min(subdivisions,4u);auto g=std::make_shared<GeometryData>();const float t=(1.0f+std::sqrt(5.0f))*0.5f;
    const core::Vec3 base[]={{-1,t,0},{1,t,0},{-1,-t,0},{1,-t,0},{0,-1,t},{0,1,t},{0,-1,-t},{0,1,-t},{t,0,-1},{t,0,1},{-t,0,-1},{-t,0,1}};
    for(auto p:base)g->positions.push_back(normalize(p)*radius);
    const std::uint32_t faces[]={0,11,5,0,5,1,0,1,7,0,7,10,0,10,11,1,5,9,5,11,4,11,10,2,10,7,6,7,1,8,3,9,4,3,4,2,3,2,6,3,6,8,3,8,9,4,9,5,2,4,11,6,2,10,8,6,7,9,8,1};
    g->indices.assign(std::begin(faces),std::end(faces));
    for(unsigned level=0;level<subdivisions;++level){std::unordered_map<std::uint64_t,std::uint32_t> cache;auto midpoint=[&](std::uint32_t a,std::uint32_t b){const auto lo=std::min(a,b),hi=std::max(a,b);const std::uint64_t key=(static_cast<std::uint64_t>(lo)<<32)|hi;if(auto it=cache.find(key);it!=cache.end())return it->second;const auto index=static_cast<std::uint32_t>(g->positions.size());g->positions.push_back(normalize(g->positions[a]+g->positions[b])*radius);cache.emplace(key,index);return index;};std::vector<std::uint32_t> next;next.reserve(g->indices.size()*4);for(std::size_t i=0;i<g->indices.size();i+=3){const auto a=g->indices[i],b=g->indices[i+1],c=g->indices[i+2],ab=midpoint(a,b),bc=midpoint(b,c),ca=midpoint(c,a);next.insert(next.end(),{a,ab,ca, b,bc,ab, c,ca,bc, ab,bc,ca});}g->indices=std::move(next);}
    calculateNormals(*g);return g;
}
}

void registerGeometryNodes(NodeRegistry& r) {
    r.registerNode(makeNode("Geometry:Cube","Mesh Cube","Geometry / Primitives","Create a triangulated cube mesh.",
        {PortSpec::floating("Size",1.0f)},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){c.setOutput("Geometry",PortValue::makeGeometry(makeCube(c.getInput("Size").asFloat())));}));
    r.registerNode(makeNode("Geometry:Grid","Mesh Grid","Geometry / Primitives","Create a regular XZ plane with quad cells triangulated.",
        {PortSpec::integer("X Segments",8),PortSpec::integer("Z Segments",8),PortSpec::floating("Width",2.0f),PortSpec::floating("Depth",2.0f)},
        {PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){c.setOutput("Geometry",PortValue::makeGeometry(makeGrid(static_cast<int>(c.getInput("X Segments").asInt()),static_cast<int>(c.getInput("Z Segments").asInt()),c.getInput("Width").asFloat(),c.getInput("Depth").asFloat())));}));
    r.registerNode(makeNode("Geometry:UVSphere","UV Sphere","Geometry / Primitives","Create a UV sphere with configurable segments and rings.",
        {PortSpec::integer("Segments",24),PortSpec::integer("Rings",12),PortSpec::floating("Radius",1.0f)},
        {PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){c.setOutput("Geometry",PortValue::makeGeometry(makeSphere(static_cast<unsigned>(std::max<std::int64_t>(3,c.getInput("Segments").asInt())),static_cast<unsigned>(std::max<std::int64_t>(2,c.getInput("Rings").asInt())),c.getInput("Radius").asFloat())));}));
    r.registerNode(makeNode("Geometry:Icosphere","Icosphere","Geometry / Primitives","Create a subdivision-based icosphere with shared edge vertices.",
        {PortSpec::integer("Subdivisions",2),PortSpec::floating("Radius",1.0f)},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){c.setOutput("Geometry",PortValue::makeGeometry(makeIcosphere(static_cast<unsigned>(std::max<std::int64_t>(0,c.getInput("Subdivisions").asInt())),c.getInput("Radius").asFloat())));}));
    r.registerNode(makeNode("Geometry:Cylinder","Cylinder","Geometry / Primitives","Create a capped cylinder mesh.",
        {PortSpec::integer("Vertices",32),PortSpec::floating("Radius",1.0f),PortSpec::floating("Depth",2.0f)},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){c.setOutput("Geometry",PortValue::makeGeometry(makeCylinder(static_cast<unsigned>(std::max<std::int64_t>(3,c.getInput("Vertices").asInt())),c.getInput("Radius").asFloat(),c.getInput("Depth").asFloat(),false)));}));
    r.registerNode(makeNode("Geometry:Cone","Cone","Geometry / Primitives","Create a capped cone mesh.",
        {PortSpec::integer("Vertices",32),PortSpec::floating("Radius",1.0f),PortSpec::floating("Depth",2.0f)},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){c.setOutput("Geometry",PortValue::makeGeometry(makeCylinder(static_cast<unsigned>(std::max<std::int64_t>(3,c.getInput("Vertices").asInt())),c.getInput("Radius").asFloat(),c.getInput("Depth").asFloat(),true)));}));
    r.registerNode(makeNode("Geometry:Transform","Transform Geometry","Geometry / Operations","Apply scale, XYZ Euler rotation in degrees and translation to every vertex.",
        {PortSpec::geometry("Geometry"),PortSpec::vec3("Translation",{}),PortSpec::vec3("Rotation",{}),PortSpec::vec3("Scale",{1,1,1})},
        {PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){auto g=cloneGeometry(c.getInput("Geometry").asGeometry());const auto t=c.getInput("Translation").asVec3(),rotation=c.getInput("Rotation").asVec3(),s=c.getInput("Scale").asVec3();for(auto& p:g->positions){p={p.x*s.x,p.y*s.y,p.z*s.z};p=rotateXYZ(p,rotation);p=p+t;}calculateNormals(*g);c.setOutput("Geometry",PortValue::makeGeometry(g));}));
    r.registerNode(makeNode("Geometry:Join","Join Geometry","Geometry / Operations","Merge vertex and index buffers from two meshes.",
        {PortSpec::geometry("A"),PortSpec::geometry("B")},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){auto a=cloneGeometry(c.getInput("A").asGeometry());auto b=c.getInput("B").asGeometry();if(b){const auto offset=static_cast<std::uint32_t>(a->positions.size());a->positions.insert(a->positions.end(),b->positions.begin(),b->positions.end());for(auto i:b->indices)a->indices.push_back(i+offset);}calculateNormals(*a);c.setOutput("Geometry",PortValue::makeGeometry(a));}));
    r.registerNode(makeNode("Geometry:Subdivide","Subdivide Mesh","Geometry / Operations","Split every triangle into four triangles. Maximum level is three.",
        {PortSpec::geometry("Geometry"),PortSpec::integer("Levels",1)},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){auto g=cloneGeometry(c.getInput("Geometry").asGeometry());const int levels=static_cast<int>(std::clamp<std::int64_t>(c.getInput("Levels").asInt(),0,3));for(int level=0;level<levels&&g->indices.size()<900000;++level){std::unordered_map<std::uint64_t,std::uint32_t> mids;auto midpoint=[&](std::uint32_t a,std::uint32_t b){const auto lo=std::min(a,b),hi=std::max(a,b);const std::uint64_t key=(static_cast<std::uint64_t>(lo)<<32)|hi;if(auto it=mids.find(key);it!=mids.end())return it->second;const auto id=static_cast<std::uint32_t>(g->positions.size());g->positions.push_back((g->positions[a]+g->positions[b])*0.5f);mids.emplace(key,id);return id;};std::vector<std::uint32_t> out;out.reserve(g->indices.size()*4);for(std::size_t i=0;i+2<g->indices.size();i+=3){const auto a=g->indices[i],b=g->indices[i+1],d=g->indices[i+2],ab=midpoint(a,b),bd=midpoint(b,d),da=midpoint(d,a);out.insert(out.end(),{a,ab,da,ab,b,bd,da,bd,d,ab,bd,da});}g->indices=std::move(out);}calculateNormals(*g);c.setOutput("Geometry",PortValue::makeGeometry(g));}));
    r.registerNode(makeNode("Geometry:SetPosition","Set Position","Geometry / Operations","Offset all mesh vertices by a vector.",
        {PortSpec::geometry("Geometry"),PortSpec::vec3("Offset",{})},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){auto g=cloneGeometry(c.getInput("Geometry").asGeometry());const auto v=c.getInput("Offset").asVec3();for(auto& p:g->positions)p=p+v;c.setOutput("Geometry",PortValue::makeGeometry(g));}));
    r.registerNode(makeNode("Geometry:MeshToPoints","Mesh to Points","Geometry / Operations","Keep vertex positions and remove triangle topology.",
        {PortSpec::geometry("Geometry")},{PortSpec::geometry("Points")},[](NodeExecutionContext& c){auto g=cloneGeometry(c.getInput("Geometry").asGeometry());g->indices.clear();g->normals.clear();c.setOutput("Points",PortValue::makeGeometry(g));}));
    r.registerNode(makeNode("Geometry:ComputeNormals","Compute Normals","Geometry / Operations","Generate normalized area-weighted vertex normals.",
        {PortSpec::geometry("Geometry")},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){auto g=cloneGeometry(c.getInput("Geometry").asGeometry());calculateNormals(*g);c.setOutput("Geometry",PortValue::makeGeometry(g));}));
    r.registerNode(makeNode("Geometry:Bounds","Bounding Box","Geometry / Queries","Return local-space minimum, maximum and center bounds.",
        {PortSpec::geometry("Geometry")},{PortSpec::vec3("Minimum",{}),PortSpec::vec3("Maximum",{}),PortSpec::vec3("Center",{})},[](NodeExecutionContext& c){const auto g=c.getInput("Geometry").asGeometry();if(!g||g->positions.empty()){c.setOutput("Minimum",PortValue::makeVec3({}));c.setOutput("Maximum",PortValue::makeVec3({}));c.setOutput("Center",PortValue::makeVec3({}));return;}auto lo=g->positions.front(),hi=lo;for(const auto& p:g->positions){lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};}c.setOutput("Minimum",PortValue::makeVec3(lo));c.setOutput("Maximum",PortValue::makeVec3(hi));c.setOutput("Center",PortValue::makeVec3((lo+hi)*0.5f));}));
    r.registerNode(makeNode("Geometry:MeshInfo","Mesh Info","Geometry / Queries","Return vertex and triangle counts.",
        {PortSpec::geometry("Geometry")},{PortSpec::integer("Vertex Count",0),PortSpec::integer("Triangle Count",0)},[](NodeExecutionContext& c){const auto g=c.getInput("Geometry").asGeometry();c.setOutput("Vertex Count",PortValue::makeInt(g?static_cast<std::int64_t>(g->positions.size()):0));c.setOutput("Triangle Count",PortValue::makeInt(g?static_cast<std::int64_t>(g->triangleCount()):0));}));
    r.registerNode(makeNode("Geometry:Randomize","Randomize Points","Geometry / Operations","Deterministically perturb mesh points using a seed and strength.",
        {PortSpec::geometry("Geometry"),PortSpec::floating("Strength",0.1f),PortSpec::integer("Seed",1)},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){auto g=cloneGeometry(c.getInput("Geometry").asGeometry());const float strength=c.getInput("Strength").asFloat();const auto seed=static_cast<std::uint32_t>(c.getInput("Seed").asInt());for(std::size_t i=0;i<g->positions.size();++i){auto hash=[&](std::uint32_t axis){std::uint32_t x=static_cast<std::uint32_t>(i)^seed^(axis*0x9e3779b9u);x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;return (static_cast<float>(x&0x00ffffffu)/8388607.5f)-1.0f;};g->positions[i]=g->positions[i]+core::Vec3{hash(0),hash(1),hash(2)}*strength;}calculateNormals(*g);c.setOutput("Geometry",PortValue::makeGeometry(g));}));
    r.registerNode(makeNode("Geometry:DeleteVerticesRadius","Delete Vertices by Radius","Geometry / Operations","Remove vertices and any triangles touching the radius around a center.",
        {PortSpec::geometry("Geometry"),PortSpec::vec3("Center",{}),PortSpec::floating("Radius",0.5f)},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){const auto src=c.getInput("Geometry").asGeometry();auto g=std::make_shared<GeometryData>();if(!src){c.setOutput("Geometry",PortValue::makeGeometry(g));return;}const auto center=c.getInput("Center").asVec3();const float radius=std::max(0.0f,c.getInput("Radius").asFloat());std::vector<std::uint32_t> remap(src->positions.size(),0xffffffffu);for(std::size_t i=0;i<src->positions.size();++i){const auto d=src->positions[i]-center;if(length(d)>radius){remap[i]=static_cast<std::uint32_t>(g->positions.size());g->positions.push_back(src->positions[i]);}}for(std::size_t i=0;i+2<src->indices.size();i+=3){const auto a=remap[src->indices[i]],b=remap[src->indices[i+1]],d=remap[src->indices[i+2]];if(a!=0xffffffffu&&b!=0xffffffffu&&d!=0xffffffffu)g->indices.insert(g->indices.end(),{a,b,d});}calculateNormals(*g);c.setOutput("Geometry",PortValue::makeGeometry(g));}));
    r.registerNode(makeNode("Geometry:OffsetAlongNormals","Offset Along Normals","Geometry / Operations","Move vertices along their computed vertex normals without changing topology.",
        {PortSpec::geometry("Geometry"),PortSpec::floating("Distance",0.1f)},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){auto g=cloneGeometry(c.getInput("Geometry").asGeometry());if(g->normals.size()!=g->positions.size())calculateNormals(*g);const float distance=c.getInput("Distance").asFloat();for(std::size_t i=0;i<g->positions.size();++i)g->positions[i]=g->positions[i]+g->normals[i]*distance;calculateNormals(*g);c.setOutput("Geometry",PortValue::makeGeometry(g));}));
    r.registerNode(makeNode("Geometry:FlipFaces","Flip Faces","Geometry / Topology","Reverse triangle winding and invert existing vertex normals.",
        {PortSpec::geometry("Geometry")},{PortSpec::geometry("Geometry")},[](NodeExecutionContext& c){auto g=cloneGeometry(c.getInput("Geometry").asGeometry());for(std::size_t i=0;i+2<g->indices.size();i+=3)std::swap(g->indices[i+1],g->indices[i+2]);for(auto& n:g->normals)n=n*-1.0f;c.setOutput("Geometry",PortValue::makeGeometry(g));}));
    r.registerNode(makeNode("Geometry:MergeByDistance","Merge by Distance","Geometry / Topology","Weld vertices within a tolerance using a spatial hash and remove faces collapsed by the weld.",
        {PortSpec::geometry("Geometry"),PortSpec::floating("Distance",0.0001f)},{PortSpec::geometry("Geometry"),PortSpec::integer("Merged Vertices",0)},[](NodeExecutionContext& c){const auto src=c.getInput("Geometry").asGeometry();auto g=std::make_shared<GeometryData>();if(!src){c.setOutput("Geometry",PortValue::makeGeometry(g));c.setOutput("Merged Vertices",PortValue::makeInt(0));return;}const float tolerance=std::max(1.0e-6f,std::abs(c.getInput("Distance").asFloat()));const double inverse=1.0/static_cast<double>(tolerance);using Cell=std::tuple<std::int64_t,std::int64_t,std::int64_t>;std::map<Cell,std::vector<std::uint32_t>> cells;auto cellOf=[&](core::Vec3 p){auto quantize=[&](float v){const double q=std::floor(static_cast<double>(v)*inverse);return static_cast<std::int64_t>(std::clamp(q,-9.0e15,9.0e15));};return Cell{quantize(p.x),quantize(p.y),quantize(p.z)};};std::vector<std::uint32_t> remap(src->positions.size());const float toleranceSq=tolerance*tolerance;std::int64_t merged=0;for(std::size_t index=0;index<src->positions.size();++index){const auto position=src->positions[index];const auto [cx,cy,cz]=cellOf(position);std::uint32_t match=0xffffffffu;for(std::int64_t dz=-1;dz<=1&&match==0xffffffffu;++dz)for(std::int64_t dy=-1;dy<=1&&match==0xffffffffu;++dy)for(std::int64_t dx=-1;dx<=1&&match==0xffffffffu;++dx){const auto it=cells.find(Cell{cx+dx,cy+dy,cz+dz});if(it==cells.end())continue;for(const auto candidate:it->second){const auto delta=g->positions[candidate]-position;if(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z<=toleranceSq){match=candidate;break;}}}if(match==0xffffffffu){match=static_cast<std::uint32_t>(g->positions.size());g->positions.push_back(position);cells[Cell{cx,cy,cz}].push_back(match);}else ++merged;remap[index]=match;}for(std::size_t i=0;i+2<src->indices.size();i+=3){const auto a=remap[src->indices[i]],b=remap[src->indices[i+1]],d=remap[src->indices[i+2]];if(a!=b&&b!=d&&d!=a)g->indices.insert(g->indices.end(),{a,b,d});}calculateNormals(*g);c.setOutput("Geometry",PortValue::makeGeometry(g));c.setOutput("Merged Vertices",PortValue::makeInt(merged));}));
    r.registerNode(makeNode("Geometry:DeleteDegenerate","Delete Degenerate Faces","Geometry / Topology","Remove triangles with repeated indices or near-zero area.",
        {PortSpec::geometry("Geometry"),PortSpec::floating("Area Epsilon",1.0e-8f)},{PortSpec::geometry("Geometry"),PortSpec::integer("Removed Faces",0)},[](NodeExecutionContext& c){const auto src=c.getInput("Geometry").asGeometry();auto g=cloneGeometry(src);const float epsilon=std::max(0.0f,c.getInput("Area Epsilon").asFloat());std::vector<std::uint32_t> kept;kept.reserve(g->indices.size());std::int64_t removed=0;for(std::size_t i=0;i+2<g->indices.size();i+=3){const auto a=g->indices[i],b=g->indices[i+1],d=g->indices[i+2];const float area=0.5f*length(cross(g->positions[b]-g->positions[a],g->positions[d]-g->positions[a]));if(a==b||b==d||d==a||!std::isfinite(area)||area<=epsilon){++removed;continue;}kept.insert(kept.end(),{a,b,d});}g->indices=std::move(kept);calculateNormals(*g);c.setOutput("Geometry",PortValue::makeGeometry(g));c.setOutput("Removed Faces",PortValue::makeInt(removed));}));
    r.registerNode(makeNode("Geometry:SurfaceArea","Surface Area","Geometry / Queries","Compute total triangle surface area in local space.",
        {PortSpec::geometry("Geometry")},{PortSpec::floating("Area",0.0f)},[](NodeExecutionContext& c){const auto g=c.getInput("Geometry").asGeometry();double area=0.0;if(g)for(std::size_t i=0;i+2<g->indices.size();i+=3){const auto a=g->indices[i],b=g->indices[i+1],d=g->indices[i+2];area+=0.5*static_cast<double>(length(cross(g->positions[b]-g->positions[a],g->positions[d]-g->positions[a])));}c.setOutput("Area",PortValue::makeFloat(static_cast<float>(std::min(area,static_cast<double>(std::numeric_limits<float>::max())))));}));
    r.registerNode(makeNode("Geometry:SampleSurface","Sample Surface","Geometry / Sampling","Sample a deterministic uniformly area-weighted point and interpolated normal on a triangle mesh.",
        {PortSpec::geometry("Geometry"),PortSpec::integer("Seed",1)},{PortSpec::vec3("Position",{}),PortSpec::vec3("Normal",{0,1,0}),PortSpec::boolean("Valid",false)},[](NodeExecutionContext& c){const auto g=c.getInput("Geometry").asGeometry();std::vector<double> cumulative;double total=0.0;if(g){cumulative.reserve(g->triangleCount());for(std::size_t i=0;i+2<g->indices.size();i+=3){const auto a=g->indices[i],b=g->indices[i+1],d=g->indices[i+2];total+=0.5*static_cast<double>(length(cross(g->positions[b]-g->positions[a],g->positions[d]-g->positions[a])));cumulative.push_back(total);}}if(!g||cumulative.empty()||total<=1.0e-12){c.setOutput("Position",PortValue::makeVec3({}));c.setOutput("Normal",PortValue::makeVec3({0,1,0}));c.setOutput("Valid",PortValue::makeBool(false));return;}std::uint32_t state=static_cast<std::uint32_t>(c.getInput("Seed").asInt());if(state==0)state=0x6d2b79f5u;auto random=[&](){state^=state<<13;state^=state>>17;state^=state<<5;return static_cast<double>(state)/4294967296.0;};const double pick=random()*total;const auto it=std::lower_bound(cumulative.begin(),cumulative.end(),pick);const std::size_t face=std::min<std::size_t>(static_cast<std::size_t>(it-cumulative.begin()),cumulative.size()-1);const std::size_t i=face*3;const auto a=g->indices[i];const auto b=g->indices[i+1];const auto d=g->indices[i+2];const float root=static_cast<float>(std::sqrt(random())),v=static_cast<float>(random()),wa=1.0f-root,wb=root*(1.0f-v),wc=root*v;const auto position=g->positions[a]*wa+g->positions[b]*wb+g->positions[d]*wc;core::Vec3 normal;if(g->normals.size()==g->positions.size())normal=normalize(g->normals[a]*wa+g->normals[b]*wb+g->normals[d]*wc);else normal=normalize(cross(g->positions[b]-g->positions[a],g->positions[d]-g->positions[a]));c.setOutput("Position",PortValue::makeVec3(position));c.setOutput("Normal",PortValue::makeVec3(normal));c.setOutput("Valid",PortValue::makeBool(true));}));
}

} // namespace irrcry::graph
