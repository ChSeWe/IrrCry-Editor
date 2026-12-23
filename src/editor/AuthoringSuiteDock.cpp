#include "editor/AuthoringSuiteDock.h"
#include "core/Json.h"
#include "shader_lang/ShaderCompiler.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTimer>
#include <QStringList>
#include <QVBoxLayout>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace irrcry::editor {
namespace {
QDoubleSpinBox* decimal(QWidget* parent, double value, double minimum, double maximum, int decimals = 2) {
    auto* w = new QDoubleSpinBox(parent);
    w->setDecimals(decimals); w->setRange(minimum, maximum); w->setValue(value);
    return w;
}
QSpinBox* integer(QWidget* parent, int value, int minimum, int maximum) {
    auto* w = new QSpinBox(parent); w->setRange(minimum, maximum); w->setValue(value); return w;
}
QPushButton* action(const QString& label, QWidget* parent) { return new QPushButton(label, parent); }
QWidget* pageWithForm(QFormLayout*& form, QWidget* parent) {
    auto* page = new QWidget(parent); auto* layout = new QVBoxLayout(page); form = new QFormLayout();
    layout->addLayout(form); layout->addStretch(1); return page;
}
}

AuthoringSuiteDock::AuthoringSuiteDock(engine::IrrlichtSceneService* scene, QWidget* parent)
    : QWidget(parent), scene_(scene) {
    terrain_.heightfield.reset(65, 65, 0.0f);
    vegetation_.configure("assets/vegetation/default_tree.obj", {});
    material_.name = "New Material";
    particleEffect_.name = "New Particle Effect";
    behaviorTree_.add({1, authoring::behavior::NodeKind::Sequence, {2}, {}, true});
    behaviorTree_.add({2, authoring::behavior::NodeKind::Action, {}, "patrol", true});
    behaviorTree_.setRoot(1);
    audioProject_.name = "Game Audio";
    schematycRegistry_.registerType({"Transform", "Transform", {{"position", core::Vec3{}, true}, {"scale", core::Vec3{1,1,1}, true}}});
    schematycRegistry_.registerType({"AIBehavior", "AI Behavior", {{"moveSpeed", 3.5, true}, {"enabled", true, true}}});
    schematycRegistry_.registerType({"AudioSource", "Audio Source", {{"trigger", std::string{}, false}, {"volume", 0.85, true}}});
    entityClass_.guid = authoring::schematyc::Registry::generateGuid();
    entityClass_.name = "New Entity Class";
    buildUi();
    particleTimer_ = new QTimer(this);
    particleTimer_->setInterval(33);
    connect(particleTimer_, &QTimer::timeout, this, [this] {
        particlePreview_.update(0.033f);
        if (particlePreviewStats_) particlePreviewStats_->setText(
            QStringLiteral("CPU preview: %1 live particles / capacity %2")
                .arg(static_cast<qulonglong>(particlePreview_.emitter() ? particlePreview_.emitter()->aliveCount() : 0))
                .arg(static_cast<qulonglong>(particlePreview_.emitter() ? particlePreview_.emitter()->capacity() : 0)));
    });
}

AuthoringSuiteDock::~AuthoringSuiteDock() = default;

void AuthoringSuiteDock::buildUi() {
    auto* root = new QVBoxLayout(this);
    auto* toolbar = new QHBoxLayout();
    auto* open = action(QStringLiteral("Open…"), this);
    auto* save = action(QStringLiteral("Save As…"), this);
    auto* validate = action(QStringLiteral("Validate"), this);
    toolbar->addWidget(open); toolbar->addWidget(save); toolbar->addWidget(validate); toolbar->addStretch(1);
    root->addLayout(toolbar);
    tabs_ = new QTabWidget(this);
    tabs_->addTab(buildDesignerPage(), QStringLiteral("CryDesigner"));
    tabs_->addTab(buildTerrainPage(), QStringLiteral("Terrain"));
    tabs_->addTab(buildVegetationPage(), QStringLiteral("Vegetation"));
    tabs_->addTab(buildMaterialPage(), QStringLiteral("Material"));
    tabs_->addTab(buildParticlePage(), QStringLiteral("Particles"));
    tabs_->addTab(buildBehaviorPage(), QStringLiteral("Behavior Tree"));
    tabs_->addTab(buildSmartObjectPage(), QStringLiteral("Smart Objects"));
    tabs_->addTab(buildUqsPage(), QStringLiteral("UQS"));
    tabs_->addTab(buildDrsPage(), QStringLiteral("DRS"));
    tabs_->addTab(buildSchematycPage(), QStringLiteral("Schematyc"));
    tabs_->addTab(buildCharacterPage(), QStringLiteral("Facial"));
    tabs_->addTab(buildMannequinPage(), QStringLiteral("Mannequin"));
    tabs_->addTab(buildAudioPage(), QStringLiteral("ACE Audio"));
    root->addWidget(tabs_, 1);
    status_ = new QLabel(QStringLiteral("Authoring models ready. Save documents as JSON sidecar assets."), this);
    status_->setWordWrap(true); root->addWidget(status_);
    connect(open, &QPushButton::clicked, this, [this] { openCurrentDocument(); });
    connect(save, &QPushButton::clicked, this, [this] { saveCurrentDocument(); });
    connect(validate, &QPushButton::clicked, this, [this] { validateCurrentDocument(); });
}

