#include "editor/Rev6ToolsDock.h"
#include "core/Utf8Path.h"

#include "core/Json.h"
#include "core/Logger.h"
#include "project/ProjectFile.h"
#include "runtime/RuntimeUI.h"
#include "runtime/InputSystem.h"
#include "assets_format/EAsset.h"
#include "shader_lang/ShaderCompiler.h"
#include "material/MaterialGraph.h"

#include <QComboBox>
#include <QCheckBox>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsTextItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QToolButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QInputDialog>
#include <QMenu>
#include <QGraphicsLineItem>
#include <QLineF>
#include <QGraphicsItem>
#include <QColor>
#include <QColorDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QSignalBlocker>
#include <QPen>
#include <QBrush>
#include <unordered_map>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <utility>

namespace irrcry::editor {
struct Rev6ToolsDock::ProjectData { project::Project value; };

namespace {
QString readFile(const QString& path) {
    QFile f(path); if(!f.open(QIODevice::ReadOnly|QIODevice::Text)) return {};
    return QString::fromUtf8(f.readAll());
}
bool writeFile(const QString& path,const QString& text) {
    QFile f(path); if(!f.open(QIODevice::WriteOnly|QIODevice::Truncate|QIODevice::Text)) return false;
    const auto bytes=text.toUtf8(); return f.write(bytes)==bytes.size();
}
const char* materialNodeName(material::NodeKind kind) {
    switch(kind) {
    case material::NodeKind::Scalar: return "Scalar";
    case material::NodeKind::Vector3: return "Vector3";
    case material::NodeKind::Vector4: return "Vector4";
    case material::NodeKind::Parameter: return "Parameter";
    case material::NodeKind::TextureSample2D: return "TextureSample2D";
    case material::NodeKind::Add: return "Add";
    case material::NodeKind::Subtract: return "Subtract";
    case material::NodeKind::Multiply: return "Multiply";
    case material::NodeKind::Lerp: return "Lerp";
    case material::NodeKind::Clamp: return "Clamp";
    case material::NodeKind::Dot: return "Dot";
    case material::NodeKind::Normalize: return "Normalize";
    case material::NodeKind::Fresnel: return "Fresnel";
    case material::NodeKind::Time: return "Time";
    case material::NodeKind::UV: return "UV";
    case material::NodeKind::StaticSwitchParameter: return "StaticSwitchParameter";
    case material::NodeKind::Output: return "Output";
    case material::NodeKind::Absolute: return "Absolute";
    case material::NodeKind::OneMinus: return "OneMinus";
    case material::NodeKind::Sine: return "Sine";
    case material::NodeKind::Cosine: return "Cosine";
    case material::NodeKind::Power: return "Power";
    case material::NodeKind::Minimum: return "Minimum";
    case material::NodeKind::Maximum: return "Maximum";
    case material::NodeKind::Saturate: return "Saturate";
    case material::NodeKind::SmoothStep: return "SmoothStep";
    case material::NodeKind::MultiplyAdd: return "MultiplyAdd";
    case material::NodeKind::Cross: return "Cross";
    case material::NodeKind::Length: return "Length";
    case material::NodeKind::Distance: return "Distance";
    case material::NodeKind::Reflect: return "Reflect";
    case material::NodeKind::Refract: return "Refract";
    case material::NodeKind::Step: return "Step";
    }
    return "Unknown";
}
}

Rev6ToolsDock::Rev6ToolsDock(QWidget* parent):QWidget(parent),projectData_(std::make_unique<ProjectData>()) {
    auto* layout=new QVBoxLayout(this); layout->setContentsMargins(2,2,2,2);
    tabs_=new QTabWidget(this);
    tabs_->addTab(buildShaderTab(),QStringLiteral("Shader Language"));
    tabs_->addTab(buildMaterialTab(),QStringLiteral("Material Graph"));
    tabs_->addTab(buildInputTab(),QStringLiteral("Input Actions"));
    tabs_->addTab(buildUiTab(),QStringLiteral("Runtime UI Designer"));
    tabs_->addTab(buildProjectTab(),QStringLiteral("Project / Recovery"));
    layout->addWidget(tabs_);
    projectAutosaveTimer_ = new QTimer(this);
    projectAutosaveTimer_->setInterval(120000);
    connect(projectAutosaveTimer_, &QTimer::timeout, this, [this] {
        if (projectStore_ && projectLockOwned_) saveProject(true);
    });
    projectAutosaveTimer_->start();
}
Rev6ToolsDock::~Rev6ToolsDock() {
    if (projectAutosaveTimer_ != nullptr) {
        projectAutosaveTimer_->stop();
    }
}

void Rev6ToolsDock::openShaderFile(const QString& path) {
    if (!shaderSource_ || path.isEmpty()) return;
    const QString source = readFile(path);
    if (source.isNull()) return;
    shaderSource_->setPlainText(source);
    if (shaderStatus_) shaderStatus_->setText(QStringLiteral("Loaded %1").arg(path));
    if (tabs_) tabs_->setCurrentIndex(0);
}

void Rev6ToolsDock::openMaterialFile(const QString& path) {
    if (!materialJson_ || path.isEmpty()) return;
    const QString source = readFile(path);
    if (source.isNull()) return;
    materialJson_->setPlainText(source);
    previewMaterialGraph();
    if (tabs_) tabs_->setCurrentIndex(1);
}

QWidget* Rev6ToolsDock::buildShaderTab(){
    auto* page=new QWidget; auto* root=new QVBoxLayout(page); auto* bar=new QHBoxLayout;
    shaderTarget_=new QComboBox(page);shaderTarget_->addItem("Legacy OpenGL 2.1 / GLSL 1.20","legacy_gl21");shaderTarget_->addItem("Kepler OpenGL 3.3 / GLSL 3.30","kepler_gl33");
    auto* open=new QPushButton("Open .eshader");auto* save=new QPushButton("Save .eshader");auto* compile=new QPushButton("Compile / Validate");
    bar->addWidget(shaderTarget_);bar->addWidget(open);bar->addWidget(save);bar->addWidget(compile);root->addLayout(bar);
    auto* split=new QSplitter(Qt::Vertical,page);shaderSource_=new QPlainTextEdit(split);shaderSource_->setPlaceholderText("shader_type spatial;\nvoid fragment() { ALBEDO = vec3(1.0, 0.2, 0.1); }");
    shaderSource_->setPlainText("shader_type spatial;\nrender_mode cull_back;\n\nvoid fragment() {\n    ALBEDO = vec3(0.65, 0.72, 0.9);\n    ROUGHNESS = 0.7;\n}\n");
    shaderOutput_=new QPlainTextEdit(split);shaderOutput_->setReadOnly(true);shaderOutput_->setPlaceholderText("Generated GLSL and compiler diagnostics");split->addWidget(shaderSource_);split->addWidget(shaderOutput_);split->setStretchFactor(0,3);split->setStretchFactor(1,2);root->addWidget(split);
    shaderStatus_=new QLabel("Shader compiler ready",page);root->addWidget(shaderStatus_);
    QPointer<Rev6ToolsDock> self(this);
    connect(compile,&QPushButton::clicked,this,[self]{if(self) self->compileShader();});
    connect(open,&QPushButton::clicked,this,[self]{
        if(!self)return;
        auto p=QFileDialog::getOpenFileName(self,"Open shader",{},"IrrCry Shader (*.eshader)");
        if(!self||p.isEmpty()||!self->shaderSource_)return;
        self->shaderSource_->setPlainText(readFile(p));
    });
    connect(save,&QPushButton::clicked,this,[self]{
        if(!self||!self->shaderSource_)return;
        auto p=QFileDialog::getSaveFileName(self,"Save shader",{},"IrrCry Shader (*.eshader)");
        if(!self||p.isEmpty()||!self->shaderSource_)return;
        if(!p.endsWith(".eshader"))p+=".eshader";
        if(!writeFile(p,self->shaderSource_->toPlainText())&&self){
            QMessageBox::critical(self,"Save failed","Could not save shader source.");
        }
    });
    return page;
}
QWidget* Rev6ToolsDock::buildMaterialTab(){
    auto* page=new QWidget; auto* root=new QVBoxLayout(page); auto* bar=new QHBoxLayout;
    auto* open=new QPushButton("Open .emat"); auto* save=new QPushButton("Save .emat");
    auto* addNode=new QPushButton("Add Node…"); auto* connectNodes=new QPushButton("Connect Selected…");
    auto* preview=new QPushButton("Refresh Graph View"); auto* compile=new QPushButton("Validate / Compile Cache");
    auto* target=new QComboBox(page); target->addItem("Legacy GL 2.1 / GLSL 1.20","legacy_gl21"); target->addItem("Kepler GL 3.3 / GLSL 3.30","kepler_gl33"); target->setObjectName("materialTarget");
    bar->addWidget(target); bar->addWidget(open); bar->addWidget(save); bar->addWidget(addNode); bar->addWidget(connectNodes); bar->addWidget(preview); bar->addWidget(compile); root->addLayout(bar);
    auto* split=new QSplitter(Qt::Vertical,page);
    materialJson_=new QPlainTextEdit(split);
    materialJson_->setPlainText(R"({
  "schemaVersion": 1,
  "outputNode": 3,
  "shaderType": 0,
  "blendMode": 0,
  "shadingModel": 0,
  "doubleSided": false,
  "nodes": [
    {"id": 1, "kind": "Vector3", "name": "Base Color", "value": [0.35, 0.62, 0.9]},
    {"id": 2, "kind": "Scalar", "name": "Roughness", "value": [0.72]},
    {"id": 3, "kind": "Output", "name": "Material Output"}
  ],
  "links": [
    {"from": 1, "to": 3, "input": "BaseColor"},
    {"from": 2, "to": 3, "input": "Roughness"}
  ]
})");
    materialScene_=new QGraphicsScene(split);
    materialView_=new QGraphicsView(materialScene_,split);
    materialView_->setMinimumHeight(170);
    materialView_->setDragMode(QGraphicsView::RubberBandDrag);
    materialView_->setBackgroundBrush(QColor(35,38,44));
    split->addWidget(materialJson_); split->addWidget(materialView_);
    split->setStretchFactor(0,3); split->setStretchFactor(1,2);
    root->addWidget(split);
    materialStatus_=new QLabel("Material graph schema v1",page); root->addWidget(materialStatus_);
    QPointer<Rev6ToolsDock> self(this);
    connect(open,&QPushButton::clicked,this,[self]{
        if(!self)return;
        auto p=QFileDialog::getOpenFileName(self,"Open material graph",{},"IrrCry Material (*.emat)");
        if(!self||p.isEmpty()||!self->materialJson_)return;
        self->materialJson_->setPlainText(readFile(p));
        self->previewMaterialGraph();
    });
    connect(save,&QPushButton::clicked,this,[self]{
        if(!self||!self->materialJson_||!self->materialStatus_)return;
        auto p=QFileDialog::getSaveFileName(self,"Save material graph",{},"IrrCry Material (*.emat)");
        if(!self||p.isEmpty()||!self->materialJson_||!self->materialStatus_)return;
        if(!p.endsWith(".emat"))p+=".emat";
        material::Graph g;std::string error;
        if(!material::parseGraphJson(self->materialJson_->toPlainText().toStdString(),g,&error)){
            self->materialStatus_->setText("Invalid: "+QString::fromStdString(error));return;
        }
        if(!material::saveGraphJson(core::pathFromUtf8(p.toUtf8().toStdString()),g,&error))self->materialStatus_->setText("Save failed: "+QString::fromStdString(error));
        else self->materialStatus_->setText("Saved "+p);
    });
    connect(preview,&QPushButton::clicked,this,[self]{if(self) self->previewMaterialGraph();});
    connect(compile,&QPushButton::clicked,this,[self]{if(self) self->compileMaterial();});
    connect(addNode,&QPushButton::clicked,this,[self,addNode]{
        if(!self||!self->materialJson_||!self->materialStatus_)return;
        QMenu menu(self);
        const std::pair<const char*,material::NodeKind> kinds[]={
            {"Scalar",material::NodeKind::Scalar},{"Vector 3",material::NodeKind::Vector3},
            {"Vector 4",material::NodeKind::Vector4},{"Parameter",material::NodeKind::Parameter},
            {"Texture Sample 2D",material::NodeKind::TextureSample2D},{"Add",material::NodeKind::Add},
            {"Subtract",material::NodeKind::Subtract},{"Multiply",material::NodeKind::Multiply},
            {"Lerp",material::NodeKind::Lerp},{"Clamp",material::NodeKind::Clamp},
            {"Dot",material::NodeKind::Dot},{"Normalize",material::NodeKind::Normalize},
            {"Fresnel",material::NodeKind::Fresnel},{"Time",material::NodeKind::Time},
            {"UV",material::NodeKind::UV},{"Static Switch",material::NodeKind::StaticSwitchParameter},
            {"Absolute",material::NodeKind::Absolute},{"One Minus",material::NodeKind::OneMinus},
            {"Sine",material::NodeKind::Sine},{"Cosine",material::NodeKind::Cosine},
            {"Power",material::NodeKind::Power},{"Minimum",material::NodeKind::Minimum},
            {"Maximum",material::NodeKind::Maximum},{"Saturate",material::NodeKind::Saturate},
            {"Smooth Step",material::NodeKind::SmoothStep},{"Multiply Add",material::NodeKind::MultiplyAdd},
            {"Cross Product",material::NodeKind::Cross},{"Vector Length",material::NodeKind::Length},
            {"Distance",material::NodeKind::Distance},{"Reflect",material::NodeKind::Reflect},
            {"Refract",material::NodeKind::Refract},{"Step",material::NodeKind::Step},
            {"Material Output",material::NodeKind::Output}
        };
        for(const auto& item:kinds){auto* action=menu.addAction(QString::fromLatin1(item.first));action->setData(static_cast<int>(item.second));}
        auto* chosen=menu.exec(addNode->mapToGlobal(QPoint(0,addNode->height())));
        if(!self||!chosen)return;
        material::Graph graph;std::string error;
        if(!material::parseGraphJson(self->materialJson_->toPlainText().toStdString(),graph,&error)){
            self->materialStatus_->setText("Cannot add node: "+QString::fromStdString(error));return;
        }
        std::uint32_t id=1;for(const auto& node:graph.nodes)id=std::max(id,node.id+1);
        material::Node node;node.id=id;node.kind=static_cast<material::NodeKind>(chosen->data().toInt());
        node.name=QString::fromLatin1(chosen->text().toLatin1()).toStdString();
        switch(node.kind){
            case material::NodeKind::Scalar:node.value={0.5f};break;
            case material::NodeKind::Vector3:node.value={0.8f,0.8f,0.8f};node.type.name="vec3";break;
            case material::NodeKind::Vector4:node.value={0.8f,0.8f,0.8f,1.0f};node.type.name="vec4";break;
            case material::NodeKind::Parameter:node.parameterName="NewParameter";node.type.name="float";node.value={0.0f};break;
            case material::NodeKind::TextureSample2D:node.parameterName="albedo_tex";node.type.name="sampler2D";break;
            default:node.value={0.0f};break;
        }
        if(!graph.addNode(std::move(node))){self->materialStatus_->setText("Could not add material node.");return;}
        self->materialJson_->setPlainText(QString::fromStdString(material::serializeGraphJson(graph)));
        self->previewMaterialGraph();
    });
    connect(connectNodes,&QPushButton::clicked,this,[self]{
        if(!self||!self->materialScene_||!self->materialJson_||!self->materialStatus_)return;
        const auto selected=self->materialScene_->selectedItems();
        if(selected.size()!=2){QMessageBox::information(self,"Connect Material Nodes","Select exactly two nodes: source first, target second.");return;}
        const auto from=selected.at(0)->data(0).toUInt();const auto to=selected.at(1)->data(0).toUInt();
        if(from==0||to==0||from==to)return;
        const QStringList inputs={"BaseColor","Metallic","Specular","Roughness","Emissive","Opacity","OpacityMask","AmbientOcclusion","Normal","WorldPositionOffset","a","b","c","t","value","min","max","power","base","exponent","edge","edge0","edge1","incident","normal","eta","uv","condition","true","false"};
        bool ok=false;const QString input=QInputDialog::getItem(self,"Material Connection","Target input port",inputs,0,false,&ok);
        if(!ok||input.isEmpty())return;
        material::Graph graph;std::string error;
        if(!material::parseGraphJson(self->materialJson_->toPlainText().toStdString(),graph,&error)){self->materialStatus_->setText("Cannot connect nodes: "+QString::fromStdString(error));return;}
        if(!graph.connect({from,to,input.toStdString()},&error)){self->materialStatus_->setText("Connection rejected: "+QString::fromStdString(error));return;}
        self->materialJson_->setPlainText(QString::fromStdString(material::serializeGraphJson(graph)));
        self->previewMaterialGraph();
    });
    previewMaterialGraph();
    return page;
}
void Rev6ToolsDock::previewMaterialGraph(){
    if(!materialScene_||!materialJson_||!materialStatus_)return;
    material::Graph graph;std::string error;
    if(!material::parseGraphJson(materialJson_->toPlainText().toStdString(),graph,&error)){
        materialScene_->clear();materialStatus_->setText("Graph preview unavailable: "+QString::fromStdString(error));return;
    }
    materialScene_->clear();
    std::unordered_map<std::uint32_t,QRectF> nodeRects;
    for(std::size_t i=0;i<graph.nodes.size();++i){
        const auto& node=graph.nodes[i];
        const qreal x=30.0+static_cast<qreal>(i%3)*245.0;
        const qreal y=25.0+static_cast<qreal>(i/3)*135.0;
        const QRectF rect(x,y,205.0,86.0);
        nodeRects.emplace(node.id,rect);
        auto* shape=materialScene_->addRect(rect,QPen(QColor(112,151,204),1.5),QBrush(QColor(57,65,78)));
        shape->setFlag(QGraphicsItem::ItemIsMovable,true);
        shape->setFlag(QGraphicsItem::ItemIsSelectable,true);
        shape->setData(0,static_cast<int>(node.id));
        auto* title=materialScene_->addText(QString("%1  %2\n%3")
            .arg(node.id).arg(QString::fromLatin1(materialNodeName(node.kind)))
            .arg(QString::fromStdString(node.name)));
        title->setDefaultTextColor(Qt::white);title->setParentItem(shape);title->setPos(8,7);
    }
    for(const auto& link:graph.links){
        const auto from=nodeRects.find(link.from),to=nodeRects.find(link.to);
        if(from==nodeRects.end()||to==nodeRects.end())continue;
        auto* wire=materialScene_->addLine(QLineF(from->second.right(),from->second.center().y(),to->second.left(),to->second.center().y()),QPen(QColor(166,190,220),2.0));
        wire->setZValue(-1);
        auto* label=materialScene_->addText(QString::fromStdString(link.input));
        label->setDefaultTextColor(QColor(210,215,225));label->setPos((from->second.right()+to->second.left())*0.5-24.0,from->second.center().y()-20.0);label->setZValue(0);
    }
    materialScene_->setSceneRect(materialScene_->itemsBoundingRect().adjusted(-20,-20,20,20));
    materialStatus_->setText(QString("Visual graph: %1 nodes, %2 connections — source remains editable as .emat JSON")
        .arg(graph.nodes.size()).arg(graph.links.size()));
}

