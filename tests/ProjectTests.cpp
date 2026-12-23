#include "project/ProjectFile.h"
#include "project/SceneSequence.h"
#include "project/journal/DeltaPayload.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
int main(){using namespace irrcry;namespace fs=std::filesystem;auto dir=fs::temp_directory_path()/"irrcry_project_tests";fs::remove_all(dir);fs::create_directories(dir);project::Project p;p.projectId=assetfmt::Guid("11111111-2222-4333-8444-555555555555");p.name="Test Game";p.version="1.2.3";p.startScene="Scenes/Main.elevel";p.scenes={{"Scenes/Main.elevel",true},{"Scenes/Disabled.elevel",false},{"Scenes/Hub.elevel",true},{"Scenes/Tutorial.elevel",true}};p.worldManifest="World/world_cells.json";p.assets.push_back({assetfmt::Guid("aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee"),"Textures/a.easset",assetfmt::AssetType::Texture});p.inputMaps={"Gameplay","UI"};p.materialFiles={"Materials/Default.emat"};auto json=project::serialize(p);project::Project parsed;project::Diagnostic d;assert(project::deserialize(json,parsed,&d));assert(parsed.projectId==p.projectId&&parsed.assets.size()==1&&parsed.startScene==p.startScene&&parsed.worldManifest==p.worldManifest&&parsed.scenes.size()==4&&parsed.scenes[0].path=="Scenes/Main.elevel"&&parsed.scenes[1].enabled==false);
 assert(project::buildSceneAt(parsed,0)&&project::buildSceneAt(parsed,0)->path=="Scenes/Main.elevel");
 assert(project::buildSceneAt(parsed,1)&&project::buildSceneAt(parsed,1)->path=="Scenes/Hub.elevel");
 assert(project::buildIndexForScene(parsed,"Scenes/Tutorial.elevel")==2);
 assert(!project::buildIndexForScene(parsed,"Scenes/Disabled.elevel"));
 const std::string v1=R"({"schemaVersion":1,"projectId":"11111111-2222-4333-8444-555555555555","name":"Old","version":"1.0","startScene":"Scenes/Main.elevel","assets":[]})";
 assert(project::deserialize(v1,parsed,&d)&&parsed.schemaVersion==project::CurrentSchemaVersion&&parsed.scenes.size()==1&&parsed.scenes[0].path=="Scenes/Main.elevel");
 const std::string v2=R"({"schemaVersion":2,"projectId":"11111111-2222-4333-8444-555555555555","name":"V2","version":"1.0","startScene":"Scenes/Legacy.elevel","assets":[],"inputMaps":[],"materials":[],"settings":{}})";
 assert(project::deserialize(v2,parsed,&d)&&parsed.scenes.size()==1&&parsed.startScene=="Scenes/Legacy.elevel");
 assert(!project::deserialize(R"({"schemaVersion":3,"projectId":"11111111-2222-4333-8444-555555555555","name":"Bad","version":"1","startScene":"../escape.elevel","scenes":[{"path":"../escape.elevel","enabled":true}]})",parsed,&d));
 assert(!project::deserialize(R"({"schemaVersion":2,"projectId":"not-a-uuid","name":"Bad","startScene":"x.elevel"})",parsed,&d));
 assert(!project::deserialize("{ bad json",parsed,&d));
 std::string err; project::SceneSequenceRuntime sequence; assert(sequence.configure(p,&err));
 assert(sequence.activeBuildIndex()==std::nullopt);
 auto nextScene=sequence.adjacent(0,1); assert(nextScene&&*nextScene==1);
 auto afterHub=sequence.adjacent(1,1); assert(afterHub&&*afterHub==2);
 assert(sequence.find("Scenes/Hub.elevel")==1);
 assert(sequence.sceneAt(1,true)&&sequence.sceneAt(1,true)->path=="Scenes/Hub.elevel");
 assert(sequence.sceneAt(2,true)&&sequence.sceneAt(2,true)->path=="Scenes/Tutorial.elevel");
 assert(sequence.sceneAt(1,false)&&sequence.sceneAt(1,false)->path=="Scenes/Disabled.elevel");
 bool loadedAdditive=false;
 assert(sequence.transitionTo(0,project::SceneLoadMode::Replace,[&](const project::BuildScene& scene,project::SceneLoadMode mode,std::string*){assert(scene.path=="Scenes/Main.elevel"&&mode==project::SceneLoadMode::Replace);return true;},[](const project::BuildScene&,std::string*){return true;},&err));
 assert(sequence.activeBuildIndex()==0&&sequence.loadedBuildIndices().size()==1);
 assert(sequence.transitionTo(1,project::SceneLoadMode::Additive,[&](const project::BuildScene& scene,project::SceneLoadMode mode,std::string*){assert(scene.path=="Scenes/Hub.elevel"&&mode==project::SceneLoadMode::Additive);loadedAdditive=true;return true;},[](const project::BuildScene&,std::string*){return true;},&err));
 assert(loadedAdditive&&sequence.activeBuildIndex()==1&&sequence.loadedBuildIndices().size()==2);
 assert(!sequence.find("Scenes/Disabled.elevel"));
 assert(!sequence.transitionTo(3,project::SceneLoadMode::Replace,[](const project::BuildScene&,project::SceneLoadMode,std::string*){return true;},{},&err));
 assert(sequence.unload(0,[](const project::BuildScene&,std::string*){return true;},&err));
 assert(sequence.loadedBuildIndices().size()==1);
 project::Project reordered=p;
 reordered.scenes={{"Scenes/Main.elevel",true},{"Scenes/Tutorial.elevel",true},{"Scenes/Disabled.elevel",false},{"Scenes/Hub.elevel",true}};
 assert(sequence.updateConfiguration(reordered,&err));
 assert(sequence.activeBuildIndex()==2 && sequence.loadedBuildIndices().size()==1 && sequence.loadedBuildIndices().front()==2);
 auto path=dir/"game.eproj";assert(project::saveAtomic(path,p,&err));p.version="1.2.4";assert(project::saveAtomic(path,p,&err));assert(fs::exists(path.string()+".bak"));project::Project loaded;assert(project::load(path,loaded,&d)&&loaded.version=="1.2.4");project::ProjectStore store(path,3);assert(store.acquireLock(&err));project::ProjectLock another;assert(!another.acquire(path,&err));assert(store.autosave(p,&err));auto latestAutosave=store.latestAutosavePath();assert(latestAutosave&&fs::exists(*latestAutosave));p.version="1.2.5";assert(store.autosave(p,&err));latestAutosave=store.latestAutosavePath();assert(latestAutosave&&fs::exists(*latestAutosave));project::Project recovered;std::string source;assert(store.recover(recovered,&source,&err));assert(recovered.version=="1.2.5"&&!source.empty());store.releaseLock();assert(another.acquire(path,&err));another.release();
 // A prefab create/delete is one journal frame, not N unrelated entity deltas.
 project::journal::EntitySnapshot parent; parent.entityId=0xfedcba9876543210ull; parent.name="PrefabRoot"; parent.kind=1;
 project::journal::EntitySnapshot child; child.entityId=0xfedcba9876543211ull; child.name="PrefabChild"; child.kind=1; child.parentId=parent.entityId;
 std::vector<project::journal::EntitySnapshot> prefabEntities{parent,child};
 auto createBatch=project::journal::makePrefabBatchRecord(project::journal::PrefabBatchOperation::Create,prefabEntities);
 assert(createBatch.kind==project::journal::DeltaKind::PrefabBatch&&!createBatch.payload.empty());
 if(!store.appendDelta(std::move(createBatch),nullptr,&err)){std::cerr << "prefab append error: " << err << "\n"; assert(false);}
 project::journal::Snapshot journalState; assert(store.recoverDeltas(journalState,&err));
 assert(journalState.records.size()==2);
 for(const auto& record:journalState.records) assert(record.kind==project::journal::DeltaKind::Custom&&record.key==project::journal::kKeyEntityCreate);
 assert(store.compactDeltas(journalState,&err));
 auto deleteBatch=project::journal::makePrefabBatchRecord(project::journal::PrefabBatchOperation::Delete,prefabEntities);
 assert(store.appendDelta(std::move(deleteBatch),nullptr,&err));
 project::journal::Snapshot afterDelete; assert(store.recoverDeltas(afterDelete,&err));
 assert(afterDelete.records.empty());
 // Exact 64-bit entity identifiers survive the batch encode/decode path.
 auto roundTrip=project::journal::serializePrefabBatch(project::journal::PrefabBatchOperation::Create,prefabEntities,&err);
 auto parsedBatch=project::journal::parsePrefabBatch(roundTrip,&err);
 assert(parsedBatch&&parsedBatch->entities.size()==2&&parsedBatch->entities[0].entityId==parent.entityId&&parsedBatch->entities[1].parentId==parent.entityId);
 // Generic hierarchy deletes use the same validated payload while retaining a
 // distinct versioned journal key; old prefab batches remain accepted above.
 assert(store.compactDeltas(afterDelete,&err));
 auto entityCreate=project::journal::makeEntityBatchRecord(project::journal::PrefabBatchOperation::Create,prefabEntities);
 assert(entityCreate.kind==project::journal::DeltaKind::PrefabBatch&&entityCreate.key=="entity.batch.v1");
 assert(store.appendDelta(std::move(entityCreate),nullptr,&err));
 project::journal::Snapshot entityCreated; assert(store.recoverDeltas(entityCreated,&err));
 assert(entityCreated.records.size()==2);
 auto entityDelete=project::journal::makeEntityBatchRecord(project::journal::PrefabBatchOperation::Delete,prefabEntities);
 assert(store.appendDelta(std::move(entityDelete),nullptr,&err));
 project::journal::Snapshot entityDeleted; assert(store.recoverDeltas(entityDeleted,&err));
 assert(entityDeleted.records.empty());
 fs::remove_all(dir);return 0;}