QWidget* AuthoringSuiteDock::buildDesignerPage() {
    QFormLayout* form{}; auto* page = pageWithForm(form, tabs_);
    designerPrimitive_ = new QComboBox(page);
    designerPrimitive_->addItems({"Box", "Disc", "Cylinder", "Cone", "Sphere", "Stairs"});
    designerSize_ = decimal(page, 1.0, 0.05, 10000.0);
    designerSegments_ = integer(page, 24, 3, 256);
    designerStats_ = new QLabel(QStringLiteral("No mesh generated"), page);
    form->addRow(QStringLiteral("Primitive"), designerPrimitive_);
    form->addRow(QStringLiteral("Size / radius"), designerSize_);
    form->addRow(QStringLiteral("Segments / steps"), designerSegments_);
    form->addRow(QStringLiteral("Mesh"), designerStats_);
    auto* generate = action(QStringLiteral("Generate primitive"), page);
    auto* select = action(QStringLiteral("Select all faces"), page);
    auto* inset = action(QStringLiteral("Inset selected faces by 0.05"), page);
    auto* extrude = action(QStringLiteral("Extrude selected faces by 0.25"), page);
    auto* subdivide = action(QStringLiteral("Catmull–Clark subdivide"), page);
    auto* validate = action(QStringLiteral("Validate topology"), page);
    auto* spawn = action(QStringLiteral("Export OBJ and place in scene"), page);
    form->addRow(generate); form->addRow(select); form->addRow(inset); form->addRow(extrude);
    form->addRow(subdivide); form->addRow(validate); form->addRow(spawn);
    connect(generate, &QPushButton::clicked, this, [this] {
        const float s = float(designerSize_->value()); const auto n = unsigned(designerSegments_->value()); bool ok=false;
        switch (designerPrimitive_->currentIndex()) {
            case 0: ok=designerMesh_.makeBox({-s,-s,-s},{s,s,s}); break;
            case 1: ok=designerMesh_.makeDisc({},s,n); break;
            case 2: ok=designerMesh_.makeCylinder({},s,s*2,n); break;
            case 3: ok=designerMesh_.makeCone({},s,s*2,n); break;
            case 4: ok=designerMesh_.makeSphere({},s,std::max(2u,n/2),n); break;
            case 5: ok=designerMesh_.makeStairs({-s,0,-s},{s,s*2,s},std::max(1u,n/4)); break;
        }
        designerStats_->setText(ok ? QStringLiteral("%1 vertices · %2 faces").arg(static_cast<qulonglong>(designerMesh_.vertices().size())).arg(static_cast<qulonglong>(designerMesh_.faces().size())) : QStringLiteral("Primitive generation failed"));
        setStatus(ok ? QStringLiteral("Designer primitive created.") : QStringLiteral("Invalid primitive parameters."), !ok);
    });
    connect(select, &QPushButton::clicked, this, [this] { designerMesh_.selectAll(); });
    connect(inset, &QPushButton::clicked, this, [this] {
        std::size_t done=0; const auto originalFaceCount=designerMesh_.faces().size(); for (std::uint32_t i=0;i<originalFaceCount;++i) if (designerMesh_.faces()[i].selected && designerMesh_.insetFace(i,0.05f)) ++done;
        setStatus(QStringLiteral("Inset applied to %1 selected faces.").arg(done), done==0);
    });
    connect(extrude, &QPushButton::clicked, this, [this] {
        std::size_t done=0; const auto originalFaceCount=designerMesh_.faces().size(); for (std::uint32_t i=0;i<originalFaceCount;++i) if (designerMesh_.faces()[i].selected && designerMesh_.extrudeFace(i,0.25f)) ++done;
        setStatus(QStringLiteral("Extruded %1 selected faces.").arg(done), done==0);
    });
    connect(subdivide, &QPushButton::clicked, this, [this] { const bool ok=designerMesh_.subdivideCatmullClark(1); designerStats_->setText(QStringLiteral("%1 vertices · %2 faces").arg(static_cast<qulonglong>(designerMesh_.vertices().size())).arg(static_cast<qulonglong>(designerMesh_.faces().size()))); setStatus(ok?QStringLiteral("Subdivision complete."):QStringLiteral("Subdivision failed."),!ok); });
    connect(validate, &QPushButton::clicked, this, [this] { const auto v=designerMesh_.validate(); setStatus(v.valid?QStringLiteral("Mesh topology is valid."):QString::fromStdString(v.errors.empty()?"Mesh invalid":v.errors.front()),!v.valid); });
    connect(spawn, &QPushButton::clicked, this, [this] { spawnDesignerMesh(); });
    return page;
}

QWidget* AuthoringSuiteDock::buildTerrainPage() {
    QFormLayout* form{}; auto* page=pageWithForm(form,tabs_);
    terrainBrush_=new QComboBox(page); terrainBrush_->addItems({"Raise","Lower","Smooth","Flatten"});
    terrainRadius_=decimal(page,5.0,0.25,128.0); terrainStrength_=decimal(page,1.0,0.01,100.0);
    auto* centerX=decimal(page,32,0,64); auto* centerZ=decimal(page,32,0,64);
    form->addRow(QStringLiteral("Brush"),terrainBrush_);form->addRow(QStringLiteral("Radius (cells)"),terrainRadius_);form->addRow(QStringLiteral("Strength"),terrainStrength_);form->addRow(QStringLiteral("Center X"),centerX);form->addRow(QStringLiteral("Center Z"),centerZ);
    auto* apply=action(QStringLiteral("Apply brush"),page);auto* refine=action(QStringLiteral("Rebuild terrain tiles"),page);auto* exportObj=action(QStringLiteral("Export terrain OBJ…"),page);auto* spawn=action(QStringLiteral("Export and place terrain in scene"),page);
    form->addRow(apply);form->addRow(refine);form->addRow(exportObj);form->addRow(spawn);
    connect(apply,&QPushButton::clicked,this,[this,centerX,centerZ]{
        using B=worldtools::TerrainBrush; const B b=terrainBrush_->currentIndex()==0?B::Raise:terrainBrush_->currentIndex()==1?B::Lower:terrainBrush_->currentIndex()==2?B::Smooth:B::Flatten;
        const bool ok=terrain_.heightfield.applyBrush(float(centerX->value()),float(centerZ->value()),float(terrainRadius_->value()),float(terrainStrength_->value()),1.0f,b);
        setStatus(ok?QStringLiteral("Terrain brush applied."):QStringLiteral("Terrain brush could not be applied."),!ok);
    });
    connect(refine,&QPushButton::clicked,this,[this]{terrain_.refineTiles();setStatus(QStringLiteral("Terrain tiles rebuilt: %1 tiles.").arg(static_cast<qulonglong>(terrain_.tiles().size())));});
    connect(exportObj,&QPushButton::clicked,this,[this]{const auto p=QFileDialog::getSaveFileName(this,QStringLiteral("Export terrain mesh"),QStringLiteral("Terrain.obj"),QStringLiteral("Wavefront OBJ (*.obj)"));if(p.isEmpty())return;std::string e;const bool ok=terrain_.exportObj(p.toStdString(),1.0f,&e);setStatus(ok?QStringLiteral("Terrain OBJ exported."):QString::fromStdString(e),!ok);});
    connect(spawn,&QPushButton::clicked,this,[this]{spawnTerrainMesh();});
    return page;
}