void Rev6ToolsDock::compileMaterial(){
    if(!materialJson_||!materialStatus_)return;
    previewMaterialGraph();
    material::Graph graph; std::string error;
    if(!material::parseGraphJson(materialJson_->toPlainText().toStdString(),graph,&error)){materialStatus_->setText("Invalid material: "+QString::fromStdString(error));return;}
    auto* targetCombo=findChild<QComboBox*>(QStringLiteral("materialTarget"));
    const auto target=targetCombo && targetCombo->currentData().toString()=="kepler_gl33" ? shader::Target::KeplerGL33 : shader::Target::LegacyGL21;
    // The material editor uses its own target selector stored in the visible selector when available.
    material::Compiler compiler; const auto compiled=compiler.compile(graph,target);
    if(!compiled.shader.success){materialStatus_->setText("Compile failed: "+QString::fromStdString(compiled.diagnostics.empty()?"unknown shader error":compiled.diagnostics.front()));return;}
    QPointer<Rev6ToolsDock> self(this);
    auto out=QFileDialog::getSaveFileName(this,"Write compiled material cache",{},"EAsset Shader Cache (*.easset)");
    if(!self||out.isEmpty()||!self->materialStatus_)return;
    if(!out.endsWith(".easset"))out+=".easset";
    if(!compiler.compileToCache(graph,target,core::pathFromUtf8(out.toUtf8().toStdString()),nullptr,&error)){self->materialStatus_->setText("Cache write failed: "+QString::fromStdString(error));return;}
    self->materialStatus_->setText(QString("Compiled %1 parameters — cache written: %2").arg(compiled.parameters.size()).arg(out));
}

