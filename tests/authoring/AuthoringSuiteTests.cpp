#include "authoring/DesignerMesh.h"
#include "authoring/WorldAuthoring.h"
#include "authoring/AssetAuthoring.h"
#include "authoring/AIWorkflows.h"
#include "authoring/CharacterAuthoring.h"
#include "authoring/AudioControls.h"

#include <cassert>
#include <cmath>
#include <filesystem>
#include <iostream>

using namespace irrcry;
int main(){
    // CryDesigner polygon workflow: primitives, extrusion, inset, UVs and safe round-trip.
    authoring::designer::EditableMesh mesh;
    assert(mesh.makeBox({-1,-1,-1},{1,1,1}));
    assert(mesh.faces().size()==6 && mesh.vertices().size()==8);
    mesh.faces()[1].selected=true;
    assert(mesh.extrudeFace(1,0.5f));
    assert(mesh.faces().size()==10);
    mesh.faces()[1].selected=true; mesh.planarUnwrapSelectedFaces();
    assert(mesh.insetFace(1,0.1f));
    assert(mesh.validate().valid);
    const auto meshJson=mesh.toJson(); authoring::designer::EditableMesh mesh2;
    assert(authoring::designer::EditableMesh::fromJson(meshJson,mesh2));
    assert(mesh2.faces().size()==mesh.faces().size());
    authoring::designer::EditableMesh cutter; assert(cutter.makeBox({0,-0.5f,-0.5f},{2,0.5f,0.5f}));
    authoring::designer::EditableMesh booleanMesh; assert(booleanMesh.makeBox({-1,-1,-1},{1,1,1}));
    std::string booleanError; assert(booleanMesh.booleanWith(cutter,authoring::designer::BooleanOperation::Union,1.0e-5f,&booleanError));
    assert(!booleanMesh.faces().empty()&&booleanMesh.validate().valid);
    authoring::designer::EditableMesh subtractMesh;assert(subtractMesh.makeBox({0,0,0},{2,2,2}));
    authoring::designer::EditableMesh subtractCutter;assert(subtractCutter.makeBox({1,1,1},{3,3,3}));
    assert(subtractMesh.booleanWith(subtractCutter,authoring::designer::BooleanOperation::Subtract,1.0e-5f,&booleanError));assert(subtractMesh.validate().valid&&!subtractMesh.faces().empty());
    authoring::designer::EditableMesh intersectMesh;assert(intersectMesh.makeBox({0,0,0},{2,2,2}));
    assert(intersectMesh.booleanWith(subtractCutter,authoring::designer::BooleanOperation::Intersect,1.0e-5f,&booleanError));assert(intersectMesh.validate().valid&&!intersectMesh.faces().empty());
    authoring::designer::EditableMesh sphere; assert(sphere.makeSphere({0,0,0},1,8,16)); assert(sphere.validate().valid);
    authoring::designer::EditableMesh cylinder; assert(cylinder.makeCylinder({0,0,0},1,2,16)); assert(cylinder.validate().valid);
    authoring::designer::EditableMesh lathe;assert(lathe.makeLathe({{.5f,-1.0f},{1.0f,0.0f},{.5f,1.0f}},{0,0,0},16,true));assert(lathe.validate().valid&&lathe.faces().size()==34);
    authoring::designer::EditableMesh bevel;assert(bevel.makeBox({-1,-1,-1},{1,1,1}));assert(bevel.bevelFace(1,.2f,.15f));assert(bevel.validate().valid&&bevel.faces().size()==10);
    authoring::designer::EditableMesh subdiv;assert(subdiv.makeBox({-1,-1,-1},{1,1,1}));assert(subdiv.subdivideCatmullClark());assert(subdiv.faces().size()==24&&subdiv.validate().valid);
    auto backfaceMesh=subdiv;const auto removedBackfaces=backfaceMesh.removeBackfaces({0,0,1});assert(removedBackfaces>0&&backfaceMesh.faces().size()<subdiv.faces().size());

    // Terrain + vegetation painting, erasing, touch/wind bend and terrain OBJ export.
    authoring::terrain::Document terrain;
    assert(terrain.heightfield.reset(17,17,2.0f));
    assert(terrain.heightfield.setHoleCell(4,4,true));
    terrain.refineTiles(); assert(!terrain.tiles().empty());
    assert(terrain.setTileMaterial(0,0,"Terrain/Grass.emat"));
    authoring::terrain::Document terrainRoundTrip;assert(terrainRoundTrip.fromJson(terrain.toJson()));
    assert(terrainRoundTrip.heightfield.width()==17&&terrainRoundTrip.heightfield.isHoleCell(4,4));
    assert(terrainRoundTrip.tiles().size()==terrain.tiles().size());
    auto invalidTerrain=terrain.toJson();assert(!terrainRoundTrip.fromJson("{\"width\":999999}"));
    auto temp=std::filesystem::temp_directory_path()/"irrcry-authoring-terrain.obj";
    assert(terrain.exportObj(temp)); assert(std::filesystem::file_size(temp)>100); std::filesystem::remove(temp);
    authoring::vegetation::Layer vegetation; authoring::vegetation::Settings vs; vs.scatter.radius=5;vs.scatter.minimumSpacing=.5f;vs.scatter.maximumSlopeDegrees=45;
    assert(vegetation.configure("Vegetation/Oak.mesh",vs));
    assert(vegetation.paint(terrain.heightfield,{8,0,8},24)>0);
    const auto count=vegetation.instances().size(); vegetation.touch({8,2,8},1);vegetation.updateWind(1,{1,0,0},1);vegetation.conformToTerrain(terrain.heightfield);
    authoring::vegetation::Layer vegetationRoundTrip;assert(vegetationRoundTrip.fromJson(vegetation.toJson()));
    assert(vegetationRoundTrip.instances().size()==count&&vegetationRoundTrip.asset()==vegetation.asset());
    assert(vegetation.erase({8,2,8},6)==count);assert(vegetation.instances().empty());

    // Material editor asset document and particle authoring/preview.
    authoring::material::MaterialDocument md;md.name="TestMaterial";
    irrcry::material::Node output;output.id=1;output.kind=irrcry::material::NodeKind::Output;output.name="Output";
    assert(md.graph.addNode(output));md.graph.outputNode=1;
    irrcry::material::Node baseColor;baseColor.id=2;baseColor.kind=irrcry::material::NodeKind::Vector3;baseColor.value={.1f,.5f,.8f};assert(md.graph.addNode(baseColor));assert(md.graph.connect({2,1,"BaseColor"}));
    const auto compiledMaterial=md.compile(shader::Target::KeplerGL33);assert(compiledMaterial.shader.success);
    assert(md.setParameter("roughness",{0.4f}));assert(md.assignSubMaterial(0,"Materials/Child.emat"));
    authoring::material::MaterialDocument md2;assert(authoring::material::MaterialDocument::fromJson(md.toJson(),md2));
    assert(md2.name==md.name&&md2.parameters.size()==1);
    authoring::particle::Effect pe;pe.name="Smoke";pe.emitter.maxParticles=128;pe.shape=authoring::particle::Shape::Box;pe.shapeExtents={.5f,.5f,.5f};
    pe.modifiers={authoring::particle::Modifier::Gravity,authoring::particle::Modifier::Drag,authoring::particle::Modifier::Turbulence,authoring::particle::Modifier::SizeOverLife,authoring::particle::Modifier::ColorOverLife,authoring::particle::Modifier::RotationOverLife};pe.rotationSpeedRadians=1.5f;assert(pe.validate().empty());
    authoring::particle::Effect pe2;assert(authoring::particle::Effect::fromJson(pe.toJson(),pe2));assert(pe2.shape==authoring::particle::Shape::Box&&pe2.modifiers.size()==6);
    authoring::particle::Preview preview;assert(preview.setEffect(pe2));preview.setOrigin({10,0,10});preview.play();preview.update(.1f);assert(preview.emitter()!=nullptr&&preview.emitter()->aliveCount()>0);
    assert(preview.emitter()->particles().front().authoringInitialized);assert(preview.emitter()->particles().front().endSize>0);

    // FlowGraph debugger foundation is reused; Schematyc component schema validates typed fields.
    authoring::schematyc::Registry registry;
    assert(registry.registerType({"Transform","Transform",{{"enabled",true,true},{"speed",double(2.0),true}}}));
    authoring::schematyc::EntityClass cls;cls.name="NPC";authoring::schematyc::ComponentInstance ci;ci.typeId="Transform";ci.values["enabled"]=true;ci.values["speed"]=2.0;cls.components.push_back(ci);
    cls.guid=authoring::schematyc::Registry::generateGuid();assert(!cls.guid.empty());
    assert(registry.validate(cls).ok());authoring::schematyc::EntityClass clsRoundTrip;assert(registry.deserialize(registry.serialize(cls),clsRoundTrip));assert(clsRoundTrip.guid==cls.guid&&clsRoundTrip.components.size()==1);
    cls.components[0].values.erase("speed");assert(!registry.validate(cls).ok());

    authoring::behavior::Tree bt;
    authoring::behavior::Node rootNode; rootNode.id=1; rootNode.kind=authoring::behavior::NodeKind::Sequence; rootNode.children={2,3}; assert(bt.add(rootNode));
    assert(bt.add({2,authoring::behavior::NodeKind::ConditionBool,{},"hasTarget",true}));
    assert(bt.add({3,authoring::behavior::NodeKind::Action,{},"attack"}));assert(bt.setRoot(1));assert(bt.validate().empty());
    authoring::behavior::Blackboard bb;bb["hasTarget"]=true;int calls=0;
    auto status=bt.tick(bb,.016,[&](std::string_view action,auto&,double){if(action=="attack")++calls;return authoring::behavior::Status::Success;});
    assert(status==authoring::behavior::Status::Success&&calls==1);
    authoring::behavior::Tree btRoundTrip;assert(btRoundTrip.fromJson(bt.toJson()));assert(btRoundTrip.validate().empty());
    authoring::behavior::Tree resumable;
    authoring::behavior::Node resumeSequence; resumeSequence.id=10; resumeSequence.kind=authoring::behavior::NodeKind::Sequence; resumeSequence.children={11,12}; assert(resumable.add(resumeSequence));
    authoring::behavior::Node resumeWait; resumeWait.id=11; resumeWait.kind=authoring::behavior::NodeKind::Wait; resumeWait.waitSeconds=.15; assert(resumable.add(resumeWait));
    authoring::behavior::Node resumeAction; resumeAction.id=12; resumeAction.kind=authoring::behavior::NodeKind::Action; resumeAction.key="resumeAction"; assert(resumable.add(resumeAction));
    assert(resumable.setRoot(10)); int resumedCalls=0;
    assert(resumable.tick(bb,.1,[&](std::string_view,auto&,double){++resumedCalls;return authoring::behavior::Status::Success;})==authoring::behavior::Status::Running);
    assert(resumable.tick(bb,.1,[&](std::string_view,auto&,double){++resumedCalls;return authoring::behavior::Status::Success;})==authoring::behavior::Status::Success); assert(resumedCalls==1);

    // Schematyc component-class metadata is validated and round-trips independently of the editor UI.
    authoring::schematyc::Registry schematyc;
    assert(schematyc.registerType({"AIBehavior", "AI Behavior", {{"moveSpeed", 3.5, true}, {"enabled", true, true}}}));
    authoring::schematyc::EntityClass npcClass; npcClass.guid=authoring::schematyc::Registry::generateGuid(); npcClass.name="NPC";
    authoring::schematyc::ComponentInstance aiInstance; aiInstance.typeId="AIBehavior"; aiInstance.values={{"moveSpeed",3.5},{"enabled",true}}; npcClass.components.push_back(aiInstance);
    assert(schematyc.validate(npcClass).ok()); authoring::schematyc::EntityClass npcRoundTrip;
    assert(schematyc.deserialize(schematyc.serialize(npcClass),npcRoundTrip)); assert(npcRoundTrip.name=="NPC"&&npcRoundTrip.components.size()==1);

    // Smart objects use nearest available compatible slot with exclusive timed reservations.
    authoring::smartobject::World so;authoring::smartobject::Object chair;chair.id=1;chair.position={2,0,0};chair.tags={"furniture"};chair.interactionSlots.push_back({"sit","Human",{"sit"},true,{ },0});assert(so.upsert(chair));
    auto reservation=so.acquire("agent-1","Human",{0,0,0},{"furniture","sit"},10,2);assert(reservation);assert(!so.acquire("agent-2","Human",{0,0,0},{"furniture","sit"},10,2));
    authoring::smartobject::World soRoundTrip;assert(soRoundTrip.fromJson(so.toJson()));assert(soRoundTrip.objects().size()==1);
    auto replacementChair=chair;replacementChair.interactionSlots.clear();assert(!so.upsert(replacementChair));
    so.expire(13);assert(so.acquire("agent-2","Human",{0,0,0},{"furniture","sit"},13,2));

    // UQS query generation/evaluation/history persistence, and DRS rule matching/cooldown.
    authoring::uqs::Query query;query.name="NearestCover";query.sourceItems={{{1,0,0},1,"cover",{}},{{4,0,0},2,"cover",{}}};
    authoring::uqs::Evaluator distanceEvaluator;
    distanceEvaluator.name="distance"; distanceEvaluator.weight=1.0; distanceEvaluator.deferred=false;
    distanceEvaluator.evaluate=[](const auto&i,const auto&ctx){auto q=ctx.at("querier");auto d=i.position-q;return 1.0/(1.0+std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z));};
    query.evaluators.push_back(std::move(distanceEvaluator));
    authoring::uqs::Engine uqs;auto results=uqs.run(query,{{"querier",{0,0,0}}},42);assert(results.size()==2&&results[0].item.entityId==1);
    authoring::uqs::Engine uqs2;assert(uqs2.loadHistoryJson(uqs.saveHistoryJson()));assert(uqs2.history().size()==1);
    authoring::uqs::TypedContext typed{{"querier",authoring::uqs::Pos3{{0,0,0}}},{"forward",authoring::uqs::Dir3{{0,0,4}}}};std::string typedError;assert(uqs.runTyped(query,typed,43,&typedError).size()==2);
    auto asyncResults=uqs.runAsync(query,{{"querier",{0,0,0}}},44).get();assert(asyncResults.size()==2&&uqs.history().size()==3);
    authoring::drs::System drs;authoring::drs::Rule rule;rule.id="low-health";rule.priority=10;rule.cooldown=1;rule.conditions.push_back({"healthLow",true,false});rule.responses.push_back({"play-vocal","play_trigger",{{"trigger",std::string("npc_hurt")}}});assert(drs.addRule(rule));authoring::drs::Rule secondary;secondary.id="combat-state";secondary.priority=5;secondary.cooldown=4;secondary.responses.push_back({"set-combat","set_state",{}});assert(drs.addRule(secondary));drs.set("healthLow",true);auto firstResponses=drs.evaluateAll();assert(firstResponses.size()==2);assert(!drs.evaluate());drs.advance(1.1);auto firstOnly=drs.evaluate();assert(firstOnly&&firstOnly->id=="play-vocal");authoring::drs::System drsRoundTrip;assert(drsRoundTrip.fromJson(drs.toJson()));assert(drsRoundTrip.rules().size()==2);drsRoundTrip.set("healthLow",true);auto roundTripResponse=drsRoundTrip.evaluate();assert(roundTripResponse&&roundTripResponse->action=="play_trigger");

    // Facial morph animation and Mannequin fragment/tag selection.
    authoring::facial::FaceRig face;assert(face.addMorph({"jawOpen",0,1}));assert(face.addMorph({"smile",0,1}));
    assert(face.addExpression({"Smile",{{"smile",1}}}));authoring::facial::Sequence seq;seq.name="Speak";seq.duration=1;seq.tracks.push_back({"jawOpen",{{0,0},{.5f,1},{1,0}}});assert(face.setSequence(seq));assert(std::abs(*face.sample("jawOpen",.5f)-1)<1e-5f);assert(face.validate().empty());
    authoring::mannequin::FragmentDatabase db;assert(db.addTag({"Locomotion",true}));authoring::mannequin::Fragment frag;frag.name="Move";frag.options.push_back({"Walk",{"walk_loop"},{"Locomotion"},{},1});frag.options.push_back({"Idle",{"idle"},{},{"Locomotion"},1});assert(db.addFragment(frag));assert(db.validate().empty());auto chosen=db.select({"Move",{"Locomotion"},1});assert(chosen&&chosen->option=="Walk");authoring::mannequin::FragmentDatabase db2;assert(db2.fromJson(db.toJson()));

    // ACE control project supports middleware-independent authoring and preview.
    authoring::ace::Project ace;ace.name="GameAudio";assert(ace.upsert({1,authoring::ace::ControlType::Trigger,"weapon_fire","Weapon","Weapon Fire","weapons/fire",0,1,1,false}));
    assert(ace.upsert({2,authoring::ace::ControlType::Parameter,"music_intensity","Music","Music Intensity","music/intensity",0,1,.5f,false}));
    assert(ace.addPreload({"Global","global",{"weapon_fire"},true}));
    authoring::ace::Control wwise;wwise.id=3;wwise.type=authoring::ace::ControlType::Trigger;wwise.name="dialogue_line";wwise.localizedName="Dialogue";wwise.connection="dialogue/line";wwise.middleware=authoring::ace::Middleware::Wwise;assert(ace.upsert(wwise));
    assert(ace.addPreload({"Dialogue","level",{"dialogue_line"},false,authoring::ace::Middleware::Wwise}));
    ace.middlewareFiles.push_back({authoring::ace::Middleware::Wwise,"Audio/Init.bnk"});assert(ace.validate().ok());
    authoring::ace::Project ace2;assert(ace2.deserialize(ace.serialize(authoring::ace::Middleware::SDL)));assert(ace2.controls.size()==2&&ace2.preloads.size()==1);
    authoring::ace::Project wwiseProject;assert(wwiseProject.deserialize(ace.serialize(authoring::ace::Middleware::Wwise)));assert(wwiseProject.controls.size()==1&&wwiseProject.controls[0].middleware==authoring::ace::Middleware::Wwise);assert(wwiseProject.middlewareFiles.size()==1);
    authoring::ace::Controller controller;assert(controller.preview(ace2,1));assert(controller.stopTrigger(ace2,1));assert(controller.setParameter(ace2,2,.75f));assert(controller.loadPreload(ace2,"Global"));assert(controller.backendName().find("Null")!=std::string::npos);
    assert(ace.upsert({4,authoring::ace::ControlType::Parameter,"locked","","Locked","",0,1,.5f,true}));auto modifiedLocked=authoring::ace::Control{4,authoring::ace::ControlType::Parameter,"changed","","","",0,1,.5f,false};assert(!ace.upsert(modifiedLocked));

    std::cout << "Authoring suite PASS\n";
    return 0;
}