QWidget* AuthoringSuiteDock::buildVegetationPage() {
    QFormLayout* form{};auto* page=pageWithForm(form,tabs_);
    vegetationAsset_=new QLineEdit(QStringLiteral("assets/vegetation/default_tree.obj"),page);vegetationCount_=integer(page,128,1,10000);
    auto* radius=decimal(page,8,0.5,1024);auto* spacing=decimal(page,1,0.1,128);auto* minSlope=decimal(page,0,0,89);auto* maxSlope=decimal(page,35,0,89);
    form->addRow(QStringLiteral("Mesh asset"),vegetationAsset_);form->addRow(QStringLiteral("Instances"),vegetationCount_);form->addRow(QStringLiteral("Scatter radius"),radius);form->addRow(QStringLiteral("Minimum spacing"),spacing);form->addRow(QStringLiteral("Minimum slope"),minSlope);form->addRow(QStringLiteral("Maximum slope"),maxSlope);
    auto* paint=action(QStringLiteral("Paint vegetation around terrain center"),page);auto* erase=action(QStringLiteral("Erase vegetation within scatter radius"),page);auto* conform=action(QStringLiteral("Conform instances to terrain"),page);auto* spawn=action(QStringLiteral("Place instances in live scene"),page);
    form->addRow(paint);form->addRow(erase);form->addRow(conform);form->addRow(spawn);
    connect(paint,&QPushButton::clicked,this,[this,radius,spacing,minSlope,maxSlope]{
        authoring::vegetation::Settings s;s.scatter.radius=float(radius->value());s.scatter.minimumSpacing=float(spacing->value());s.scatter.minimumSlopeDegrees=float(minSlope->value());s.scatter.maximumSlopeDegrees=float(maxSlope->value());
        if(!vegetation_.configure(vegetationAsset_->text().trimmed().toStdString(),s)){setStatus(QStringLiteral("Vegetation settings or asset path are invalid."),true);return;}
        const auto count=vegetation_.paint(terrain_.heightfield,{32,0,32},std::size_t(vegetationCount_->value()));setStatus(QStringLiteral("Painted %1 instances; layer total %2.").arg(static_cast<qulonglong>(count)).arg(static_cast<qulonglong>(vegetation_.instances().size())));
    });
    connect(erase,&QPushButton::clicked,this,[this,radius]{const auto n=vegetation_.erase({32,0,32},float(radius->value()));setStatus(QStringLiteral("Erased %1 instances.").arg(n));});
    connect(conform,&QPushButton::clicked,this,[this]{vegetation_.conformToTerrain(terrain_.heightfield);setStatus(QStringLiteral("Vegetation conformed to terrain."));});
    connect(spawn,&QPushButton::clicked,this,[this]{spawnVegetation();});
    return page;
}

QWidget* AuthoringSuiteDock::buildMaterialPage() {
    QFormLayout* form{};auto* page=pageWithForm(form,tabs_);materialName_=new QLineEdit(QStringLiteral("New Material"),page);materialTarget_=new QComboBox(page);materialTarget_->addItem(QStringLiteral("NVIDIA Kepler / OpenGL 3.3"),QStringLiteral("kepler"));materialTarget_->addItem(QStringLiteral("OpenGL 3.3 (NVIDIA binary cache)"),QStringLiteral("nvidia_gl33"));
    form->addRow(QStringLiteral("Material name"),materialName_);form->addRow(QStringLiteral("Shader target"),materialTarget_);
    auto* reset=action(QStringLiteral("Create basic PBR material graph"),page);auto* validate=action(QStringLiteral("Validate material"),page);auto* compile=action(QStringLiteral("Compile shader to cache…"),page);
    form->addRow(reset);form->addRow(validate);form->addRow(compile);
    connect(reset,&QPushButton::clicked,this,[this]{material_={};material_.name=materialName_->text().trimmed().toStdString();material::Node color;color.id=1;color.kind=material::NodeKind::Vector3;color.name="Base Color";color.value={0.65f,0.35f,0.15f};material::Node output;output.id=2;output.kind=material::NodeKind::Output;output.name="Surface Output";material_.graph.addNode(color);material_.graph.addNode(output);material_.graph.outputNode=2;std::string e;material_.graph.connect({1,2,"BaseColor"},&e);setStatus(QStringLiteral("Basic material graph created."));});
    connect(validate,&QPushButton::clicked,this,[this]{material_.name=materialName_->text().trimmed().toStdString();const auto errors=material_.validate(std::filesystem::current_path());setStatus(errors.empty()?QStringLiteral("Material document is valid."):QString::fromStdString(errors.front()),!errors.empty());});
    connect(compile,&QPushButton::clicked,this,[this]{material_.name=materialName_->text().trimmed().toStdString();const auto path=QFileDialog::getSaveFileName(this,QStringLiteral("Write shader cache"),QStringLiteral("Material.shadercache"),QStringLiteral("Shader cache (*.shadercache);;All files (*)"));if(path.isEmpty())return;std::string e;material::CompiledMaterial compiled;const auto target=materialTarget_->currentIndex()==0?shader::Target::KeplerGL33:shader::Target::KeplerGL33Nvidia;const bool ok=material_.compileToCache(target,path.toStdString(),&compiled,&e);setStatus(ok?QStringLiteral("Shader compiled and cache written (%1 bytes of source)." ).arg(static_cast<qulonglong>(compiled.shader.vertexSource.size()+compiled.shader.fragmentSource.size())):QString::fromStdString(e),!ok);});
    return page;
}

