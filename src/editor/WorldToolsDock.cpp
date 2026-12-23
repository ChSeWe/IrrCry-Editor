#include "editor/WorldToolsDock.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWidget>

namespace irrcry::editor {
namespace {
QDoubleSpinBox* makeDouble(double value,double min,double max,double step,QWidget* parent){auto*w=new QDoubleSpinBox(parent);w->setRange(min,max);w->setSingleStep(step);w->setDecimals(2);w->setValue(value);return w;}
}
WorldToolsDock::WorldToolsDock(QWidget* parent):QWidget(parent){
    auto* root=new QVBoxLayout(this);root->setContentsMargins(8,8,8,8);
    auto* assetBox=new QGroupBox(QStringLiteral("Foliage / Prop Asset"),this);assetBox->setObjectName(QStringLiteral("world.asset"));auto* assetLayout=new QHBoxLayout(assetBox);
    assetPath_=new QLineEdit(assetBox);assetPath_->setPlaceholderText(QStringLiteral("Mesh asset path (.obj / engine mesh asset)"));
    auto* browse=new QPushButton(QStringLiteral("Browse…"),assetBox);assetLayout->addWidget(assetPath_,1);assetLayout->addWidget(browse);root->addWidget(assetBox);
    connect(browse,&QPushButton::clicked,this,&WorldToolsDock::browseAsset);
    auto* scatterBox=new QGroupBox(QStringLiteral("Foliage & Prop Brush"),this);scatterBox->setObjectName(QStringLiteral("world.scatter"));auto* form=new QFormLayout(scatterBox);
    centerX_=makeDouble(0,-1000000,1000000,1,scatterBox);centerZ_=makeDouble(0,-1000000,1000000,1,scatterBox);radius_=makeDouble(12,0.1,10000,1,scatterBox);
    count_=new QSpinBox(scatterBox);count_->setRange(1,100000);count_->setValue(100);
    spacing_=makeDouble(1.5,0,1000,0.25,scatterBox);seed_=new QSpinBox(scatterBox);seed_->setRange(0,2147483647);seed_->setValue(1337);
    minSlope_=makeDouble(0,0,89,1,scatterBox);maxSlope_=makeDouble(35,0,89,1,scatterBox);
    form->addRow(QStringLiteral("Center X"),centerX_);form->addRow(QStringLiteral("Center Z"),centerZ_);form->addRow(QStringLiteral("Radius"),radius_);
    form->addRow(QStringLiteral("Instances"),count_);form->addRow(QStringLiteral("Min. spacing"),spacing_);form->addRow(QStringLiteral("Deterministic seed"),seed_);
    form->addRow(QStringLiteral("Slope min / max (°)"),minSlope_);form->addRow(QStringLiteral("Slope max (°)"),maxSlope_);
    auto* buttons=new QHBoxLayout;auto* foliage=new QPushButton(QStringLiteral("Scatter Foliage"),scatterBox);foliage->setObjectName(QStringLiteral("world.scatterFoliage"));auto* props=new QPushButton(QStringLiteral("Scatter Props"),scatterBox);props->setObjectName(QStringLiteral("world.scatterProps"));buttons->addWidget(foliage);buttons->addWidget(props);form->addRow(buttons);root->addWidget(scatterBox);
    connect(foliage,&QPushButton::clicked,this,[this]{requestScatter(true);});connect(props,&QPushButton::clicked,this,[this]{requestScatter(false);});
    auto* terrainBox=new QGroupBox(QStringLiteral("Terrain Sculpt / Splat Paint"),this);terrainBox->setObjectName(QStringLiteral("world.terrain"));
    auto* terrainForm=new QFormLayout(terrainBox);
    terrainMode_=new QComboBox(terrainBox);
    terrainMode_->addItem(QStringLiteral("Raise"),0);
    terrainMode_->addItem(QStringLiteral("Lower"),1);
    terrainMode_->addItem(QStringLiteral("Smooth"),2);
    terrainMode_->addItem(QStringLiteral("Flatten"),3);
    terrainMode_->addItem(QStringLiteral("Paint Rock"),4);
    terrainMode_->addItem(QStringLiteral("Paint Sand"),5);
    terrainMode_->addItem(QStringLiteral("Paint Grass"),6);
    terrainStrength_=makeDouble(2.0,0.01,1000,0.25,terrainBox);
    flattenTarget_=makeDouble(0.0,-100000,100000,0.5,terrainBox);
    terrainForm->addRow(QStringLiteral("Brush mode"),terrainMode_);
    terrainForm->addRow(QStringLiteral("Strength"),terrainStrength_);
    terrainForm->addRow(QStringLiteral("Flatten height"),flattenTarget_);
    auto*applyTerrain=new QPushButton(QStringLiteral("Apply Terrain Brush at Scatter Center"),terrainBox);applyTerrain->setObjectName(QStringLiteral("world.applyTerrain"));
    terrainForm->addRow(applyTerrain);root->addWidget(terrainBox);
    QPointer<WorldToolsDock> self(this);
    connect(applyTerrain,&QPushButton::clicked,this,[self]{
        if(!self||!self->terrainMode_||!self->centerX_||!self->centerZ_||!self->radius_||!self->terrainStrength_||!self->flattenTarget_)return;
        const QVariant modeVar=self->terrainMode_->currentData();
        if(!modeVar.isValid())return;
        emit self->terrainBrushRequested(modeVar.toInt(),
            static_cast<float>(self->centerX_->value()),static_cast<float>(self->centerZ_->value()),
            static_cast<float>(self->radius_->value()),static_cast<float>(self->terrainStrength_->value()),
            static_cast<float>(self->flattenTarget_->value()));
    });
    auto* splineBox=new QGroupBox(QStringLiteral("Road / River / Fence Spline"),this);splineBox->setObjectName(QStringLiteral("world.spline"));auto* splineForm=new QFormLayout(splineBox);
    splinePoints_=new QLineEdit(QStringLiteral("0,0,0; 10,0,0; 20,0,10"),splineBox);splinePoints_->setPlaceholderText(QStringLiteral("x,y,z; x,y,z; …"));
    centerY_=makeDouble(0,-100000,100000,1,splineBox);auto* splineSpacing=makeDouble(3,0.1,1000,0.5,splineBox);splineForm->addRow(QStringLiteral("Control points"),splinePoints_);splineForm->addRow(QStringLiteral("Placement height"),centerY_);splineForm->addRow(QStringLiteral("Spacing"),splineSpacing);
    auto* place=new QPushButton(QStringLiteral("Place Asset Along Spline"),splineBox);place->setObjectName(QStringLiteral("world.placeSpline"));splineForm->addRow(place);root->addWidget(splineBox);
    QPointer<QDoubleSpinBox> splineSpacingPtr(splineSpacing);
    connect(place,&QPushButton::clicked,this,[self,splineSpacingPtr]{
        if(!self||!self->assetPath_||!self->splinePoints_||!splineSpacingPtr||!self->centerY_)return;
        emit self->splinePlacementRequested(self->assetPath_->text(),self->splinePoints_->text(),static_cast<float>(splineSpacingPtr->value()),static_cast<float>(self->centerY_->value()));
    });
    auto* decalBox=new QGroupBox(QStringLiteral("Surface Decal"),this);decalBox->setObjectName(QStringLiteral("world.decal"));auto* decalForm=new QFormLayout(decalBox);
    auto* decalRow=new QWidget(decalBox);auto* decalLayout=new QHBoxLayout(decalRow);decalLayout->setContentsMargins(0,0,0,0);
    decalTexture_=new QLineEdit(decalRow);decalTexture_->setPlaceholderText(QStringLiteral("Texture path"));
    auto* decalBrowse=new QPushButton(QStringLiteral("Browse…"),decalRow);decalLayout->addWidget(decalTexture_,1);decalLayout->addWidget(decalBrowse);
    decalSize_=makeDouble(2.4,0.05,1000,0.25,decalBox);decalRotation_=makeDouble(0,-360,360,5,decalBox);
    decalForm->addRow(QStringLiteral("Texture"),decalRow);decalForm->addRow(QStringLiteral("Size"),decalSize_);decalForm->addRow(QStringLiteral("Rotation"),decalRotation_);
    auto*placeDecal=new QPushButton(QStringLiteral("Place Decal at Scatter Center"),decalBox);placeDecal->setObjectName(QStringLiteral("world.placeDecal"));decalForm->addRow(placeDecal);root->addWidget(decalBox);
    connect(decalBrowse,&QPushButton::clicked,this,[self]{
        if(!self)return;
        const auto file=QFileDialog::getOpenFileName(self,QStringLiteral("Select Decal Texture"),QString(),QStringLiteral("Images (*.png *.jpg *.jpeg *.dds);;All Files (*.*)"));
        if(self&&!file.isEmpty()&&self->decalTexture_)self->decalTexture_->setText(file);
    });
    connect(placeDecal,&QPushButton::clicked,this,[self]{
        if(!self||!self->decalTexture_||!self->centerX_||!self->centerZ_||!self->decalSize_||!self->decalRotation_)return;
        emit self->decalRequested(self->decalTexture_->text(),static_cast<float>(self->centerX_->value()),static_cast<float>(self->centerZ_->value()),static_cast<float>(self->decalSize_->value()),static_cast<float>(self->decalRotation_->value()));
    });
    auto* note=new QLabel(QStringLiteral("Generated instances become normal scene entities. Edited cells are marked for HLOD / streaming / navigation rebuild by the runtime authoring queue."),this);note->setWordWrap(true);root->addWidget(note);root->addStretch(1);
}
bool WorldToolsDock::focusTool(const QString& toolId) {
    if (toolId.isEmpty()) return false;
    if (auto* target = findChild<QWidget*>(toolId)) {
        target->setFocusPolicy(Qt::StrongFocus);
        target->setFocus(Qt::OtherFocusReason);
        target->show();
        return true;
    }
    return false;
}

void WorldToolsDock::browseAsset(){
    QPointer<WorldToolsDock> self(this);
    const auto path=QFileDialog::getOpenFileName(this,QStringLiteral("Select Mesh Asset"),QString(),QStringLiteral("Mesh Files (*.obj *.mesh *.irrmesh);;All Files (*.*)"));
    if(self&&!path.isEmpty()&&self->assetPath_)self->assetPath_->setText(path);
}
void WorldToolsDock::requestScatter(bool foliage){
    if(!assetPath_||!count_||!centerX_||!centerZ_||!radius_||!spacing_||!seed_||!minSlope_||!maxSlope_)return;
    emit scatterRequested(assetPath_->text(),count_->value(),static_cast<float>(centerX_->value()),static_cast<float>(centerZ_->value()),static_cast<float>(radius_->value()),static_cast<float>(spacing_->value()),static_cast<quint32>(seed_->value()),static_cast<float>(minSlope_->value()),static_cast<float>(maxSlope_->value()),foliage);
}
} // namespace irrcry::editor