void Rev6ToolsDock::compileShader(){
    if(!shaderTarget_||!shaderSource_||!shaderStatus_||!shaderOutput_)return;
    const auto target=shaderTarget_->currentData().toString()=="legacy_gl21"?shader::Target::LegacyGL21:shader::Target::KeplerGL33;
    const auto text=shaderSource_->toPlainText().toStdString();const auto result=shader::compile(text,target);
    if(!result.success){shaderStatus_->setText(QString("Error at %1:%2 — %3").arg(result.diagnostic.line).arg(result.diagnostic.column).arg(QString::fromStdString(result.diagnostic.message)));shaderOutput_->setPlainText(QString::fromStdString(result.diagnostic.message));return;}
    shaderStatus_->setText(QString("Compiled: %1 uniforms, vertex + fragment stages").arg(result.uniforms.size()));
    shaderOutput_->setPlainText(QStringLiteral("// Vertex GLSL\n")+QString::fromStdString(result.vertexSource)+QStringLiteral("\n// Fragment GLSL\n")+QString::fromStdString(result.fragmentSource));
}

QWidget* Rev6ToolsDock::buildInputTab(){
    auto* page=new QWidget;auto* root=new QVBoxLayout(page);auto* bar=new QHBoxLayout;auto* validate=new QPushButton("Validate JSON");auto* open=new QPushButton("Open Input Map");auto* save=new QPushButton("Save Input Map");bar->addWidget(validate);bar->addWidget(open);bar->addWidget(save);root->addLayout(bar);
    inputJson_=new QPlainTextEdit(page);inputJson_->setPlainText(R"({
  "schemaVersion": 1,
  "activeMap": "Gameplay",
  "maps": [{
    "name": "Gameplay",
    "actions": [
      {"name": "Move", "type": 1, "pressPoint": 0.1, "enabled": true},
      {"name": "Jump", "type": 0, "pressPoint": 0.5, "enabled": true}
    ],
    "bindings": [
      {"action":"Move","device":0,"code":87,"composite":1,"part":"up","scale":1.0},
      {"action":"Move","device":0,"code":83,"composite":1,"part":"down","scale":1.0},
      {"action":"Move","device":0,"code":65,"composite":1,"part":"left","scale":1.0},
      {"action":"Move","device":0,"code":68,"composite":1,"part":"right","scale":1.0},
      {"action":"Jump","device":0,"code":32,"interaction":0}
    ]
  }]
})");root->addWidget(inputJson_);inputStatus_=new QLabel("Schema v1 action maps",page);root->addWidget(inputStatus_);
    QPointer<Rev6ToolsDock> self(this);
    connect(validate,&QPushButton::clicked,this,[self]{if(self) self->validateInputMap();});
    connect(open,&QPushButton::clicked,this,[self]{
        if(!self)return;
        auto p=QFileDialog::getOpenFileName(self,"Open input map",{},"Input Actions (*.inputmap.json *.json)");
        if(!self||p.isEmpty()||!self->inputJson_)return;
        self->inputJson_->setPlainText(readFile(p));
    });
    connect(save,&QPushButton::clicked,this,[self]{
        if(!self||!self->inputStatus_||!self->inputJson_)return;
        self->validateInputMap();
        if(!self->inputStatus_->text().startsWith("Valid"))return;
        auto p=QFileDialog::getSaveFileName(self,"Save input map",{},"Input Actions (*.inputmap.json)");
        if(!self||p.isEmpty()||!self->inputJson_)return;
        if(!writeFile(p,self->inputJson_->toPlainText())&&self)QMessageBox::critical(self,"Save failed","Could not save input map.");
    });
    return page;
}
void Rev6ToolsDock::validateInputMap(){if(!inputJson_||!inputStatus_)return;try{runtime::InputSystem sys;std::string error;if(!sys.deserializeActionMapsJson(inputJson_->toPlainText().toStdString(),&error)){inputStatus_->setText("Invalid: "+QString::fromStdString(error));return;}inputStatus_->setText(QString("Valid — %1 action maps loaded").arg(sys.actionMaps().size()));}catch(const std::exception&e){inputStatus_->setText("Invalid: "+QString::fromUtf8(e.what()));}}