QWidget* AuthoringSuiteDock::buildParticlePage() {
    QFormLayout* form{};auto* page=pageWithForm(form,tabs_);particleName_=new QLineEdit(QStringLiteral("New Particle Effect"),page);particleShape_=new QComboBox(page);particleShape_->addItems({"Point","Sphere","Cone","Box","Mesh Surface"});particleRate_=decimal(page,18,0,100000);particleLifetime_=decimal(page,1.6,0.01,600);particleMaximum_=integer(page,512,1,2000000);
    form->addRow(QStringLiteral("Effect name"),particleName_);form->addRow(QStringLiteral("Emitter shape"),particleShape_);form->addRow(QStringLiteral("Particles / second"),particleRate_);form->addRow(QStringLiteral("Lifetime (seconds)"),particleLifetime_);form->addRow(QStringLiteral("Maximum particles"),particleMaximum_);
    auto* play=action(QStringLiteral("Play CPU preview"),page);auto* stop=action(QStringLiteral("Stop preview"),page);auto* spawn=action(QStringLiteral("Create configured runtime emitter in scene"),page);particlePreviewStats_=new QLabel(QStringLiteral("Preview stopped"),page);form->addRow(play);form->addRow(stop);form->addRow(spawn);form->addRow(particlePreviewStats_);
    auto update=[this]{particleEffect_.name=particleName_->text().trimmed().toStdString();particleEffect_.shape=static_cast<authoring::particle::Shape>(particleShape_->currentIndex());particleEffect_.emitter.particlesPerSecond=float(particleRate_->value());particleEffect_.emitter.particleLifetimeSec=float(particleLifetime_->value());particleEffect_.emitter.maxParticles=std::size_t(particleMaximum_->value());};
    connect(play,&QPushButton::clicked,this,[this,update]{update();std::string e;if(!particlePreview_.setEffect(particleEffect_,&e)){setStatus(QString::fromStdString(e),true);return;}particlePreview_.setOrigin({0,1,0});particlePreview_.play();particleTimer_->start();setStatus(QStringLiteral("CPU particle preview running."));});
    connect(stop,&QPushButton::clicked,this,[this]{particleTimer_->stop();particlePreview_.stop();if(particlePreviewStats_)particlePreviewStats_->setText(QStringLiteral("Preview stopped"));});
    connect(spawn,&QPushButton::clicked,this,[this,update]{update();spawnParticleEmitter();});
    return page;
}

QWidget* AuthoringSuiteDock::buildBehaviorPage() {
    QFormLayout* form{};auto* page=pageWithForm(form,tabs_);behaviorKey_=new QLineEdit(QStringLiteral("hasTarget"),page);behaviorAction_=new QLineEdit(QStringLiteral("patrol"),page);behaviorResult_=new QLabel(QStringLiteral("Tree not evaluated"),page);
    form->addRow(QStringLiteral("Condition key"),behaviorKey_);form->addRow(QStringLiteral("Action key"),behaviorAction_);
    auto* reset=action(QStringLiteral("Create Sequence → Condition → Action tree"),page);auto* run=action(QStringLiteral("Evaluate one runtime tick"),page);auto* apply=action(QStringLiteral("Attach tree to selected AI scene entity"),page);form->addRow(reset);form->addRow(run);form->addRow(apply);form->addRow(behaviorResult_);
    connect(reset,&QPushButton::clicked,this,[this]{behaviorTree_={};behaviorTree_.add({1,authoring::behavior::NodeKind::Sequence,{2,3},{},true});behaviorTree_.add({2,authoring::behavior::NodeKind::ConditionBool,{},behaviorKey_->text().toStdString(),true});behaviorTree_.add({3,authoring::behavior::NodeKind::Action,{},behaviorAction_->text().toStdString(),true});behaviorTree_.setRoot(1);setStatus(QStringLiteral("Behavior tree rebuilt."));});
    connect(run,&QPushButton::clicked,this,[this]{authoring::behavior::Blackboard blackboard;blackboard[behaviorKey_->text().toStdString()]=true;int calls=0;const auto result=behaviorTree_.tick(blackboard,0.016,[&calls](std::string_view,auto&,double){++calls;return authoring::behavior::Status::Success;});const auto name=result==authoring::behavior::Status::Success?"Success":result==authoring::behavior::Status::Running?"Running":"Failure";behaviorResult_->setText(QStringLiteral("%1 · action callbacks: %2").arg(QString::fromLatin1(name)).arg(calls));});
    connect(apply,&QPushButton::clicked,this,[this]{if(!scene_||!selectedEntity_.isValid()){setStatus(QStringLiteral("Select an AI scene entity first."),true);return;}authoring::behavior::Blackboard blackboard;blackboard[behaviorKey_->text().toStdString()]=true;const bool ok=scene_->setEntityBehaviorTree(selectedEntity_,behaviorTree_,std::move(blackboard));setStatus(ok?QStringLiteral("Behavior tree attached to selected entity; it will be ticked by the runtime AI service."):QStringLiteral("Behavior tree could not be attached. Check tree validation and scene entity."),!ok);});
    return page;
}

QWidget* AuthoringSuiteDock::buildSmartObjectPage() {
    QFormLayout* form{};auto* page=pageWithForm(form,tabs_);smartObjectTag_=new QLineEdit(QStringLiteral("furniture"),page);smartSlotType_=new QLineEdit(QStringLiteral("Human"),page);smartResult_=new QLabel(QStringLiteral("No reservation test performed"),page);
    form->addRow(QStringLiteral("Object tag"),smartObjectTag_);form->addRow(QStringLiteral("User type"),smartSlotType_);auto* create=action(QStringLiteral("Create sample Smart Object"),page);auto* reserve=action(QStringLiteral("Acquire compatible slot"),page);auto* release=action(QStringLiteral("Release reservation"),page);form->addRow(create);form->addRow(reserve);form->addRow(release);form->addRow(smartResult_);
    connect(create,&QPushButton::clicked,this,[this]{smartObjects_={};authoring::smartobject::Object o;o.id=1;o.position={2,0,0};o.tags={smartObjectTag_->text().toStdString()};o.interactionSlots.push_back({"default",smartSlotType_->text().toStdString(),{"use"},true,{},0});smartObjects_.upsert(std::move(o));smartResult_->setText(QStringLiteral("Sample object and one use slot created."));});
    connect(reserve,&QPushButton::clicked,this,[this]{const auto r=smartObjects_.acquire("editor-preview",smartSlotType_->text().toStdString(),{0,0,0},{smartObjectTag_->text().toStdString(),"use"},0.0,10.0);smartResult_->setText(r?QStringLiteral("Reserved object %1 / slot %2").arg(r->objectId).arg(QString::fromStdString(r->slotId)):QStringLiteral("No compatible slot available"));});
    connect(release,&QPushButton::clicked,this,[this]{smartResult_->setText(smartObjects_.release("editor-preview")?QStringLiteral("Reservation released."):QStringLiteral("No reservation to release."));});
    return page;
}

