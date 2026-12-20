#include "graphics/vgeom/VirtualGeometry.h"

#include "assets_format/EAsset.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace irrcry::graphics::vgeom {
namespace {
constexpr std::uint32_t kInvalid = ~0u;
constexpr std::uint32_t kFormatVersion = 2;
constexpr std::uint32_t kMaxVertices = 100'000'000;
constexpr std::uint32_t kMaxClusters = 10'000'000;
constexpr std::uint32_t kMaxNodes = 20'000'000;

float dot(core::Vec3 a, core::Vec3 b) noexcept { return a.x*b.x + a.y*b.y + a.z*b.z; }
core::Vec3 add(core::Vec3 a, core::Vec3 b) noexcept { return a + b; }
core::Vec3 sub(core::Vec3 a, core::Vec3 b) noexcept { return a - b; }
core::Vec3 mul(core::Vec3 a, float s) noexcept { return a * s; }
float length(core::Vec3 v) noexcept { return std::sqrt(dot(v, v)); }
bool finite(core::Vec3 v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

core::Vec3 triangleNormal(core::Vec3 a, core::Vec3 b, core::Vec3 c) noexcept {
    const auto u = sub(b, a);
    const auto v = sub(c, a);
    core::Vec3 n{u.y*v.z-u.z*v.y, u.z*v.x-u.x*v.z, u.x*v.y-u.y*v.x};
    const float len = length(n);
    return len > 1e-12f ? mul(n, 1.0f / len) : core::Vec3{};
}

std::uint32_t expandBits(std::uint32_t value) noexcept {
    value = (value * 0x00010001u) & 0xFF0000FFu;
    value = (value * 0x00000101u) & 0x0F00F00Fu;
    value = (value * 0x00000011u) & 0xC30C30C3u;
    value = (value * 0x00000005u) & 0x49249249u;
    return value;
}

std::uint32_t morton3D(core::Vec3 p, core::Vec3 lo, core::Vec3 hi) noexcept {
    const auto quantize = [](float v, float a, float b) {
        if (!(b > a)) return 0u;
        return static_cast<std::uint32_t>(std::clamp((v-a)/(b-a), 0.0f, 1.0f) * 1023.0f + 0.5f);
    };
    const auto x = expandBits(quantize(p.x, lo.x, hi.x));
    const auto y = expandBits(quantize(p.y, lo.y, hi.y));
    const auto z = expandBits(quantize(p.z, lo.z, hi.z));
    return x | (y << 1u) | (z << 2u);
}

struct Triangle { std::array<std::uint32_t, 3> indices{}; };

void computeClusterMetadata(Cluster& cluster, const std::vector<Vertex>& vertices) {
    cluster.center = {};
    cluster.radius = 0.0f;
    for (const auto vertexIndex : cluster.vertices)
        cluster.center = add(cluster.center, vertices[vertexIndex].position);
    if (!cluster.vertices.empty())
        cluster.center = mul(cluster.center, 1.0f / static_cast<float>(cluster.vertices.size()));
    for (const auto vertexIndex : cluster.vertices)
        cluster.radius = std::max(cluster.radius, length(sub(vertices[vertexIndex].position, cluster.center)));

    core::Vec3 normalSum{};
    std::vector<core::Vec3> normals;
    normals.reserve(cluster.localIndices.size() / 3);
    for (std::size_t i = 0; i + 2 < cluster.localIndices.size(); i += 3) {
        const auto a = vertices[cluster.vertices[cluster.localIndices[i]]].position;
        const auto b = vertices[cluster.vertices[cluster.localIndices[i+1]]].position;
        const auto c = vertices[cluster.vertices[cluster.localIndices[i+2]]].position;
        const auto n = triangleNormal(a, b, c);
        if (length(n) > 0.5f) { normals.push_back(n); normalSum = add(normalSum, n); }
    }
    const float sumLength = length(normalSum);
    if (sumLength > 1e-8f && !normals.empty()) {
        cluster.coneAxis = mul(normalSum, 1.0f / sumLength);
        cluster.coneCutoff = 1.0f;
        for (const auto normal : normals)
            cluster.coneCutoff = std::min(cluster.coneCutoff, dot(cluster.coneAxis, normal));
    } else {
        cluster.coneAxis = {0, 0, 1};
        cluster.coneCutoff = -1.0f;
    }
    // This is a conservative proxy error, not a simplifier-derived Hausdorff bound.
    cluster.error = cluster.radius * 0.02f;
}

void buildHierarchy(BuiltMesh& mesh) {
    mesh.nodes.clear();
    mesh.rootNode = kInvalid;
    if (mesh.clusters.empty()) return;

    std::vector<std::uint32_t> level;
    level.reserve(mesh.clusters.size());
    for (std::uint32_t i = 0; i < mesh.clusters.size(); ++i) {
        const auto& cluster = mesh.clusters[i];
        HierarchyNode leaf;
        leaf.center = cluster.center;
        leaf.radius = cluster.radius;
        leaf.error = cluster.error;
        leaf.firstCluster = i;
        leaf.clusterCount = 1;
        mesh.nodes.push_back(leaf);
        level.push_back(static_cast<std::uint32_t>(mesh.nodes.size() - 1));
    }

    while (level.size() > 1) {
        std::vector<std::uint32_t> next;
        next.reserve((level.size() + 1) / 2);
        for (std::size_t i = 0; i < level.size(); i += 2) {
            if (i + 1 == level.size()) { next.push_back(level[i]); continue; }
            const auto leftIndex = level[i];
            const auto rightIndex = level[i+1];
            const auto& left = mesh.nodes[leftIndex];
            const auto& right = mesh.nodes[rightIndex];
            const float lw = static_cast<float>(left.clusterCount);
            const float rw = static_cast<float>(right.clusterCount);
            const float inv = 1.0f / (lw + rw);
            HierarchyNode parent;
            parent.center = mul(add(mul(left.center, lw), mul(right.center, rw)), inv);
            parent.radius = std::max(length(sub(left.center, parent.center)) + left.radius,
                                     length(sub(right.center, parent.center)) + right.radius);
            parent.error = std::max(left.error, right.error) + parent.radius * 0.005f;
            parent.firstCluster = left.firstCluster;
            parent.clusterCount = left.clusterCount + right.clusterCount;
            parent.left = leftIndex;
            parent.right = rightIndex;
            mesh.nodes.push_back(parent);
            next.push_back(static_cast<std::uint32_t>(mesh.nodes.size() - 1));
        }
        level = std::move(next);
    }
    mesh.rootNode = level.front();
}

void appendU16(std::vector<std::byte>& out, std::uint16_t v) {
    out.push_back(std::byte(v & 0xffu)); out.push_back(std::byte((v >> 8u) & 0xffu));
}
void appendU32(std::vector<std::byte>& out, std::uint32_t v) {
    for (unsigned i=0;i<4;++i) out.push_back(std::byte((v >> (i*8u)) & 0xffu));
}
void appendF32(std::vector<std::byte>& out, float v) { appendU32(out, std::bit_cast<std::uint32_t>(v)); }
void appendVec3(std::vector<std::byte>& out, core::Vec3 v) { appendF32(out,v.x); appendF32(out,v.y); appendF32(out,v.z); }

class Reader {
public:
    explicit Reader(std::span<const std::byte> bytes) : m_bytes(bytes) {}
    bool u16(std::uint16_t& v) { if (!take(2)) return false; v = std::to_integer<std::uint8_t>(m_bytes[m_pos]) | (std::uint16_t(std::to_integer<std::uint8_t>(m_bytes[m_pos+1])) << 8u); m_pos+=2; return true; }
    bool u32(std::uint32_t& v) { if (!take(4)) return false; v=0; for(unsigned i=0;i<4;++i)v|=std::uint32_t(std::to_integer<std::uint8_t>(m_bytes[m_pos+i]))<<(i*8u);m_pos+=4;return true; }
    bool f32(float& v) { std::uint32_t bits{}; if(!u32(bits))return false;v=std::bit_cast<float>(bits);return std::isfinite(v); }
    bool vec3(core::Vec3& v) { return f32(v.x)&&f32(v.y)&&f32(v.z); }
    [[nodiscard]] bool done() const noexcept { return m_pos==m_bytes.size(); }
private:
    bool take(std::size_t n) const noexcept { return n<=m_bytes.size()-m_pos; }
    std::span<const std::byte> m_bytes; std::size_t m_pos{};
};

} // namespace

BuiltMesh build(const MeshInput& input, std::uint32_t maxTriangles, std::uint32_t maxVertices) {
    BuiltMesh output;
    if (input.indices.empty() || input.indices.size()%3 != 0 || input.vertices.empty()) return output;
    maxTriangles = std::clamp(maxTriangles, 1u, 128u);
    maxVertices = std::clamp(maxVertices, 3u, 65535u);
    output.maxTrianglesPerCluster = maxTriangles;
    output.maxVerticesPerCluster = maxVertices;
    output.vertices = input.vertices;
    for (const auto& vertex : input.vertices) if (!finite(vertex.position)) return {};

    std::vector<Triangle> triangles(input.indices.size()/3);
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> vertexTriangles;
    vertexTriangles.reserve(input.indices.size());
    for (std::uint32_t tri=0; tri<triangles.size(); ++tri) {
        for (unsigned corner=0; corner<3; ++corner) {
            const auto index=input.indices[std::size_t(tri)*3+corner];
            if(index>=input.vertices.size())return {};
            triangles[tri].indices[corner]=index;
            vertexTriangles[index].push_back(tri);
        }
    }

    std::vector<bool> assigned(triangles.size(), false);
    std::size_t remaining = triangles.size();
    while (remaining > 0) {
        std::uint32_t seed=0;
        while(seed<assigned.size()&&assigned[seed])++seed;
        if(seed>=assigned.size())break;

        Cluster cluster;
        std::unordered_map<std::uint32_t,std::uint16_t> remap;
        std::vector<std::uint32_t> frontier{seed};
        std::unordered_set<std::uint32_t> inFrontier{seed};
        while(!frontier.empty() && cluster.localIndices.size()/3 < maxTriangles) {
            // Greedy adjacency: prefer the candidate that reuses the most vertices.
            std::uint32_t best=kInvalid;
            int bestReuse=-1;
            for(const auto candidate:frontier) {
                if(assigned[candidate])continue;
                int reuse=0;
                for(const auto vi:triangles[candidate].indices)if(remap.contains(vi))++reuse;
                std::size_t newVertices=0;
                for(const auto vi:triangles[candidate].indices)if(!remap.contains(vi))++newVertices;
                if(cluster.vertices.size()+newVertices>maxVertices)continue;
                if(reuse>bestReuse || (reuse==bestReuse && candidate<best)) { best=candidate;bestReuse=reuse; }
            }
            if(best==kInvalid)break;
            assigned[best]=true;--remaining;
            for(const auto vi:triangles[best].indices) {
                auto it=remap.find(vi);
                if(it==remap.end()) {
                    const auto local=static_cast<std::uint16_t>(cluster.vertices.size());
                    cluster.vertices.push_back(vi);remap.emplace(vi,local);cluster.localIndices.push_back(local);
                } else cluster.localIndices.push_back(it->second);
            }
            inFrontier.erase(best);
            // Add adjacent unassigned triangles. Their order is made deterministic below.
            for(const auto vi:triangles[best].indices) {
                for(const auto neighbor:vertexTriangles[vi])
                    if(!assigned[neighbor]&&inFrontier.insert(neighbor).second)frontier.push_back(neighbor);
            }
            std::erase(frontier,best);
        }
        if(cluster.localIndices.empty())return {};
        computeClusterMetadata(cluster,output.vertices);
        output.clusters.push_back(std::move(cluster));
    }

    // Spatially order meshlets before building the hierarchy. This tightens
    // parent bounds and lets CPU/GPU traversal reject contiguous groups.
    core::Vec3 lo=output.clusters.front().center, hi=lo;
    for(const auto& c:output.clusters) {
        lo.x=std::min(lo.x,c.center.x);lo.y=std::min(lo.y,c.center.y);lo.z=std::min(lo.z,c.center.z);
        hi.x=std::max(hi.x,c.center.x);hi.y=std::max(hi.y,c.center.y);hi.z=std::max(hi.z,c.center.z);
    }
    std::stable_sort(output.clusters.begin(),output.clusters.end(),[&](const Cluster&a,const Cluster&b){
        return morton3D(a.center,lo,hi)<morton3D(b.center,lo,hi);
    });
    buildHierarchy(output);
    return output;
}

bool validate(const BuiltMesh& mesh, std::string* error) {
    const auto fail=[&](const char* message){if(error)*error=message;return false;};
    if(mesh.maxTrianglesPerCluster==0||mesh.maxTrianglesPerCluster>128||mesh.maxVerticesPerCluster<3||mesh.maxVerticesPerCluster>65535)
        return fail("invalid meshlet limits");
    for(const auto& v:mesh.vertices)if(!finite(v.position))return fail("non-finite vertex position");
    if(mesh.clusters.empty())return mesh.nodes.empty()&&mesh.rootNode==kInvalid?true:fail("empty mesh has hierarchy/root index");
    if(mesh.rootNode>=mesh.nodes.size())return fail("root node out of range");
    for(const auto& cluster:mesh.clusters) {
        if(cluster.localIndices.size()%3!=0)return fail("cluster index count not triangle aligned");
        if(cluster.localIndices.size()/3>mesh.maxTrianglesPerCluster||cluster.localIndices.size()/3>128)return fail("cluster triangle limit exceeded");
        if(cluster.vertices.size()>mesh.maxVerticesPerCluster)return fail("cluster vertex limit exceeded");
        if(!finite(cluster.center)||!std::isfinite(cluster.radius)||cluster.radius<0||!std::isfinite(cluster.error)||cluster.error<0||!finite(cluster.coneAxis)||!std::isfinite(cluster.coneCutoff))return fail("invalid cluster metadata");
        for(const auto vertex:cluster.vertices)if(vertex>=mesh.vertices.size())return fail("cluster vertex out of range");
        for(const auto index:cluster.localIndices)if(index>=cluster.vertices.size())return fail("local index out of range");
    }
    std::vector<unsigned> parentCounts(mesh.nodes.size(),0);
    for(std::size_t i=0;i<mesh.nodes.size();++i) {
        const auto& n=mesh.nodes[i];
        if(!finite(n.center)||!std::isfinite(n.radius)||n.radius<0||!std::isfinite(n.error)||n.error<0)return fail("invalid hierarchy node bounds/error");
        if(n.clusterCount==0||n.firstCluster>=mesh.clusters.size()||n.clusterCount>mesh.clusters.size()-n.firstCluster)return fail("hierarchy cluster range out of bounds");
        const bool left=n.left!=kInvalid,right=n.right!=kInvalid;
        if(left!=right)return fail("hierarchy node must have zero or two children");
        if(left) {
            if(n.left>=i||n.right>=i)return fail("hierarchy must be bottom-up and acyclic");
            const auto& a=mesh.nodes[n.left];const auto& b=mesh.nodes[n.right];
            if(a.firstCluster!=n.firstCluster||a.clusterCount+b.clusterCount!=n.clusterCount||
               b.firstCluster!=a.firstCluster+a.clusterCount)return fail("hierarchy child ranges are not contiguous");
            ++parentCounts[n.left];++parentCounts[n.right];
        } else if(n.clusterCount!=1) return fail("leaf must reference exactly one cluster");
    }
    if(mesh.nodes[mesh.rootNode].firstCluster!=0||mesh.nodes[mesh.rootNode].clusterCount!=mesh.clusters.size())return fail("root does not cover every cluster");
    if(parentCounts[mesh.rootNode]!=0)return fail("root node has a parent");
    for(std::size_t i=0;i<parentCounts.size();++i)if(i!=mesh.rootNode&&parentCounts[i]!=1)return fail("hierarchy node is disconnected or multiply referenced");
    return true;
}

std::vector<std::uint32_t> cullCpu(const BuiltMesh& mesh, const View& view) {
    std::vector<std::uint32_t> visible;
    if(mesh.nodes.empty()||mesh.clusters.empty())return visible;
    const auto sphereVisible=[&](core::Vec3 center,float radius){
        for(const auto& plane:view.planes) {
            const float normalLength=length(plane.normal);
            if(normalLength>1e-8f&&dot(plane.normal,center)+plane.distance < -radius*normalLength)return false;
        }
        const float distance=std::max(1e-4f,length(sub(view.camera,center)));
        const float projectedRadius=radius*std::max(0.0f,view.pixelScale)/distance;
        return projectedRadius>=std::max(0.0f,view.minPixels);
    };
    const auto meshletFacing=[&](const Cluster& c){
        if(c.coneCutoff<=-0.99f)return true;
        const auto toCamera=sub(view.camera,c.center);const float distance=length(toCamera);
        if(distance<=1e-6f)return true;
        const auto direction=mul(toCamera,1.0f/distance);
        const float cutoff=-std::sqrt(std::max(0.0f,1.0f-c.coneCutoff*c.coneCutoff));
        return dot(c.coneAxis,direction)>=cutoff;
    };
    std::vector<std::uint32_t> stack{mesh.rootNode};
    while(!stack.empty()) {
        const auto nodeIndex=stack.back();stack.pop_back();if(nodeIndex>=mesh.nodes.size())continue;
        const auto& node=mesh.nodes[nodeIndex];if(!sphereVisible(node.center,node.radius))continue;
        if(node.left!=kInvalid&&node.right!=kInvalid){stack.push_back(node.right);stack.push_back(node.left);continue;}
        const auto clusterIndex=node.firstCluster;
        if(clusterIndex<mesh.clusters.size()&&sphereVisible(mesh.clusters[clusterIndex].center,mesh.clusters[clusterIndex].radius)&&meshletFacing(mesh.clusters[clusterIndex]))visible.push_back(clusterIndex);
    }
    std::sort(visible.begin(),visible.end());
    visible.erase(std::unique(visible.begin(),visible.end()),visible.end());
    return visible;
}

bool saveEAsset(const std::filesystem::path& path,const BuiltMesh& mesh,std::string* error) {
    std::string reason;if(!validate(mesh,&reason)){if(error)*error=reason;return false;}
    if(mesh.vertices.size()>kMaxVertices||mesh.clusters.size()>kMaxClusters||mesh.nodes.size()>kMaxNodes){if(error)*error="virtual geometry exceeds format limits";return false;}
    std::vector<std::byte> bytes;bytes.reserve(32+mesh.vertices.size()*12);
    for(char c:std::string_view("IVG2"))bytes.push_back(std::byte(static_cast<unsigned char>(c)));
    appendU32(bytes,kFormatVersion);appendU32(bytes,mesh.maxTrianglesPerCluster);appendU32(bytes,mesh.maxVerticesPerCluster);
    appendU32(bytes,static_cast<std::uint32_t>(mesh.vertices.size()));appendU32(bytes,static_cast<std::uint32_t>(mesh.clusters.size()));
    appendU32(bytes,static_cast<std::uint32_t>(mesh.nodes.size()));appendU32(bytes,mesh.rootNode);
    for(const auto& v:mesh.vertices)appendVec3(bytes,v.position);
    for(const auto& c:mesh.clusters){
        appendU32(bytes,static_cast<std::uint32_t>(c.vertices.size()));appendU32(bytes,static_cast<std::uint32_t>(c.localIndices.size()));
        for (auto v : c.vertices) appendU32(bytes, v);
        for (auto i : c.localIndices) appendU16(bytes, i);
        appendVec3(bytes,c.center);appendF32(bytes,c.radius);appendF32(bytes,c.error);appendVec3(bytes,c.coneAxis);appendF32(bytes,c.coneCutoff);
    }
    for(const auto& n:mesh.nodes){appendVec3(bytes,n.center);appendF32(bytes,n.radius);appendF32(bytes,n.error);appendU32(bytes,n.firstCluster);appendU32(bytes,n.clusterCount);appendU32(bytes,n.left);appendU32(bytes,n.right);}
    assetfmt::Asset asset;asset.type=assetfmt::AssetType::Mesh;
    const auto h0=assetfmt::hash64(bytes);auto salted=bytes;salted.push_back(std::byte{0x5d});const auto h1=assetfmt::hash64(salted);
    for(int i=0;i<8;++i){asset.guid.bytes[std::size_t(i)]=std::uint8_t(h0>>(i*8));asset.guid.bytes[std::size_t(i+8)]=std::uint8_t(h1>>(i*8));}
    asset.guid.bytes[6]=std::uint8_t((asset.guid.bytes[6]&0x0f)|0x50);asset.guid.bytes[8]=std::uint8_t((asset.guid.bytes[8]&0x3f)|0x80);
    assetfmt::Chunk chunk;chunk.id=assetfmt::ChunkData;chunk.alignment=64;chunk.bytes=std::move(bytes);
    if(assetfmt::supportsCompression(assetfmt::Compression::LZ4))chunk.compression=assetfmt::Compression::LZ4;
    else if(assetfmt::supportsCompression(assetfmt::Compression::Zstd))chunk.compression=assetfmt::Compression::Zstd;
    asset.chunks.push_back(std::move(chunk));return assetfmt::writeEAsset(path,asset,error);
}

bool loadEAsset(const std::filesystem::path& path,BuiltMesh& out,std::string* error) {
    const auto fail=[&](const std::string& message){if(error)*error=message;return false;};
    assetfmt::Asset asset;if(!assetfmt::readEAsset(path,asset,error))return false;
    if(asset.type!=assetfmt::AssetType::Mesh)return fail("EAsset is not a mesh asset");
    const auto it=std::find_if(asset.chunks.begin(),asset.chunks.end(),[](const assetfmt::Chunk& c){return c.id==assetfmt::ChunkData;});
    if(it==asset.chunks.end())return fail("virtual geometry DATA chunk missing");
    std::uint32_t version{},maxTriangles{},maxVertices{},vertexCount{},clusterCount{},nodeCount{},root{};
    if(it->bytes.size()<4||std::memcmp(it->bytes.data(),"IVG2",4)!=0)return fail("invalid virtual geometry magic");
    // Reader starts at byte zero; consume the four-byte magic explicitly.
    std::span<const std::byte> payload(it->bytes.data()+4,it->bytes.size()-4);Reader r(payload);
    if(!r.u32(version)||version!=kFormatVersion||!r.u32(maxTriangles)||!r.u32(maxVertices)||!r.u32(vertexCount)||!r.u32(clusterCount)||!r.u32(nodeCount)||!r.u32(root))return fail("truncated/unsupported virtual geometry header");
    if(vertexCount>kMaxVertices||clusterCount>kMaxClusters||nodeCount>kMaxNodes)return fail("virtual geometry counts exceed safety limits");
    BuiltMesh mesh;mesh.maxTrianglesPerCluster=maxTriangles;mesh.maxVerticesPerCluster=maxVertices;mesh.rootNode=root;
    mesh.vertices.resize(vertexCount);
    for(auto& v:mesh.vertices)if(!r.vec3(v.position))return fail("invalid/truncated virtual geometry vertex");
    mesh.clusters.resize(clusterCount);
    for(auto& c:mesh.clusters){
        std::uint32_t vc{},ic{};if(!r.u32(vc)||!r.u32(ic)||vc>maxVertices||ic>maxTriangles*3u||ic%3u!=0)return fail("invalid virtual geometry cluster counts");
        c.vertices.resize(vc);for(auto& v:c.vertices)if(!r.u32(v))return fail("truncated meshlet vertex remap");
        c.localIndices.resize(ic);for(auto& idx:c.localIndices)if(!r.u16(idx))return fail("truncated meshlet local indices");
        if(!r.vec3(c.center)||!r.f32(c.radius)||!r.f32(c.error)||!r.vec3(c.coneAxis)||!r.f32(c.coneCutoff))return fail("truncated meshlet metadata");
    }
    mesh.nodes.resize(nodeCount);
    for(auto& n:mesh.nodes)if(!r.vec3(n.center)||!r.f32(n.radius)||!r.f32(n.error)||!r.u32(n.firstCluster)||!r.u32(n.clusterCount)||!r.u32(n.left)||!r.u32(n.right))return fail("truncated hierarchy data");
    if(!r.done())return fail("trailing bytes in virtual geometry DATA chunk");
    std::string reason;if(!validate(mesh,&reason))return fail("invalid virtual geometry: "+reason);
    out=std::move(mesh);return true;
}

bool HzbPyramid::build(const float* depth,int width,int height,DepthConvention convention) {
    m_levels.clear();
    if(!depth||width<=0||height<=0)return false;
    const auto pixels=static_cast<std::uint64_t>(width)*static_cast<std::uint64_t>(height);
    if(pixels>std::numeric_limits<std::size_t>::max())return false;
    Level base{width,height,std::vector<float>(depth,depth+static_cast<std::size_t>(pixels))};
    for(float z:base.depth)if(!std::isfinite(z)||z<0.0f||z>1.0f)return false;
    m_convention=convention;m_levels.push_back(std::move(base));
    while(width>1||height>1){
        const auto& src=m_levels.back();const int nw=std::max(1,(width+1)/2),nh=std::max(1,(height+1)/2);
        const float initial=convention==DepthConvention::ReversedZ?1.0f:0.0f;
        Level dst{nw,nh,std::vector<float>(static_cast<std::size_t>(nw)*nh,initial)};
        for(int y=0;y<nh;++y)for(int x=0;x<nw;++x){float z=initial;
            for(int oy=0;oy<2;++oy)for(int ox=0;ox<2;++ox){const int sx=x*2+ox,sy=y*2+oy;if(sx>=width||sy>=height)continue;const float sample=src.depth[static_cast<std::size_t>(sy)*width+sx];z=convention==DepthConvention::ReversedZ?std::min(z,sample):std::max(z,sample);}
            dst.depth[static_cast<std::size_t>(y)*nw+x]=z;
        }
        m_levels.push_back(std::move(dst));width=nw;height=nh;
    }
    return true;
}

bool HzbPyramid::occluded(int x,int y,int width,int height,float nearestDepth) const {
    if(m_levels.empty()||width<=0||height<=0||!std::isfinite(nearestDepth))return false;
    const auto& base=m_levels.front();
    const std::int64_t right=std::int64_t(x)+width,bottom=std::int64_t(y)+height;
    if(x<0||y<0||right>base.width||bottom>base.height)return false;
    int mip=0;while(mip+1<static_cast<int>(m_levels.size())&&((width+(1<<mip)-1)>>mip)>2&&((height+(1<<mip)-1)>>mip)>2)++mip;
    const auto& level=m_levels[static_cast<std::size_t>(mip)];
    const int scale=1<<mip;
    const int x0=std::clamp(x/scale,0,level.width-1),y0=std::clamp(y/scale,0,level.height-1);
    const int x1=std::clamp(static_cast<int>((right-1)/scale),0,level.width-1),y1=std::clamp(static_cast<int>((bottom-1)/scale),0,level.height-1);
    float farthest=m_convention==DepthConvention::ReversedZ?1.0f:0.0f;
    for(int yy=y0;yy<=y1;++yy)for(int xx=x0;xx<=x1;++xx){const float z=level.depth[static_cast<std::size_t>(yy)*level.width+xx];farthest=m_convention==DepthConvention::ReversedZ?std::min(farthest,z):std::max(farthest,z);}
    return m_convention==DepthConvention::ReversedZ?nearestDepth<farthest-1e-5f:nearestDepth>farthest+1e-5f;
}

RenderPath choosePath(bool enabled,bool gl43,bool bufferStorage) noexcept {
    // BufferStorage is an optional streaming optimization, not a requirement
    // for the GL 4.3 SSBO/compute/indirect-draw visibility path.
    (void)bufferStorage;
    return enabled && gl43 ? RenderPath::Virtualized : RenderPath::ClassicLod;
}

} // namespace irrcry::graphics::vgeom