QWidget* Rev6ToolsDock::buildUiTab(){
    auto* page=new QWidget;auto* root=new QVBoxLayout(page);auto* bar=new QHBoxLayout;
    auto* typeChoice=new QComboBox(page);
    const std::pair<const char*,runtime::WidgetType> widgetTypes[]={
        {"Panel",runtime::WidgetType::Panel},{"Image / 9-Slice",runtime::WidgetType::Image},
        {"Text",runtime::WidgetType::Text},{"Button",runtime::WidgetType::Button},
        {"Toggle",runtime::WidgetType::Toggle},{"Slider",runtime::WidgetType::Slider},
        {"Progress Bar",runtime::WidgetType::ProgressBar},{"Input Field",runtime::WidgetType::InputField},
        {"Dropdown",runtime::WidgetType::Dropdown},{"Scroll View",runtime::WidgetType::ScrollView},
        {"Vertical Box",runtime::WidgetType::VerticalBox},{"Horizontal Box",runtime::WidgetType::HorizontalBox},
        {"Grid Layout",runtime::WidgetType::GridLayout},{"Overlay",runtime::WidgetType::Overlay}
    };
    for(const auto& item:widgetTypes)typeChoice->addItem(QString::fromLatin1(item.first),static_cast<int>(item.second));
    auto* addWidget=new QPushButton("Add Widget");auto* theme=new QPushButton("Theme…");auto* exportButton=new QPushButton("Export .uilayout");
    bar->addWidget(typeChoice,1);bar->addWidget(addWidget);bar->addStretch();bar->addWidget(theme);bar->addWidget(exportButton);root->addLayout(bar);
    uiScene_=new QGraphicsScene(0,0,800,500,page);uiView_=new QGraphicsView(uiScene_,page);uiView_->setMinimumSize(450,260);uiView_->setBackgroundBrush(QColor(35,38,44));root->addWidget(uiView_);
    auto* inspector=new QWidget(page);auto* form=new QFormLayout(inspector);
    auto makeSpin=[&](double value){auto* spin=new QDoubleSpinBox(inspector);spin->setRange(-10000.0,10000.0);spin->setDecimals(1);spin->setSingleStep(1.0);spin->setValue(value);return spin;};
    uiX_=makeSpin(0);uiY_=makeSpin(0);uiW_=makeSpin(130);uiH_=makeSpin(56);uiW_->setRange(1,10000);uiH_->setRange(1,10000);uiText_=new QLineEdit(inspector);uiNineSlice_=new QCheckBox("Enable 9-Slice",inspector);
    form->addRow("X",uiX_);form->addRow("Y",uiY_);form->addRow("Width",uiW_);form->addRow("Height",uiH_);form->addRow("Text",uiText_);form->addRow("9-Slice",uiNineSlice_);root->addWidget(inspector);
    uiStatus_=new QLabel("Retained-mode layout canvas — select, move or edit a widget",page);root->addWidget(uiStatus_);
    QPointer<Rev6ToolsDock> self(this);
    QPointer<QComboBox> typeChoicePtr(typeChoice);
    connect(addWidget,&QPushButton::clicked,this,[self,typeChoicePtr]{
        if(!self||!typeChoicePtr)return;
        const QVariant v=typeChoicePtr->currentData();
        if(!v.isValid())return;
        self->addUiElement(v.toInt(),typeChoicePtr->currentText());
    });
    connect(theme,&QPushButton::clicked,this,[self]{
        if(!self)return;
        auto choose=[self](const QString&name,core::ColorRGBA&target)->bool{
            if(!self)return false;
            const QColor current(target.r,target.g,target.b,target.a);
            const QColor selected=QColorDialog::getColor(current,self,name,QColorDialog::ShowAlphaChannel);
            if(!self)return false;
            if(selected.isValid()){target={selected.red(),selected.green(),selected.blue(),selected.alpha()};}
            return true;
        };
        if(!choose("Panel color",self->uiTheme_.panel))return;
        if(!choose("Text color",self->uiTheme_.text))return;
        if(!choose("Accent color",self->uiTheme_.accent))return;
        if(!choose("Disabled color",self->uiTheme_.disabled))return;
        bool ok=false;const double font=QInputDialog::getDouble(self,"Runtime UI Theme","Font size",self->uiTheme_.fontSize,6.0,96.0,1,&ok);
        if(!self)return;
        if(ok)self->uiTheme_.fontSize=static_cast<float>(font);
        const double spacing=QInputDialog::getDouble(self,"Runtime UI Theme","Layout spacing",self->uiTheme_.spacing,0.0,64.0,1,&ok);
        if(!self)return;
        if(ok)self->uiTheme_.spacing=static_cast<float>(spacing);
        if(self->uiStatus_)self->uiStatus_->setText("Theme updated — included in the exported layout asset");
    });
    connect(exportButton,&QPushButton::clicked,this,[self]{if(self) self->exportUiLayout();});
    connect(uiScene_,&QGraphicsScene::selectionChanged,this,[self]{if(self) self->updateUiInspector();});
    connect(uiScene_,&QGraphicsScene::changed,this,[self](const QList<QRectF>&){if(self) self->updateUiInspector();});
    for(auto*spin:{uiX_,uiY_,uiW_,uiH_})connect(spin,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[self](double){if(self) self->applyUiInspector();});
    connect(uiText_,&QLineEdit::editingFinished,this,[self]{if(self) self->applyUiInspector();});
    connect(uiNineSlice_,&QCheckBox::toggled,this,[self](bool){if(self) self->applyUiInspector();});
    updateUiInspector();
    return page;
}