QWidget* AuthoringSuiteDock::buildUqsPage() {
    QFormLayout* form{};auto* page=pageWithForm(form,tabs_);uqsCandidateCount_=integer(page,16,2,512);uqsResult_=new QLabel(QStringLiteral("No query executed"),page);form->addRow(QStringLiteral("Candidate count"),uqsCandidateCount_);auto* run=action(QStringLiteral("Run nearest-candidate query"),page);auto* apply=action(QStringLiteral("Set best candidate as selected AI target"),page);form->addRow(run);form->addRow(apply);form->addRow(uqsResult_);
    connect(run,&QPushButton::clicked,this,[this]{authoring::uqs::Query q;q.name="NearestCandidate";for(int i=0;i<uqsCandidateCount_->value();++i)q.sourceItems.push_back({{float(i+1),0,float((i*7)%11)},std::uint64_t(i+1),"candidate",{}});authoring::uqs::Evaluator e;e.name="distance";e.evaluate=[](const auto& item,const auto& ctx){const auto p=ctx.at("querier");const auto d=item.position-p;return 1.0/(1.0+std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z));};q.evaluators.push_back(std::move(e));q.maximumResults=8;const auto results=uqs_.run(q,{{"querier",{0,0,0}}},0.0);hasUqsCandidate_=!results.empty();if(hasUqsCandidate_)lastUqsCandidate_=results.front().item.position;uqsResult_->setText(results.empty()?QStringLiteral("No candidates returned"):QStringLiteral("Best: %1 · score %2 · %3 results").arg(static_cast<qulonglong>(results.front().item.entityId)).arg(results.front().score,0,'f',4).arg(static_cast<qulonglong>(results.size())));});
    connect(apply,&QPushButton::clicked,this,[this]{const bool ok=hasUqsCandidate_&&scene_&&selectedEntity_.isValid()&&scene_->setAITarget(selectedEntity_,lastUqsCandidate_);setStatus(ok?QStringLiteral("Best UQS candidate assigned as the selected entity's AI target."):QStringLiteral("No candidate or selected AI entity is available."),!ok);});
    return page;
}

QWidget* AuthoringSuiteDock::buildDrsPage() {
    QFormLayout* form{};auto* page=pageWithForm(form,tabs_);drsConditionKey_=new QLineEdit(QStringLiteral("healthLow"),page);drsAction_=new QLineEdit(QStringLiteral("play_hurt_vocal"),page);drsResult_=new QLabel(QStringLiteral("No rule evaluated"),page);form->addRow(QStringLiteral("Boolean condition"),drsConditionKey_);form->addRow(QStringLiteral("Response action"),drsAction_);auto* create=action(QStringLiteral("Create / replace response rule"),page);auto* evaluate=action(QStringLiteral("Set condition true and evaluate"),page);form->addRow(create);form->addRow(evaluate);form->addRow(drsResult_);
    connect(create,&QPushButton::clicked,this,[this]{authoring::drs::Rule r;r.id="editor-rule";r.priority=10;r.cooldown=1;r.conditions.push_back({drsConditionKey_->text().toStdString(),true,false});r.responses.push_back({"editor-response",drsAction_->text().toStdString(),{}});drs_.removeRule(r.id);const bool ok=drs_.addRule(std::move(r));setStatus(ok?QStringLiteral("DRS rule created."):QStringLiteral("DRS rule rejected."),!ok);});
    connect(evaluate,&QPushButton::clicked,this,[this]{drs_.set(drsConditionKey_->text().toStdString(),true);const auto r=drs_.evaluate();if(!r){drsResult_->setText(QStringLiteral("No eligible response (check rule / cooldown)."));return;}drsResult_->setText(QStringLiteral("Response: %1").arg(QString::fromStdString(r->action)));if(r->action.rfind("play_",0)==0&&scene_&&scene_->isAttached()){const bool sent=scene_->playAudioTrigger(r->action);setStatus(sent?QStringLiteral("DRS response dispatched to runtime audio service."):QStringLiteral("DRS selected a trigger but the runtime audio service rejected it."),!sent);}});
    return page;
}

QWidget* AuthoringSuiteDock::buildSchematycPage() {
    QFormLayout* form{}; auto* page=pageWithForm(form,tabs_);
    entityClassName_=new QLineEdit(QString::fromStdString(entityClass_.name),page);
    entityComponentType_=new QComboBox(page);
    entityComponentType_->addItems({QStringLiteral("Transform"),QStringLiteral("AIBehavior"),QStringLiteral("AudioSource")});
    entityClassResult_=new QLabel(QStringLiteral("No entity class changes"),page);entityClassResult_->setWordWrap(true);
    form->addRow(QStringLiteral("Entity class name"),entityClassName_);form->addRow(QStringLiteral("Component type"),entityComponentType_);
    auto* add=action(QStringLiteral("Add component to entity class"),page);auto* validate=action(QStringLiteral("Validate entity class"),page);auto* regenerate=action(QStringLiteral("Generate new class GUID"),page);
    form->addRow(add);form->addRow(validate);form->addRow(regenerate);form->addRow(entityClassResult_);
    connect(add,&QPushButton::clicked,this,[this]{entityClass_.name=entityClassName_->text().trimmed().toStdString();authoring::schematyc::ComponentInstance c;c.typeId=entityComponentType_->currentText().toStdString();const auto* type=schematycRegistry_.find(c.typeId);if(!type){setStatus(QStringLiteral("Unknown component type."),true);return;}for(const auto& field:type->fields)c.values.emplace(field.name,field.defaultValue);entityClass_.components.push_back(std::move(c));entityClassResult_->setText(QStringLiteral("%1 component instances attached.").arg(static_cast<qulonglong>(entityClass_.components.size())));});
    connect(validate,&QPushButton::clicked,this,[this]{entityClass_.name=entityClassName_->text().trimmed().toStdString();const auto v=schematycRegistry_.validate(entityClass_);const bool ok=v.ok();entityClassResult_->setText(ok?QStringLiteral("Entity class is valid (%1 components). ").arg(static_cast<qulonglong>(entityClass_.components.size())):QString::fromStdString(v.errors.front()));setStatus(ok?QStringLiteral("Schematyc entity class validation passed."):entityClassResult_->text(),!ok);});
    connect(regenerate,&QPushButton::clicked,this,[this]{entityClass_.guid=authoring::schematyc::Registry::generateGuid();entityClassResult_->setText(QStringLiteral("New GUID: %1").arg(QString::fromStdString(entityClass_.guid)));});
    return page;
}

