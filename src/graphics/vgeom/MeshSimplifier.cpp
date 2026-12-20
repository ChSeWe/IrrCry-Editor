#include "graphics/vgeom/MeshSimplifier.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace irrcry::graphics::vgeom {
namespace {

struct Quadric {
    // Symmetric 4x4 matrix stored as [00,01,02,03,11,12,13,22,23,33].
    std::array<double, 10> q{};
    Quadric& operator+=(const Quadric& rhs) noexcept {
        for (std::size_t i = 0; i < q.size(); ++i) q[i] += rhs.q[i];
        return *this;
    }
};

struct DVec3 { double x{}, y{}, z{}; };
DVec3 toDouble(core::Vec3 p) noexcept { return {p.x, p.y, p.z}; }
core::Vec3 toFloat(DVec3 p) noexcept { return {static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)}; }
DVec3 operator+(DVec3 a, DVec3 b) noexcept { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
DVec3 operator-(DVec3 a, DVec3 b) noexcept { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
DVec3 operator*(DVec3 a, double s) noexcept { return {a.x*s,a.y*s,a.z*s}; }
double dot(DVec3 a, DVec3 b) noexcept { return a.x*b.x+a.y*b.y+a.z*b.z; }
DVec3 cross(DVec3 a, DVec3 b) noexcept { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
double lengthSquared(DVec3 a) noexcept { return dot(a,a); }

void addPlane(Quadric& q, double a, double b, double c, double d, double weight) noexcept {
    const std::array<double,4> p{a,b,c,d};
    constexpr std::array<std::array<unsigned,2>,10> map{{
        {{0,0}},{{0,1}},{{0,2}},{{0,3}},{{1,1}},{{1,2}},{{1,3}},{{2,2}},{{2,3}},{{3,3}}
    }};
    for (std::size_t i=0;i<map.size();++i) q.q[i] += p[map[i][0]]*p[map[i][1]]*weight;
}

Quadric planeQuadric(DVec3 normal, double d, double weight=1.0) noexcept {
    Quadric q; addPlane(q,normal.x,normal.y,normal.z,d,weight); return q;
}

double evaluate(const Quadric& q, DVec3 p) noexcept {
    const double x=p.x,y=p.y,z=p.z;
    return q.q[0]*x*x + 2*q.q[1]*x*y + 2*q.q[2]*x*z + 2*q.q[3]*x +
           q.q[4]*y*y + 2*q.q[5]*y*z + 2*q.q[6]*y + q.q[7]*z*z + 2*q.q[8]*z + q.q[9];
}

bool solveOptimal(const Quadric& q, DVec3& out) noexcept {
    // Solve A*x=-b with partial pivoting.
    double a[3][4]{{q.q[0],q.q[1],q.q[2],-q.q[3]},
                   {q.q[1],q.q[4],q.q[5],-q.q[6]},
                   {q.q[2],q.q[5],q.q[7],-q.q[8]}};
    for (int col=0;col<3;++col) {
        int pivot=col;
        for (int row=col+1;row<3;++row) if (std::abs(a[row][col])>std::abs(a[pivot][col])) pivot=row;
        if (std::abs(a[pivot][col])<1.0e-12) return false;
        if (pivot!=col) for(int j=col;j<4;++j) std::swap(a[pivot][j],a[col][j]);
        const double inv=1.0/a[col][col];
        for(int j=col;j<4;++j)a[col][j]*=inv;
        for(int row=0;row<3;++row) if(row!=col) {
            const double factor=a[row][col];
            for(int j=col;j<4;++j)a[row][j]-=factor*a[col][j];
        }
    }
    out={a[0][3],a[1][3],a[2][3]};
    return std::isfinite(out.x)&&std::isfinite(out.y)&&std::isfinite(out.z);
}

struct TriangleState { std::array<std::uint32_t,3> v{}; bool alive{true}; };
struct VertexState {
    DVec3 p{};
    Quadric q{};
    std::unordered_set<std::uint32_t> triangles;
    std::unordered_set<std::uint32_t> neighbors;
    std::uint32_t version{};
    bool alive{true};
};

std::uint64_t edgeKey(std::uint32_t a,std::uint32_t b) noexcept {
    if (a > b) std::swap(a, b);
    return (std::uint64_t(a) << 32u) | b;
}

struct Candidate {
    double cost{};
    std::uint32_t a{},b{},versionA{},versionB{};
    DVec3 p{};
};
struct CandidateGreater {
    bool operator()(const Candidate& a,const Candidate& b) const noexcept {
        if(a.cost!=b.cost)return a.cost>b.cost;
        if(a.a!=b.a)return a.a>b.a;
        return a.b>b.b;
    }
};

bool finitePosition(core::Vec3 p) noexcept {
    return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
}

void addCandidate(std::uint32_t a,std::uint32_t b,const std::vector<VertexState>& vertices,
                  std::priority_queue<Candidate,std::vector<Candidate>,CandidateGreater>& queue) {
    if(a==b||a>=vertices.size()||b>=vertices.size()||!vertices[a].alive||!vertices[b].alive)return;
    if(a>b)std::swap(a,b);
    Quadric q=vertices[a].q;q+=vertices[b].q;
    const DVec3 pa=vertices[a].p,pb=vertices[b].p,mid=(pa+pb)*0.5;
    DVec3 optimal{};
    std::array<DVec3,4> options{pa,pb,mid,mid};
    std::size_t optionCount=3;
    if(solveOptimal(q,optimal)){options[3]=optimal;optionCount=4;}
    DVec3 best=options[0];double bestCost=std::numeric_limits<double>::infinity();
    for(std::size_t i=0;i<optionCount;++i){double value=evaluate(q,options[i]);if(value<0.0&&value>-1e-8)value=0.0;if(std::isfinite(value)&&value<bestCost){bestCost=value;best=options[i];}}
    if(!std::isfinite(bestCost))return;
    queue.push({std::max(0.0,bestCost),a,b,vertices[a].version,vertices[b].version,best});
}

bool linkCondition(const std::vector<VertexState>& vertices,const std::vector<TriangleState>& triangles,
                   std::uint32_t a,std::uint32_t b) {
    std::size_t edgeFaces=0;
    for(auto tid:vertices[a].triangles){const auto& t=triangles[tid];if(!t.alive)continue;bool hasB=false;for(auto v:t.v)if(v==b)hasB=true;if(hasB)++edgeFaces;}
    if(edgeFaces==0||edgeFaces>2)return false; // Reject isolated/non-manifold edges.
    std::size_t common=0;
    for(auto n:vertices[a].neighbors)if(n!=b&&vertices[b].neighbors.contains(n))++common;
    // For a manifold edge, the link is exactly one (boundary) or two (interior) vertices.
    return common==edgeFaces;
}

bool collapseDoesNotFlip(const std::vector<VertexState>& vertices,const std::vector<TriangleState>& triangles,
                         std::uint32_t a,std::uint32_t b,DVec3 replacement) {
    std::unordered_set<std::uint32_t> affected=vertices[a].triangles;
    affected.insert(vertices[b].triangles.begin(),vertices[b].triangles.end());
    for(auto tid:affected){
        const auto& t=triangles[tid];if(!t.alive)continue;
        std::array<std::uint32_t,3> next=t.v;for(auto& v:next)if(v==b)v=a;
        if(next[0]==next[1]||next[1]==next[2]||next[2]==next[0])continue;
        DVec3 oldP[3]{vertices[t.v[0]].p,vertices[t.v[1]].p,vertices[t.v[2]].p};
        DVec3 newP[3]{next[0]==a?replacement:vertices[next[0]].p,next[1]==a?replacement:vertices[next[1]].p,next[2]==a?replacement:vertices[next[2]].p};
        const DVec3 oldN=cross(oldP[1]-oldP[0],oldP[2]-oldP[0]);
        const DVec3 newN=cross(newP[1]-newP[0],newP[2]-newP[0]);
        const double oldArea2=lengthSquared(oldN),newArea2=lengthSquared(newN);
        if(newArea2<1.0e-20)return false;
        if(oldArea2>1.0e-20&&dot(oldN,newN)<=std::sqrt(oldArea2*newArea2)*0.05)return false;
    }
    return true;
}

} // namespace

bool simplifyQem(const MeshInput& input,const QemOptions& options,SimplifyResult& result,std::string* error) {
    const auto fail=[&](const char* text){if(error)*error=text;return false;};
    result={};
    if(input.vertices.empty()||input.indices.empty()||input.indices.size()%3u!=0u)return fail("QEM input must contain vertices and triangle indices");
    if(!std::isfinite(options.targetTriangleRatio)||options.targetTriangleRatio<=0.0f||options.targetTriangleRatio>1.0f)return fail("QEM target ratio must be in (0,1]");
    if(!std::isfinite(options.maxError)||options.maxError<0.0f)return fail("QEM maxError must be finite and non-negative");
    if(!std::isfinite(options.boundaryWeight)||options.boundaryWeight<0.0f)return fail("QEM boundary weight must be finite and non-negative");
    for(const auto& v:input.vertices)if(!finitePosition(v.position))return fail("QEM input contains non-finite vertex positions");
    const std::size_t triCount=input.indices.size()/3u;
    if(triCount>std::numeric_limits<std::uint32_t>::max())return fail("QEM triangle count exceeds 32-bit index space");

    std::vector<VertexState> vertices(input.vertices.size());
    for(std::size_t i=0;i<vertices.size();++i)vertices[i].p=toDouble(input.vertices[i].position);
    std::vector<TriangleState> triangles;triangles.reserve(triCount);
    std::unordered_map<std::uint64_t,std::uint32_t> edgeCounts;
    edgeCounts.reserve(triCount*2u);
    for(std::size_t i=0;i<input.indices.size();i+=3u){
        const auto a=input.indices[i],b=input.indices[i+1],c=input.indices[i+2];
        if(a>=vertices.size()||b>=vertices.size()||c>=vertices.size())return fail("QEM index references a missing vertex");
        if(a==b||b==c||c==a)continue;
        const DVec3 pa=vertices[a].p,pb=vertices[b].p,pc=vertices[c].p;
        const DVec3 nRaw=cross(pb-pa,pc-pa);const double area2=std::sqrt(lengthSquared(nRaw));
        if(area2<1.0e-12)continue;
        const DVec3 n=nRaw*(1.0/area2);const double d=-dot(n,pa);
        const double weight=std::max(area2*0.5,1.0e-8);
        const Quadric q=planeQuadric(n,d,weight);
        vertices[a].q+=q;vertices[b].q+=q;vertices[c].q+=q;
        const auto tid=static_cast<std::uint32_t>(triangles.size());triangles.push_back({{a,b,c},true});
        for(auto v:{a,b,c})vertices[v].triangles.insert(tid);
        for(auto [u,v]:{std::pair{a,b},std::pair{b,c},std::pair{c,a}}){vertices[u].neighbors.insert(v);vertices[v].neighbors.insert(u);++edgeCounts[edgeKey(u,v)];}
    }
    if(triangles.empty())return fail("QEM input has no non-degenerate triangles");
    result.originalTriangles=static_cast<std::uint32_t>(triangles.size());

    if(options.preserveBoundaries&&options.boundaryWeight>0.0f){
        for(const auto& [key,count]:edgeCounts){if(count!=1)continue;
            const auto a=static_cast<std::uint32_t>(key>>32u),b=static_cast<std::uint32_t>(key&0xffffffffu);
            DVec3 edge=vertices[b].p-vertices[a].p;const double edgeLen=std::sqrt(lengthSquared(edge));if(edgeLen<1.0e-12)continue;edge=edge*(1.0/edgeLen);
            const auto tid=*vertices[a].triangles.begin();
            DVec3 faceN{};bool found=false;
            for(auto candidate:vertices[a].triangles){const auto& t=triangles[candidate];bool hasB=false;for(auto v:t.v)if(v==b)hasB=true;if(!hasB)continue;faceN=cross(vertices[t.v[1]].p-vertices[t.v[0]].p,vertices[t.v[2]].p-vertices[t.v[0]].p);const double l=std::sqrt(lengthSquared(faceN));if(l>1e-12){faceN=faceN*(1.0/l);found=true;break;}}
            (void)tid;if(!found)continue;DVec3 boundaryN=cross(edge,faceN);const double nl=std::sqrt(lengthSquared(boundaryN));if(nl<1e-12)continue;boundaryN=boundaryN*(1.0/nl);
            const double d=-dot(boundaryN,vertices[a].p);const auto q=planeQuadric(boundaryN,d,options.boundaryWeight);vertices[a].q+=q;vertices[b].q+=q;
        }
    }

    std::priority_queue<Candidate,std::vector<Candidate>,CandidateGreater> queue;
    for(std::uint32_t a=0;a<vertices.size();++a)for(auto b:vertices[a].neighbors)if(a<b)addCandidate(a,b,vertices,queue);
    const std::uint32_t target=options.targetTriangleCount?std::clamp(options.targetTriangleCount,1u,result.originalTriangles):
        std::max(1u,static_cast<std::uint32_t>(std::ceil(static_cast<double>(result.originalTriangles)*options.targetTriangleRatio)));
    std::uint32_t aliveTriangles=result.originalTriangles;
    while(aliveTriangles>target&&!queue.empty()){
        const Candidate c=queue.top();queue.pop();
        if(c.a>=vertices.size()||c.b>=vertices.size())continue;
        auto& a=vertices[c.a];auto& b=vertices[c.b];
        if(!a.alive||!b.alive||a.version!=c.versionA||b.version!=c.versionB||!a.neighbors.contains(c.b))continue;
        const float collapseError=static_cast<float>(std::sqrt(std::max(0.0,c.cost)));
        if(collapseError>options.maxError)break;
        if(options.preserveTopology&&!linkCondition(vertices,triangles,c.a,c.b))continue;
        if(options.preventFlips&&!collapseDoesNotFlip(vertices,triangles,c.a,c.b,c.p))continue;

        std::unordered_set<std::uint32_t> affected=a.triangles;affected.insert(b.triangles.begin(),b.triangles.end());
        std::unordered_set<std::uint32_t> touched{c.a,c.b};
        for(auto tid:affected){const auto& t=triangles[tid];if(t.alive)for(auto v:t.v)touched.insert(v);}
        for(auto tid:affected){auto& t=triangles[tid];if(!t.alive)continue;
            for(auto v:t.v)vertices[v].triangles.erase(tid);
            for(auto& v:t.v)if(v==c.b)v=c.a;
            if(t.v[0]==t.v[1]||t.v[1]==t.v[2]||t.v[2]==t.v[0]){t.alive=false;--aliveTriangles;continue;}
            // Remove zero-area faces created by near-degenerate geometry.
            const DVec3 p0=t.v[0]==c.a?c.p:vertices[t.v[0]].p;
            const DVec3 p1=t.v[1]==c.a?c.p:vertices[t.v[1]].p;
            const DVec3 p2=t.v[2]==c.a?c.p:vertices[t.v[2]].p;
            if(lengthSquared(cross(p1-p0,p2-p0))<1.0e-20){t.alive=false;--aliveTriangles;continue;}
            for(auto v:t.v)vertices[v].triangles.insert(tid);
        }
        a.q+=b.q;a.p=c.p;++a.version;b.alive=false;++b.version;b.triangles.clear();b.neighbors.clear();
        // Rebuild local one-ring adjacency for all vertices touched by rewritten faces.
        for(auto v:touched)vertices[v].neighbors.clear();
        for(auto v:touched){if(!vertices[v].alive)continue;for(auto tid:vertices[v].triangles){const auto& t=triangles[tid];if(!t.alive)continue;for(auto n:t.v)if(n!=v){vertices[v].neighbors.insert(n);vertices[n].neighbors.insert(v);}}}
        for(auto v:touched)if(vertices[v].alive){++vertices[v].version;for(auto n:vertices[v].neighbors)if(v<n)addCandidate(v,n,vertices,queue);}
        ++result.collapses;result.maximumCollapseError=std::max(result.maximumCollapseError,collapseError);
        if(options.maxCollapses&&result.collapses>=options.maxCollapses)break;
    }

    std::vector<std::uint32_t> remap(vertices.size(),~0u);
    for(const auto& t:triangles)if(t.alive)for(auto old:t.v)if(remap[old]==~0u){remap[old]=static_cast<std::uint32_t>(result.mesh.vertices.size());result.mesh.vertices.push_back({toFloat(vertices[old].p)});}
    result.mesh.indices.reserve(static_cast<std::size_t>(aliveTriangles)*3u);
    for(const auto& t:triangles)if(t.alive){result.mesh.indices.insert(result.mesh.indices.end(),{remap[t.v[0]],remap[t.v[1]],remap[t.v[2]]});}
    result.resultTriangles=static_cast<std::uint32_t>(result.mesh.indices.size()/3u);
    result.reachedTarget=result.resultTriangles<=target;
    if(result.mesh.indices.empty())return fail("QEM simplification removed all valid triangles");
    return true;
}

bool buildLodChainQem(const MeshInput& input,std::span<const float> targetRatios,std::vector<LodLevel>& levels,
                      const QemOptions& baseOptions,std::string* error) {
    const auto fail=[&](const std::string& text){if(error)*error=text;levels.clear();return false;};
    levels.clear();float previous=1.0f;
    for(float ratio:targetRatios){
        if(!std::isfinite(ratio)||ratio<=0.0f||ratio>=previous)return fail("LOD target ratios must be strictly descending in (0,1)");
        QemOptions options=baseOptions;options.targetTriangleRatio=ratio;options.targetTriangleCount=0;
        LodLevel level;level.targetRatio=ratio;
        if(!simplifyQem(input,options,level.simplified,error))return false;
        level.virtualized=build(level.simplified.mesh);
        std::string validation;if(!validate(level.virtualized,&validation))return fail("LOD meshlet build failed validation: "+validation);
        levels.push_back(std::move(level));previous=ratio;
    }
    return true;
}

} // namespace irrcry::graphics::vgeom