void Rev6ToolsDock::addUiElement(int type,const QString&label){
    if(!uiScene_)return;
    const int count=static_cast<int>(uiScene_->items().size());
    const qreal x=30+(count%5)*145,y=30+(count/5)*85;
    qreal width=130,height=56;
    const auto widgetType=static_cast<runtime::WidgetType>(type);
    switch(widgetType){
    case runtime::WidgetType::Text: width=120;height=28;break;
    case runtime::WidgetType::Slider: width=180;height=24;break;
    case runtime::WidgetType::ProgressBar: width=180;height=18;break;
    case runtime::WidgetType::InputField:case runtime::WidgetType::Dropdown: width=180;height=36;break;
    case runtime::WidgetType::ScrollView:case runtime::WidgetType::VerticalBox:case runtime::WidgetType::HorizontalBox:case runtime::WidgetType::GridLayout:case runtime::WidgetType::Overlay: width=200;height=120;break;
    default: break;
    }
    QRectF r(x,y,width,height);
    QColor fill(uiTheme_.panel.r,uiTheme_.panel.g,uiTheme_.panel.b,uiTheme_.panel.a);
    if(type==static_cast<int>(runtime::WidgetType::Button))fill=QColor(uiTheme_.accent.r,uiTheme_.accent.g,uiTheme_.accent.b,uiTheme_.accent.a);
    auto* rect=uiScene_->addRect(r,QPen(QColor(105,145,205),1.5),QBrush(fill));
    rect->setFlag(QGraphicsItem::ItemIsMovable,true);rect->setFlag(QGraphicsItem::ItemIsSelectable,true);
    const bool nineSlice=widgetType==runtime::WidgetType::Panel||widgetType==runtime::WidgetType::Image;
    rect->setData(0,type);rect->setData(1,label);rect->setData(2,label+QString::number(count+1));rect->setData(4,nineSlice);
    auto* textItem=uiScene_->addText(label+QString::number(count+1));
    textItem->setDefaultTextColor(QColor(uiTheme_.text.r,uiTheme_.text.g,uiTheme_.text.b,uiTheme_.text.a));
    textItem->setParentItem(rect);textItem->setPos(7,6);
    rect->setZValue(1);rect->setSelected(true);
    if(uiStatus_)uiStatus_->setText(QString("Added %1 — edit bounds, text and 9-slice settings in the inspector").arg(label));
    updateUiInspector();
}
void Rev6ToolsDock::updateUiInspector(){
    if(!uiScene_||!uiX_||!uiY_||!uiW_||!uiH_||!uiText_||!uiNineSlice_)return;
    QGraphicsRectItem* selected=nullptr;
    for(auto* item:uiScene_->selectedItems()){
        if(!item)continue;
        if((selected=dynamic_cast<QGraphicsRectItem*>(item)))break;
    }
    const bool enabled=selected!=nullptr;
    for(auto*widget:{static_cast<QWidget*>(uiX_),static_cast<QWidget*>(uiY_),static_cast<QWidget*>(uiW_),static_cast<QWidget*>(uiH_),static_cast<QWidget*>(uiText_),static_cast<QWidget*>(uiNineSlice_)})if(widget)widget->setEnabled(enabled);
    if(!selected)return;
    uiInspectorUpdating_=true;
    const QSignalBlocker bx(uiX_),by(uiY_),bw(uiW_),bh(uiH_),bt(uiText_),bn(uiNineSlice_);
    uiX_->setValue(selected->pos().x());uiY_->setValue(selected->pos().y());
    uiW_->setValue(selected->rect().width());uiH_->setValue(selected->rect().height());
    uiText_->setText(selected->data(1).toString());uiNineSlice_->setChecked(selected->data(4).toBool());
    uiInspectorUpdating_=false;
}
void Rev6ToolsDock::applyUiInspector(){
    if(uiInspectorUpdating_||!uiScene_||!uiX_||!uiY_||!uiW_||!uiH_||!uiText_||!uiNineSlice_)return;
    for(auto*item:uiScene_->selectedItems()){
        if(!item)continue;
        auto*rect=dynamic_cast<QGraphicsRectItem*>(item);if(!rect)continue;
        rect->setPos(uiX_->value(),uiY_->value());
        QRectF bounds=rect->rect();bounds.setWidth(std::max(1.0,uiW_->value()));bounds.setHeight(std::max(1.0,uiH_->value()));rect->setRect(bounds);
        rect->setData(1,uiText_->text());rect->setData(4,uiNineSlice_->isChecked());
        for(auto*child:rect->childItems())if(child){if(auto*label=dynamic_cast<QGraphicsTextItem*>(child))label->setPlainText(uiText_->text());}
    }
}