QWidget* AuthoringSuiteDock::buildCharacterPage() {
    QFormLayout* form{};auto* page=pageWithForm(form,tabs_);faceMorphName_=new QLineEdit(QStringLiteral("jawOpen"),page);faceMorphValue_=decimal(page,0.5,0,1);facePreview_=new QLabel(QStringLiteral("No facial rig"),page);form->addRow(QStringLiteral("Morph target"),faceMorphName_);form->addRow(QStringLiteral("Preview value"),faceMorphValue_);auto* add=action(QStringLiteral("Add morph target"),page);auto* expression=action(QStringLiteral("Add sample Smile expression"),page);auto* preview=action(QStringLiteral("Evaluate facial pose"),page);form->addRow(add);form->addRow(expression);form->addRow(preview);form->addRow(facePreview_);
    connect(add,&QPushButton::clicked,this,[this]{const bool ok=faceRig_.addMorph({faceMorphName_->text().toStdString(),0,1});setStatus(ok?QStringLiteral("Morph target added."):QStringLiteral("Morph target already exists or is invalid."),!ok);});
    connect(expression,&QPushButton::clicked,this,[this]{if(faceRig_.morphs().empty()){setStatus(QStringLiteral("Add a morph target first."),true);return;}authoring::facial::Expression e;e.name="Smile";e.weights[faceRig_.morphs().front().name]=1;const bool ok=faceRig_.addExpression(std::move(e));setStatus(ok?QStringLiteral("Smile expression added."):QStringLiteral("Expression could not be added."),!ok);});
    connect(preview,&QPushButton::clicked,this,[this]{const auto pose=faceRig_.samplePose(0.0f,{{"Smile",float(faceMorphValue_->value())}});QStringList lines;for(const auto&[n,v]:pose)lines<<QStringLiteral("%1 = %2").arg(QString::fromStdString(n)).arg(v,0,'f',3);facePreview_->setText(lines.isEmpty()?QStringLiteral("No morph targets"):lines.join(QStringLiteral("\n")));});
    return page;
}

QWidget* AuthoringSuiteDock::buildMannequinPage() {
    QFormLayout* form{};auto* page=pageWithForm(form,tabs_);mannequinFragment_=new QLineEdit(QStringLiteral("Locomotion"),page);mannequinClip_=new QLineEdit(QStringLiteral("walk_loop"),page);animationClip_=new QLineEdit(QStringLiteral("idle"),page);animationSpeed_=decimal(page,24,0.1,240);
    form->addRow(QStringLiteral("Fragment"),mannequinFragment_);form->addRow(QStringLiteral("Animation clip"),mannequinClip_);form->addRow(QStringLiteral("Selected entity clip"),animationClip_);form->addRow(QStringLiteral("Playback speed"),animationSpeed_);auto* addTag=action(QStringLiteral("Add Locomotion tag"),page);auto* addFragment=action(QStringLiteral("Create Walk fragment option"),page);auto* choose=action(QStringLiteral("Resolve fragment selection"),page);auto* play=action(QStringLiteral("Play clip on selected scene entity"),page);form->addRow(addTag);form->addRow(addFragment);form->addRow(choose);form->addRow(play);
    connect(addTag,&QPushButton::clicked,this,[this]{setStatus(mannequin_.addTag({"Locomotion",true})?QStringLiteral("Tag added."):QStringLiteral("Tag already exists."));});
    connect(addFragment,&QPushButton::clicked,this,[this]{authoring::mannequin::Fragment f;f.name=mannequinFragment_->text().toStdString();f.options.push_back({"Walk",{mannequinClip_->text().toStdString()},{"Locomotion"},{},1.0f});setStatus(mannequin_.addFragment(std::move(f))?QStringLiteral("Fragment added."):QStringLiteral("Fragment already exists or invalid."));});
    connect(choose,&QPushButton::clicked,this,[this]{const auto r=mannequin_.select({mannequinFragment_->text().toStdString(),{"Locomotion"},1});setStatus(r?QStringLiteral("Selected option %1 (%2 clips)").arg(QString::fromStdString(r->option)).arg(static_cast<qulonglong>(r->clips.size())):QStringLiteral("No fragment option matches the active tags."),!r.has_value());});
    connect(play,&QPushButton::clicked,this,[this]{playSelectedAnimation();});
    return page;
}

QWidget* AuthoringSuiteDock::buildAudioPage() {
    QFormLayout* form{};auto* page=pageWithForm(form,tabs_);audioControlName_=new QLineEdit(QStringLiteral("weapon_fire"),page);audioConnection_=new QLineEdit(QStringLiteral("weapons/fire"),page);audioTriggerName_=new QLineEdit(QStringLiteral("weapons/fire"),page);
    form->addRow(QStringLiteral("Control name"),audioControlName_);form->addRow(QStringLiteral("Runtime trigger / connection"),audioConnection_);form->addRow(QStringLiteral("Preview trigger"),audioTriggerName_);auto* add=action(QStringLiteral("Add trigger control"),page);auto* validate=action(QStringLiteral("Validate ACE project"),page);auto* preview=action(QStringLiteral("Preview through active scene audio service"),page);form->addRow(add);form->addRow(validate);form->addRow(preview);
    connect(add,&QPushButton::clicked,this,[this]{authoring::ace::Control c;c.id=audioProject_.controls.empty()?1:audioProject_.controls.back().id+1;c.type=authoring::ace::ControlType::Trigger;c.name=audioControlName_->text().toStdString();c.localizedName=c.name;c.connection=audioConnection_->text().toStdString();const bool ok=audioProject_.upsert(std::move(c));setStatus(ok?QStringLiteral("ACE trigger control added."):QStringLiteral("ACE control rejected."),!ok);});
    connect(validate,&QPushButton::clicked,this,[this]{const auto v=audioProject_.validate();setStatus(v.ok()?QStringLiteral("ACE project is valid."):QString::fromStdString(v.errors.front()),!v.ok());});
    connect(preview,&QPushButton::clicked,this,[this]{previewSelectedAudio();});
    return page;
}

