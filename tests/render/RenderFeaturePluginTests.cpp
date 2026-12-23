#if IRRCRY_PLUGIN_SHADOW_MESH
#include "render/ShadowMesh.h"
#endif
#if IRRCRY_PLUGIN_MULTI_MESH_INSTANCING
#include "render/MultiMeshPool.h"
#endif

#include <cassert>

using namespace irrcry;
int main(){
#if IRRCRY_PLUGIN_SHADOW_MESH
    {
        const std::vector<core::Vec3> vertices{{0,0,0},{1,0,0},{1,1,0},{0,1,0},{9,9,9}};
        const std::vector<std::uint32_t> indices{0,1,2,0,2,3,0,0,0};
        render::ShadowMesh shadow;
        std::string error;
        assert(render::buildShadowMesh(vertices,indices,shadow,&error));
        assert(shadow.positions.size()==4 && shadow.indices.size()==6);
        auto bad=indices;bad[0]=999;
        assert(!render::buildShadowMesh(vertices,bad,shadow,&error));
        assert(shadow.positions.size()==4 && shadow.indices.size()==6); // failed build is transactional
    }
#endif
#if IRRCRY_PLUGIN_MULTI_MESH_INSTANCING
    {
        render::MultiMeshPool pool(8);
        render::MultiMeshInstance instance;instance.meshKey="mesh-guid";instance.materialKey="mat-guid";
        const auto a=pool.add(instance);const auto b=pool.add(instance);
        assert(a.valid()&&b.valid()&&pool.activeCount()==2);
        const auto built=pool.buildBatches();assert(built.batches.size()==1&&built.batches[0].instances.size()==2);
        render::MultiMeshInstance animated=instance;animated.hasBlendShapes=true;
        assert(!pool.add(animated).valid());
        render::MultiMeshInstance light=instance;light.isLight=true;const auto lightHandle=pool.add(light);
        const auto diagnostic=pool.buildBatches(0);assert(diagnostic.lightInstances==1&&!diagnostic.warnings.empty());
        assert(pool.remove(a));assert(!pool.remove(a));assert(!pool.update(a,instance));
        const auto reused=pool.add(instance);assert(reused.valid()&&reused.index==a.index&&reused.generation!=a.generation);
        pool.clear();assert(pool.activeCount()==0&&!pool.remove(b));
        (void)lightHandle;
    }
#endif
    return 0;
}
