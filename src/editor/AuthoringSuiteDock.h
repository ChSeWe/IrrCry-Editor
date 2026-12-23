#pragma once

#include "authoring/DesignerMesh.h"
#include "authoring/WorldAuthoring.h"
#include "authoring/AssetAuthoring.h"
#include "authoring/AIWorkflows.h"
#include "authoring/CharacterAuthoring.h"
#include "authoring/AudioControls.h"
#include "engine/IrrlichtSceneService.h"

#include <QWidget>
#include <QString>
#include <memory>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QTabWidget;
class QTimer;

namespace irrcry::editor {

/**
 * Integrated Qt authoring workspace for the renderer-independent authoring models.
 * Documents are stored as versioned JSON sidecars and can be previewed, validated,
 * compiled or handed to the live Irrlicht scene where a runtime bridge exists.
 */
class AuthoringSuiteDock final : public QWidget {
public:
    explicit AuthoringSuiteDock(engine::IrrlichtSceneService* scene, QWidget* parent = nullptr);
    ~AuthoringSuiteDock() override;

    void setSelectedEntity(core::EntityId id) noexcept { selectedEntity_ = id; }
    void openDocument(const QString& path);

private:
    void buildUi();
    QWidget* buildDesignerPage();
    QWidget* buildTerrainPage();
    QWidget* buildVegetationPage();
    QWidget* buildMaterialPage();
    QWidget* buildParticlePage();
    QWidget* buildBehaviorPage();
    QWidget* buildSmartObjectPage();
    QWidget* buildUqsPage();
    QWidget* buildDrsPage();
    QWidget* buildSchematycPage();
    QWidget* buildCharacterPage();
    QWidget* buildMannequinPage();
    QWidget* buildAudioPage();

    void openCurrentDocument();
    void saveCurrentDocument();
    void validateCurrentDocument();
    QString currentDocumentFilter() const;
    QString currentDocumentSuffix() const;
    bool writeCurrentDocument(const QString& path, QString* error = nullptr);
    bool readCurrentDocument(const QString& path, QString* error = nullptr);
    void setStatus(const QString& text, bool error = false);
    bool writeDesignerObj(const QString& path, QString* error = nullptr) const;
    void spawnDesignerMesh();
    void spawnTerrainMesh();
    void spawnVegetation();
    void spawnParticleEmitter();
    void previewSelectedAudio();
    void playSelectedAnimation();

    engine::IrrlichtSceneService* scene_{};
    core::EntityId selectedEntity_{};
    QTabWidget* tabs_{};
    QLabel* status_{};
    QTimer* particleTimer_{};

    authoring::designer::EditableMesh designerMesh_;
    authoring::terrain::Document terrain_;
    authoring::vegetation::Layer vegetation_;
    authoring::material::MaterialDocument material_;
    authoring::particle::Effect particleEffect_;
    authoring::particle::Preview particlePreview_;
    authoring::behavior::Tree behaviorTree_;
    authoring::smartobject::World smartObjects_;
    authoring::uqs::Engine uqs_;
    authoring::drs::System drs_;
    authoring::schematyc::Registry schematycRegistry_;
    authoring::schematyc::EntityClass entityClass_;
    authoring::facial::FaceRig faceRig_;
    authoring::mannequin::FragmentDatabase mannequin_;
    authoring::ace::Project audioProject_;
    authoring::ace::Controller audioController_;
    core::Vec3 lastUqsCandidate_{};
    bool hasUqsCandidate_{false};

    QComboBox* designerPrimitive_{};
    QSpinBox* designerSegments_{};
    QDoubleSpinBox* designerSize_{};
    QLabel* designerStats_{};
    QComboBox* terrainBrush_{};
    QDoubleSpinBox* terrainRadius_{};
    QDoubleSpinBox* terrainStrength_{};
    QLineEdit* vegetationAsset_{};
    QSpinBox* vegetationCount_{};
    QLineEdit* materialName_{};
    QComboBox* materialTarget_{};
    QLineEdit* particleName_{};
    QComboBox* particleShape_{};
    QDoubleSpinBox* particleRate_{};
    QDoubleSpinBox* particleLifetime_{};
    QSpinBox* particleMaximum_{};
    QLabel* particlePreviewStats_{};
    QLineEdit* behaviorKey_{};
    QLineEdit* behaviorAction_{};
    QLabel* behaviorResult_{};
    QLineEdit* smartObjectTag_{};
    QLineEdit* smartSlotType_{};
    QLabel* smartResult_{};
    QSpinBox* uqsCandidateCount_{};
    QLabel* uqsResult_{};
    QLineEdit* drsConditionKey_{};
    QLineEdit* drsAction_{};
    QLineEdit* entityClassName_{};
    QComboBox* entityComponentType_{};
    QLabel* entityClassResult_{};
    QLabel* drsResult_{};
    QLineEdit* faceMorphName_{};
    QDoubleSpinBox* faceMorphValue_{};
    QLabel* facePreview_{};
    QLineEdit* mannequinFragment_{};
    QLineEdit* mannequinClip_{};
    QLineEdit* animationClip_{};
    QDoubleSpinBox* animationSpeed_{};
    QLineEdit* audioTriggerName_{};
    QLineEdit* audioControlName_{};
    QLineEdit* audioConnection_{};
};

} // namespace irrcry::editor
