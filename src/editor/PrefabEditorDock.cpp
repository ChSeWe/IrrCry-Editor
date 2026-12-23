#include "editor/PrefabEditorDock.h"
#include "core/Utf8Path.h"
#include "core/Json.h"
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <filesystem>
#include <algorithm>
#include <stdexcept>
#include <QStringList>
namespace irrcry::editor {
PrefabEditorDock::PrefabEditorDock(QWidget* parent):QWidget(parent){auto*root=new QVBoxLayout(this);auto*fileRow=new QHBoxLayout;path_=new QLineEdit(this);path_->setObjectName(QStringLiteral("prefab.asset"));auto*browseButton=new QPushButton(QStringLiteral("Browse…"),this);auto*loadButton=new QPushButton(QStringLiteral("Load"),this);auto*saveButton=new QPushButton(QStringLiteral("Save"),this);auto*instantiateButton=new QPushButton(QStringLiteral("Instantiate"),this);fileRow->addWidget(path_,1);fileRow->addWidget(browseButton);fileRow->addWidget(loadButton);fileRow->addWidget(saveButton);fileRow->addWidget(instantiateButton);root->addLayout(fileRow);connect(browseButton,&QPushButton::clicked,this,&PrefabEditorDock::browse);connect(loadButton,&QPushButton::clicked,this,&PrefabEditorDock::loadAsset);connect(saveButton,&QPushButton::clicked,this,&PrefabEditorDock::saveAsset);connect(instantiateButton,&QPushButton::clicked,this,[this]{if(!path_->text().trimmed().isEmpty())emit instantiateRequested(path_->text());});
 auto*form=new QFormLayout;guid_=new QLineEdit(this);name_=new QLineEdit(this);baseGuid_=new QLineEdit(this);form->addRow(QStringLiteral("Prefab GUID"),guid_);form->addRow(QStringLiteral("Name"),name_);form->addRow(QStringLiteral("Base prefab GUID (variant)"),baseGuid_);root->addLayout(form);
 tree_=new QTreeWidget(this);tree_->setObjectName(QStringLiteral("prefab.hierarchy"));tree_->setHeaderLabels({QStringLiteral("Resolved prefab hierarchy"),QStringLiteral("Parent / components")});root->addWidget(tree_,1);
 auto*nodeBox=new QFormLayout;nodeId_=new QLineEdit(this);nodeId_->setObjectName(QStringLiteral("prefab.node"));nodeId_->setPlaceholderText(QStringLiteral("new-node-id"));auto*addNodeButton=new QPushButton(QStringLiteral("Add node"),this);nodeBox->addRow(QStringLiteral("Node local ID"),nodeId_);nodeBox->addRow(addNodeButton);root->addLayout(nodeBox);connect(addNodeButton,&QPushButton::clicked,this,&PrefabEditorDock::addNode);
 auto*overrideBox=new QFormLayout;nodeId_->setToolTip(QStringLiteral("Local node id used by node creation and property overrides"));component_=new QLineEdit(QStringLiteral("IrrCry.Entity"),this);component_->setObjectName(QStringLiteral("prefab.override"));property_=new QLineEdit(QStringLiteral("name"),this);value_=new QLineEdit(QStringLiteral("\"New Entity\""),this);auto*overrideButton=new QPushButton(QStringLiteral("Add property override"),this);overrideBox->addRow(QStringLiteral("Component"),component_);overrideBox->addRow(QStringLiteral("Property"),property_);overrideBox->addRow(QStringLiteral("JSON value"),value_);overrideBox->addRow(overrideButton);root->addLayout(overrideBox);connect(overrideButton,&QPushButton::clicked,this,&PrefabEditorDock::addOverride);
 auto*nestedBox=new QFormLayout;nestedId_=new QLineEdit(QStringLiteral("Nested01"),this);nestedId_->setObjectName(QStringLiteral("prefab.nested"));nestedGuid_=new QLineEdit(this);mountNode_=new QLineEdit(this);auto*nestedButton=new QPushButton(QStringLiteral("Add nested prefab instance"),this);nestedBox->addRow(QStringLiteral("Instance ID"),nestedId_);nestedBox->addRow(QStringLiteral("Referenced GUID"),nestedGuid_);nestedBox->addRow(QStringLiteral("Mount node ID"),mountNode_);nestedBox->addRow(nestedButton);root->addLayout(nestedBox);connect(nestedButton,&QPushButton::clicked,this,&PrefabEditorDock::addNestedPrefab);
 auto*validateButton=new QPushButton(QStringLiteral("Validate prefab / inheritance"),this);validateButton->setObjectName(QStringLiteral("prefab.validate"));root->addWidget(validateButton);connect(validateButton,&QPushButton::clicked,this,&PrefabEditorDock::validatePrefab);log_=new QPlainTextEdit(this);log_->setReadOnly(true);log_->setMaximumBlockCount(300);root->addWidget(log_);
}
bool PrefabEditorDock::focusTool(const QString& toolId) {
    if (toolId.isEmpty()) return false;
    if (auto* target = findChild<QWidget*>(toolId)) {
        target->setFocusPolicy(Qt::StrongFocus);
        target->setFocus(Qt::OtherFocusReason);
        return true;
    }
    return false;
}
void PrefabEditorDock::browse(){
    QPointer<PrefabEditorDock> self(this);
    const auto file=QFileDialog::getOpenFileName(this,QStringLiteral("Open Prefab Asset"),QString(),QStringLiteral("IrrCry Prefab (*.eprefab);;All Files (*.*)"));
    if(self&&!file.isEmpty()&&self->path_)self->path_->setText(file);
}
void PrefabEditorDock::loadRegistryDirectory(){
    registry_=prefab::PrefabRegistry{};
    if(!path_||path_->text().trimmed().isEmpty())return;
    const std::filesystem::path target(core::pathFromUtf8(path_->text().toUtf8().toStdString()));
    const auto dir=target.parent_path();
    if(dir.empty())return;
    std::vector<prefab::PrefabDefinition> defs;std::error_code ec;
    for(const auto&e:std::filesystem::directory_iterator(dir,ec)){if(ec)break;if(!e.is_regular_file()||e.path().extension()!=".eprefab")continue;prefab::PrefabDefinition d;prefab::Diagnostic diag;if(prefab::load(e.path(),d,&diag))defs.push_back(std::move(d));}
    // Register simple bases first; repeat until no additional definitions can be resolved.
    for(std::size_t pass=0;pass<defs.size();++pass){bool progress=false;for(auto it=defs.begin();it!=defs.end();){prefab::Diagnostic d;if(registry_.registerPrefab(*it,&d)){it=defs.erase(it);progress=true;}else ++it;}if(!progress)break;}
}
void PrefabEditorDock::openAsset(const QString& path){if(path.isEmpty()||!path_)return;path_->setText(path);loadAsset();}
void PrefabEditorDock::loadAsset(){
    if(!path_||!guid_||!name_||!baseGuid_||!log_)return;
    const QString trimmed=path_->text().trimmed();
    if(trimmed.isEmpty()){log_->appendPlainText(QStringLiteral("Prefab path is empty"));return;}
    prefab::Diagnostic d;if(!prefab::load(core::pathFromUtf8(trimmed.toUtf8().toStdString()),definition_,&d)){log_->appendPlainText(QStringLiteral("Load failed: ")+QString::fromStdString(d.message));return;}loadRegistryDirectory();if(!registry_.find(definition_.guid)){if(!registry_.registerPrefab(definition_,&d))log_->appendPlainText(QStringLiteral("Registry: ")+QString::fromStdString(d.message));}guid_->setText(QString::fromStdString(definition_.guid));name_->setText(QString::fromStdString(definition_.name));baseGuid_->setText(QString::fromStdString(definition_.basePrefabGuid));refreshTree();log_->appendPlainText(QStringLiteral("Loaded ")+QString::fromStdString(definition_.name));
}
void PrefabEditorDock::saveAsset(){
    if(!path_||!guid_||!name_||!baseGuid_||!log_)return;
    const QString trimmed=path_->text().trimmed();
    if(trimmed.isEmpty()){log_->appendPlainText(QStringLiteral("Prefab path is empty"));return;}
    definition_.guid=guid_->text().toStdString();definition_.name=name_->text().toStdString();definition_.basePrefabGuid=baseGuid_->text().toStdString();prefab::Diagnostic d;if(!prefab::saveAtomic(core::pathFromUtf8(trimmed.toUtf8().toStdString()),definition_,&d)){log_->appendPlainText(QStringLiteral("Save failed: ")+QString::fromStdString(d.message));return;}loadRegistryDirectory();(void)registry_.registerPrefab(definition_,&d);log_->appendPlainText(QStringLiteral("Saved prefab asset"));refreshTree();
}
void PrefabEditorDock::addNode(){
    if(!nodeId_||!log_)return;
    const auto id=nodeId_->text().trimmed().toStdString();if(id.empty()){log_->appendPlainText(QStringLiteral("Node ID cannot be empty"));return;}if(std::any_of(definition_.nodes.begin(),definition_.nodes.end(),[&](const auto&n){return n.localId==id;})){log_->appendPlainText(QStringLiteral("Duplicate local node ID"));return;}prefab::PrefabNode n;n.localId=id;n.name=id;prefab::ComponentData entity;entity.type="IrrCry.Entity";entity.properties.emplace("name",core::json::Value(id));entity.properties.emplace("kind",core::json::Value("Empty"));n.components.push_back(std::move(entity));definition_.nodes.push_back(std::move(n));refreshTree();
}
void PrefabEditorDock::addOverride(){
    if(!value_||!nodeId_||!component_||!property_||!log_)return;
    try{const auto value=core::json::Parser(value_->text().toStdString()).parse();prefab::PropertyOverride o{nodeId_->text().toStdString(),component_->text().toStdString(),property_->text().toStdString(),value};if(o.nodeId.empty()||o.componentType.empty()||o.property.empty())throw std::runtime_error("Override fields must not be empty");definition_.overrides.push_back(std::move(o));refreshTree();}catch(const std::exception&e){log_->appendPlainText(QStringLiteral("Override error: ")+QString::fromUtf8(e.what()));}
}
void PrefabEditorDock::addNestedPrefab(){
    if(!nestedId_||!nestedGuid_||!mountNode_||!log_)return;
    prefab::NestedPrefab n{nestedId_->text().toStdString(),nestedGuid_->text().toStdString(),mountNode_->text().toStdString(),{}};if(n.instanceId.empty()||n.prefabGuid.empty()){log_->appendPlainText(QStringLiteral("Nested instance ID and target GUID are required"));return;}definition_.nestedPrefabs.push_back(std::move(n));refreshTree();
}
void PrefabEditorDock::validatePrefab(){
    if(!guid_||!name_||!baseGuid_||!log_)return;
    definition_.guid=guid_->text().toStdString();definition_.name=name_->text().toStdString();definition_.basePrefabGuid=baseGuid_->text().toStdString();loadRegistryDirectory();prefab::Diagnostic d;if(!registry_.registerPrefab(definition_,&d)){log_->appendPlainText(QStringLiteral("Validation failed: ")+QString::fromStdString(d.message));return;}prefab::ResolvedPrefab resolved;if(!registry_.resolve(definition_.guid,resolved,&d)){log_->appendPlainText(QStringLiteral("Validation failed: ")+QString::fromStdString(d.message));return;}log_->appendPlainText(QStringLiteral("Valid: ")+QString::number(static_cast<qulonglong>(resolved.nodes.size()))+QStringLiteral(" resolved nodes"));refreshTree();
}
void PrefabEditorDock::refreshTree(){
    if(!tree_||!guid_||!log_)return;
    tree_->clear();prefab::ResolvedPrefab resolved;prefab::Diagnostic d;bool ok=false;registry_=prefab::PrefabRegistry{};loadRegistryDirectory();if(!registry_.find(guid_->text().toStdString()))(void)registry_.registerPrefab(definition_,&d);ok=registry_.resolve(guid_->text().toStdString(),resolved,&d);const auto&nodes=ok?resolved.nodes:definition_.nodes;for(const auto&n:nodes){auto*item=new QTreeWidgetItem(tree_);item->setText(0,QString::fromStdString(n.name.empty()?n.localId:n.name));item->setData(0,Qt::UserRole,QString::fromStdString(n.localId));QStringList comps;for(const auto&c:n.components)comps<<QString::fromStdString(c.type);item->setText(1,QString::fromStdString(n.parentLocalId)+QStringLiteral(" | ")+comps.join(QStringLiteral(", ")));}tree_->expandAll();if(!ok&&!d.message.empty())log_->appendPlainText(QString::fromStdString(d.message));
}
} // namespace irrcry::editor