void AuthoringSuiteDock::setStatus(const QString& text,bool error) {
    if(status_){status_->setText(text);status_->setStyleSheet(error?QStringLiteral("color:#d66;"):QString{});}
}

QString AuthoringSuiteDock::currentDocumentSuffix() const {
    switch(tabs_->currentIndex()) {
        case 0:return QStringLiteral("emesh.json");case 1:return QStringLiteral("eterrain.json");case 2:return QStringLiteral("evegetation.json");
        case 3:return QStringLiteral("ematdoc.json");case 4:return QStringLiteral("eparticle.json");case 5:return QStringLiteral("ebtree.json");
        case 6:return QStringLiteral("esmartworld.json");case 7:return QStringLiteral("euqshistory.json");case 8:return QStringLiteral("edrs.json");
        case 9:return QStringLiteral("eschematyc.json");case 10:return QStringLiteral("efacerig.json");case 11:return QStringLiteral("emannequin.json");default:return QStringLiteral("eace.json");
    }
}
QString AuthoringSuiteDock::currentDocumentFilter() const { return QStringLiteral("Authoring document (*.%1);;JSON files (*.json);;All files (*)").arg(currentDocumentSuffix()); }
void AuthoringSuiteDock::openCurrentDocument(){const auto p=QFileDialog::getOpenFileName(this,QStringLiteral("Open authoring document"),{},currentDocumentFilter());if(!p.isEmpty())openDocument(p);}
void AuthoringSuiteDock::saveCurrentDocument(){const auto p=QFileDialog::getSaveFileName(this,QStringLiteral("Save authoring document"),QStringLiteral("New.%1").arg(currentDocumentSuffix()),currentDocumentFilter());if(p.isEmpty())return;QString e;if(!writeCurrentDocument(p,&e))setStatus(e,true);else setStatus(QStringLiteral("Saved %1").arg(p));}
void AuthoringSuiteDock::openDocument(const QString& path){QString e;if(!readCurrentDocument(path,&e)){setStatus(e,true);QMessageBox::warning(this,QStringLiteral("Open authoring document"),e);}else setStatus(QStringLiteral("Opened %1").arg(path));}

bool irrcry::editor::AuthoringSuiteDock::writeCurrentDocument(const QString& path,QString* error) {
    QString data;
    switch(tabs_->currentIndex()) {
        case 0:data=QString::fromStdString(designerMesh_.toJson());break;
        case 1:data=QString::fromStdString(terrain_.toJson());break;
        case 2:data=QString::fromStdString(vegetation_.toJson());break;
        case 3:data=QString::fromStdString(material_.toJson());break;
        case 4:data=QString::fromStdString(particleEffect_.toJson());break;
        case 5:data=QString::fromStdString(behaviorTree_.toJson());break;
        case 6:data=QString::fromStdString(smartObjects_.toJson());break;
        case 7:data=QString::fromStdString(uqs_.saveHistoryJson());break;
        case 8:data=QString::fromStdString(drs_.toJson());break;
        case 9:entityClass_.name=entityClassName_->text().trimmed().toStdString();data=QString::fromStdString(schematycRegistry_.serialize(entityClass_));break;
        case 10:data=QString::fromStdString(faceRig_.toJson());break;
        case 11:data=QString::fromStdString(mannequin_.toJson());break;
        default:data=QString::fromStdString(audioProject_.serialize(authoring::ace::Middleware::SDL));break;
    }
    QFile f(path);if(!f.open(QIODevice::WriteOnly|QIODevice::Truncate|QIODevice::Text)){if(error)*error=f.errorString();return false;}
    const auto bytes=data.toUtf8();if(f.write(bytes)!=bytes.size()){if(error)*error=f.errorString();return false;}return true;
}

bool AuthoringSuiteDock::readCurrentDocument(const QString& path,QString* error) {
    QFile f(path);if(!f.open(QIODevice::ReadOnly|QIODevice::Text)){if(error)*error=f.errorString();return false;}const auto bytes=f.readAll();const std::string data(bytes.constData(),std::size_t(bytes.size()));std::string e;bool ok=false;
    switch(tabs_->currentIndex()) {
        case 0:ok=authoring::designer::EditableMesh::fromJson(data,designerMesh_,&e);break;
        case 1:ok=terrain_.fromJson(data,&e);break;
        case 2:ok=vegetation_.fromJson(data,&e);break;
        case 3:ok=authoring::material::MaterialDocument::fromJson(data,material_,&e);if(ok&&materialName_)materialName_->setText(QString::fromStdString(material_.name));break;
        case 4:ok=authoring::particle::Effect::fromJson(data,particleEffect_,&e);if(ok&&particleName_)particleName_->setText(QString::fromStdString(particleEffect_.name));break;
        case 5:ok=behaviorTree_.fromJson(data,&e);break;
        case 6:ok=smartObjects_.fromJson(data,&e);break;
        case 7:ok=uqs_.loadHistoryJson(data,&e);break;
        case 8:ok=drs_.fromJson(data,&e);break;
        case 9:ok=schematycRegistry_.deserialize(data,entityClass_,&e);if(ok&&entityClassName_)entityClassName_->setText(QString::fromStdString(entityClass_.name));break;
        case 10:ok=faceRig_.fromJson(data,&e);break;
        case 11:ok=mannequin_.fromJson(data,&e);break;
        default:ok=audioProject_.deserialize(data,&e);break;
    }
    if(!ok&&error)*error=QString::fromStdString(e.empty()?"Document format is invalid for the selected authoring tab.":e);
    return ok;
}