void Rev6ToolsDock::exportUiLayout(){
    if(!uiScene_||!uiStatus_)return;
    runtime::RuntimeUI ui;ui.setViewport(800,500);ui.setTheme(uiTheme_);runtime::RuntimeWidget canvas;canvas.id=1;canvas.type=runtime::WidgetType::Canvas;canvas.name="Canvas";if(!ui.addWidget(canvas)){uiStatus_->setText("Cannot create canvas root");return;}
    auto items=uiScene_->items(Qt::AscendingOrder);runtime::WidgetId next=2;for(auto*item:items){if(!item)continue;auto*rect=dynamic_cast<QGraphicsRectItem*>(item);if(!rect)continue;runtime::RuntimeWidget w;w.id=next++;w.parent=1;const int type=rect->data(0).toInt();w.type=static_cast<runtime::WidgetType>(std::clamp(type,0,static_cast<int>(runtime::WidgetType::Overlay)));w.name=rect->data(2).toString().toStdString();w.text=rect->data(1).toString().toStdString();const auto b=rect->rect();const auto pos=rect->pos();w.bounds={static_cast<float>(pos.x()+b.x()),static_cast<float>(pos.y()+b.y()),static_cast<float>(b.width()),static_cast<float>(b.height())};w.preferredSize={w.bounds.w,w.bounds.h};w.focusable=w.type==runtime::WidgetType::Button||w.type==runtime::WidgetType::Toggle||w.type==runtime::WidgetType::Slider||w.type==runtime::WidgetType::InputField||w.type==runtime::WidgetType::Dropdown;w.nineSlice=rect->data(4).toBool();w.slice={8.0f,8.0f,8.0f,8.0f};w.color=w.type==runtime::WidgetType::Button?uiTheme_.accent:uiTheme_.panel;w.minValue=0.0f;w.maxValue=1.0f;w.value=0.0f;ui.addWidget(std::move(w));}
    QPointer<Rev6ToolsDock> self(this);
    auto p=QFileDialog::getSaveFileName(this,"Export runtime UI layout",{},"IrrCry UI Layout (*.uilayout.json)");
    if(!self||p.isEmpty()||!self->uiStatus_)return;
    if(!writeFile(p,QString::fromStdString(ui.serializeLayout()))){self->uiStatus_->setText("Failed to export UI layout");return;}
    self->uiStatus_->setText(QString("Exported %1 widgets").arg(ui.widgetCount()-1));
}