void AuthoringSuiteDock::validateCurrentDocument(){QString problem;bool ok=true;switch(tabs_->currentIndex()){
    case 0:{const auto v=designerMesh_.validate();ok=v.valid;if(!ok&&!v.errors.empty())problem=QString::fromStdString(v.errors.front());break;}
    case 1:ok=terrain_.heightfield.width()>=2&&terrain_.heightfield.height()>=2;if(!ok)problem=QStringLiteral("Terrain requires at least a 2×2 height field.");break;
    case 2:ok=!vegetation_.asset().empty();if(!ok)problem=QStringLiteral("Vegetation layer has no mesh asset.");break;
    case 3:{const auto e=material_.validate(std::filesystem::current_path());ok=e.empty();if(!ok)problem=QString::fromStdString(e.front());break;}
    case 4:{const auto e=particleEffect_.validate();ok=e.empty();if(!ok)problem=QString::fromStdString(e.front());break;}
    case 5:{const auto e=behaviorTree_.validate();ok=e.empty();if(!ok)problem=QString::fromStdString(e.front());break;}
    case 9:{entityClass_.name=entityClassName_->text().trimmed().toStdString();const auto e=schematycRegistry_.validate(entityClass_);ok=e.ok();if(!ok)problem=QString::fromStdString(e.errors.front());break;}
    case 10:{const auto e=faceRig_.validate();ok=e.empty();if(!ok)problem=QString::fromStdString(e.front());break;}
    case 11:{const auto e=mannequin_.validate();ok=e.empty();if(!ok)problem=QString::fromStdString(e.front());break;}
    case 12:{const auto e=audioProject_.validate();ok=e.ok();if(!ok)problem=QString::fromStdString(e.errors.front());break;}
    default:break;
    }setStatus(ok?QStringLiteral("Validation passed for %1.").arg(tabs_->tabText(tabs_->currentIndex())):problem,true==!ok);
}

bool AuthoringSuiteDock::writeDesignerObj(const QString& path,QString* error) const {
    if(designerMesh_.vertices().empty()||designerMesh_.faces().empty()){if(error)*error=QStringLiteral("Generate a mesh before exporting.");return false;}
    QFile f(path);if(!f.open(QIODevice::WriteOnly|QIODevice::Text)){if(error)*error=f.errorString();return false;}QTextStream out(&f);
    for(const auto&v:designerMesh_.vertices())out<<"v "<<v.position.x<<' '<<v.position.y<<' '<<v.position.z<<'\n';
    for(const auto&face:designerMesh_.faces()){if(face.hidden||face.vertices.size()<3)continue;out<<"f";for(const auto idx:face.vertices)out<<' '<<(idx+1);out<<'\n';}
    return true;
}
void AuthoringSuiteDock::spawnDesignerMesh(){const auto p=QFileDialog::getSaveFileName(this,QStringLiteral("Export Designer mesh"),QStringLiteral("DesignerMesh.obj"),QStringLiteral("Wavefront OBJ (*.obj)"));if(p.isEmpty())return;QString e;if(!writeDesignerObj(p,&e)){setStatus(e,true);return;}if(scene_&&scene_->isAttached()){core::Transform t;const auto id=scene_->createEntity(engine::EntityKind::MeshAsset,"Designer Mesh",{},t,true,{},p.toStdString());setStatus(id.isValid()?QStringLiteral("Mesh exported and placed in the viewport."):QStringLiteral("OBJ exported; scene placement failed."),!id.isValid());}else setStatus(QStringLiteral("OBJ exported. Open the 3D viewport to place it in the scene."));}
void AuthoringSuiteDock::spawnTerrainMesh(){const auto p=QFileDialog::getSaveFileName(this,QStringLiteral("Export terrain mesh"),QStringLiteral("Terrain.obj"),QStringLiteral("Wavefront OBJ (*.obj)"));if(p.isEmpty())return;std::string e;if(!terrain_.exportObj(p.toStdString(),1.0f,&e)){setStatus(QString::fromStdString(e),true);return;}if(scene_&&scene_->isAttached()){core::Transform t;const auto id=scene_->createEntity(engine::EntityKind::MeshAsset,"Authored Terrain",{},t,true,{},p.toStdString());setStatus(id.isValid()?QStringLiteral("Terrain exported and placed in scene."):QStringLiteral("Terrain exported; scene placement failed."),!id.isValid());}else setStatus(QStringLiteral("Terrain OBJ exported."));}
void AuthoringSuiteDock::spawnVegetation(){if(!scene_||!scene_->isAttached()){setStatus(QStringLiteral("Open the viewport before placing vegetation."),true);return;}std::size_t placed=0;for(const auto&i:vegetation_.instances()){core::Transform t;t.position=i.position;t.rotationEulerDeg.y=i.yaw;t.scale={i.scale,i.scale,i.scale};if(scene_->createEntity(engine::EntityKind::MeshAsset,"Vegetation_"+std::to_string(i.id),{},t,true,{},i.asset).isValid())++placed;}setStatus(QStringLiteral("Placed %1 of %2 vegetation instances in the scene.").arg(static_cast<qulonglong>(placed)).arg(static_cast<qulonglong>(vegetation_.instances().size())),placed!=vegetation_.instances().size());}
void AuthoringSuiteDock::spawnParticleEmitter(){if(!scene_||!scene_->isAttached()){setStatus(QStringLiteral("Open the viewport before creating a runtime emitter."),true);return;}core::Transform t;const auto id=scene_->createEntity(engine::EntityKind::ParticleEmitter,particleEffect_.name,{},t,true);if(!id.isValid()){setStatus(QStringLiteral("Could not create runtime particle emitter."),true);return;}const bool configured=scene_->setParticleEmitterProfile(id,particleEffect_.emitter,particleEffect_.shapeExtents);setStatus(configured?QStringLiteral("Particle emitter created with the authored rate, lifetime, speed and bounds."):QStringLiteral("Emitter created with the engine default profile; custom profile could not be applied."),!configured);}
void AuthoringSuiteDock::previewSelectedAudio(){const auto name=audioTriggerName_->text().trimmed();const bool ok=scene_&&scene_->isAttached()&&scene_->playAudioTrigger(name.toStdString());setStatus(ok?QStringLiteral("Audio trigger sent to the active runtime audio service."):QStringLiteral("Audio trigger was not accepted by the active runtime audio service. Check the audio backend and trigger mapping."),!ok);}
void AuthoringSuiteDock::playSelectedAnimation(){if(!scene_||!selectedEntity_.isValid()){setStatus(QStringLiteral("Select an animated scene entity first."),true);return;}const bool ok=scene_->playEntityAnimation(selectedEntity_,animationClip_->text().trimmed().toStdString(),float(animationSpeed_->value()),true);setStatus(ok?QStringLiteral("Animation clip started on selected entity."):QStringLiteral("Animation clip could not be resolved for the selected entity."),!ok);}

} // namespace irrcry::editor