QWidget* Rev6ToolsDock::buildProjectTab(){auto* page=new QWidget;auto* root=new QVBoxLayout(page);auto* row=new QHBoxLayout;auto* browse=new QPushButton("Open .eproj");auto* create=new QPushButton("New .eproj");row->addWidget(browse);row->addWidget(create);root->addLayout(row);projectStatus_=new QLabel("No project open",page);projectStatus_->setWordWrap(true);root->addWidget(projectStatus_);auto* actions=new QHBoxLayout;auto* save=new QPushButton("Save");auto* autosave=new QPushButton("Autosave");auto* recover=new QPushButton("Recover latest");actions->addWidget(save);actions->addWidget(autosave);actions->addWidget(recover);root->addLayout(actions);root->addStretch();
    QPointer<Rev6ToolsDock> self(this);
    connect(browse,&QPushButton::clicked,this,[self]{if(!self)return;auto p=QFileDialog::getOpenFileName(self,"Open IrrCry project",{},"IrrCry Project (*.eproj)");if(self&&!p.isEmpty())self->openProject(p);});
    connect(create,&QPushButton::clicked,this,[self]{
        if(!self||!self->projectData_||!self->projectStatus_)return;
        auto p=QFileDialog::getSaveFileName(self,"Create IrrCry project",{},"IrrCry Project (*.eproj)");
        if(!self||p.isEmpty()||!self->projectData_||!self->projectStatus_)return;
        if(!p.endsWith(".eproj"))p+=".eproj";
        const auto projectRoot=QFileInfo(p).absoluteDir();
        if(!projectRoot.mkpath("Scenes")){if(self)QMessageBox::critical(self,"Create project failed","Could not create the Scenes directory.");return;}
        const auto scenePath=projectRoot.filePath("Scenes/Main.scene");
        if(!writeFile(scenePath,QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<CryLevel version=\"1\">\n  <Layers></Layers>\n  <Entities></Entities>\n</CryLevel>\n"))){if(self)QMessageBox::critical(self,"Create project failed","Could not write Scenes/Main.scene.");return;}
        project::Project x;x.projectId=assetfmt::Guid("irrcry-project:"+p.toUtf8().toStdString());x.name=QFileInfo(p).completeBaseName().toUtf8().toStdString();x.startScene="Scenes/Main.scene";x.assets.push_back({assetfmt::Guid("asset:Scenes/Main.scene"),x.startScene,assetfmt::AssetType::Scene});self->projectData_->value=std::move(x);self->projectPath_=core::pathFromUtf8(p.toUtf8().toStdString());self->projectStore_=std::make_unique<project::ProjectStore>(self->projectPath_);std::string lockError;self->projectLockOwned_=self->projectStore_->acquireLock(&lockError);if(!self->projectLockOwned_){self->projectStatus_->setText("Cannot create project: "+QString::fromStdString(lockError));self->projectStore_.reset();emit self->projectOpened(QString());return;}self->saveProject(false);
        // A brand-new project must not inherit stale journal deltas of an older project
        // that lived at the same path; start from a clean, compacted journal.
        if(self->projectStore_){project::journal::Snapshot clean;std::string journalError;(void)self->projectStore_->compactDeltas(clean,&journalError);}
        emit self->projectOpened(p);
    });
    connect(save,&QPushButton::clicked,this,[self]{if(self) self->saveProject(false);});
    connect(autosave,&QPushButton::clicked,this,[self]{if(self) self->saveProject(true);});
    connect(recover,&QPushButton::clicked,this,[self]{if(self) self->recoverProject();});
    return page;
}
bool Rev6ToolsDock::openProject(const QString& path) {
    if (path.isEmpty() || !projectData_ || !projectStatus_) return false;
    const auto requested = std::filesystem::absolute(core::pathFromUtf8(path.toUtf8().toStdString())).lexically_normal();
    const bool alreadyOwned = projectStore_ && projectLockOwned_ &&
        projectPath_.lexically_normal() == requested;
    if (!alreadyOwned) {
        projectStore_.reset(); // Releases a previous session lock.
        projectLockOwned_ = false;
    }
    auto store = alreadyOwned ? std::move(projectStore_) :
        std::make_unique<project::ProjectStore>(requested);
    std::string lockError;
    const bool locked = alreadyOwned || store->acquireLock(&lockError);

    project::Project loaded;
    std::string openError;
    bool loadedOk = store->open(loaded, &openError);
    if (!loadedOk) {
        QPointer<Rev6ToolsDock> self(this);
        const auto answer = QMessageBox::question(
            this, QStringLiteral("Project recovery"),
            QStringLiteral("The project file could not be loaded (%1).\n\nTry the latest valid autosave?")
                .arg(QString::fromStdString(openError)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (!self) return false;
        if (answer == QMessageBox::Yes) {
            std::string recoveredFrom, recoveryError;
            loadedOk = store->recover(loaded, &recoveredFrom, &recoveryError);
            if (!loadedOk && self) {
                QMessageBox::critical(self, QStringLiteral("Project recovery failed"),
                    QString::fromStdString(recoveryError));
                if (!self) return false;
            }
        }
    }
    if (!loadedOk) {
        if (!alreadyOwned) store.reset(); // Releases any newly acquired lock.
        return false;
    }

    projectPath_ = requested;
    projectStore_ = std::move(store);
    projectLockOwned_ = locked;
    lastAutosavePath_ = projectStore_->latestAutosavePath().value_or(std::filesystem::path{});
    projectData_->value = std::move(loaded);
    if (projectStatus_) {
        projectStatus_->setText(QStringLiteral("%1 — %2\nStart scene: %3\nLock: %4\nAutosave: every 120 seconds (5 rolling snapshots)")
            .arg(QString::fromStdString(projectData_->value.name))
            .arg(QString::fromStdString(projectData_->value.version))
            .arg(QString::fromStdString(projectData_->value.startScene))
            .arg(locked ? QStringLiteral("owned") : QStringLiteral("read-only / locked (%1)").arg(QString::fromStdString(lockError))));
    }
    emit projectOpened(QString::fromUtf8(core::pathToUtf8(requested)));
    return true;
}
bool Rev6ToolsDock::registerAssetFile(const QString& absolutePath, const QString& assetTag) {
    if (!projectStore_ || !projectData_ || !projectLockOwned_ || absolutePath.isEmpty()) return false;
    const auto projectRoot = std::filesystem::path(projectPath_).parent_path();
    std::error_code ec;
    const auto absolute = std::filesystem::absolute(core::pathFromUtf8(absolutePath.toUtf8().toStdString()), ec).lexically_normal();
    if (ec) return false;
    const auto relative = std::filesystem::relative(absolute, projectRoot, ec);
    if (ec || relative.empty() || core::genericPathToUtf8(relative).starts_with("..")) return false;
    const std::string relativePath = core::genericPathToUtf8(relative);
    if (std::any_of(projectData_->value.assets.begin(), projectData_->value.assets.end(),
        [&](const project::ProjectAsset& asset) { return asset.path == relativePath; })) return true;

    assetfmt::AssetType type = assetfmt::AssetType::RawFile;
    if (assetTag == "Mesh") type = assetfmt::AssetType::Mesh;
    else if (assetTag == "Texture") type = assetfmt::AssetType::Texture;
    else if (assetTag == "Material") type = assetfmt::AssetType::Material;
    else if (assetTag == "Material Instance") type = assetfmt::AssetType::MaterialInstance;
    else if (assetTag == "Shader") type = assetfmt::AssetType::Shader;
    else if (assetTag == "Audio") type = assetfmt::AssetType::Audio;
    else if (assetTag == "Level") type = assetfmt::AssetType::Scene;
    else if (assetTag == "Graph") type = assetfmt::AssetType::Graph;
    else if (assetTag == "Input Map") type = assetfmt::AssetType::InputActions;
    else if (assetTag == "Runtime UI") type = assetfmt::AssetType::UILayout;
    else if (assetTag == "Font") type = assetfmt::AssetType::Font;
    else if (assetTag == "Prefab Asset") type = assetfmt::AssetType::Prefab;
    else if (assetTag == "Sprite Frames") type = assetfmt::AssetType::Animation;

    projectData_->value.assets.push_back({assetfmt::Guid("asset:" + relativePath), relativePath, type});
    std::string saveError;
    if (!projectStore_->save(projectData_->value, &saveError)) {
        core::Logger::instance().warn("Asset created but project manifest could not be saved: " + saveError);
        return false;
    }
    if (projectStatus_) projectStatus_->setText(QStringLiteral("Registered asset: %1").arg(QString::fromStdString(relativePath)));
    return true;
}

void Rev6ToolsDock::saveProject(bool autosave) {
    if (!projectStatus_) return;
    if (!projectStore_ || !projectData_) { projectStatus_->setText("Open or create a .eproj first"); return; }
    if (!projectLockOwned_) { projectStatus_->setText("Save blocked: project is locked by another editor instance (read-only mode)"); return; }
    std::string error;
    const bool ok = autosave ? projectStore_->autosave(projectData_->value, &error)
                             : projectStore_->save(projectData_->value, &error);
    if (ok && autosave) lastAutosavePath_ = projectStore_->latestAutosavePath().value_or(std::filesystem::path{});
    projectStatus_->setText(ok ? (autosave ? "Autosave snapshot written" : "Project saved atomically")
                               : ("Save failed: " + QString::fromStdString(error)));
}
void Rev6ToolsDock::recoverProject(){if(!projectStatus_)return;if(!projectStore_||!projectData_){projectStatus_->setText("No project open");return;}project::Project recovered;std::string from,error;if(!projectStore_->recover(recovered,&from,&error)){projectStatus_->setText("Recovery failed: "+QString::fromStdString(error));return;}projectData_->value=std::move(recovered);projectStatus_->setText("Recovered snapshot: "+QString::fromStdString(from));}

} // namespace irrcry::editor
