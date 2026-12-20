#pragma once

#include <QDialog>
#include <QString>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;
class QTabWidget;

namespace irrcry::editor {

/** Standalone import/property workbench for source assets and their versioned import profiles. */
class AssetWorkbenchWindow final : public QDialog {
    Q_OBJECT
public:
    explicit AssetWorkbenchWindow(QWidget* parent = nullptr);
    void setAssetPath(const QString& path);
    [[nodiscard]] QString assetPath() const;

private slots:
    void browseAsset();
    void reloadProfile();
    void saveProfile();

private:
    void updateAssetPresentation();
    void loadProfileValues();
    [[nodiscard]] QString profilePath() const;
    [[nodiscard]] QString assetCategory() const;

    QLineEdit* pathEdit_{};
    QLabel* typeLabel_{};
    QLabel* detailsLabel_{};
    QLabel* previewLabel_{};
    QTabWidget* tabs_{};

    // Geometry / mesh profile
    QDoubleSpinBox* meshScale_{};
    QCheckBox* recalculateNormals_{};
    QCheckBox* generateTangents_{};
    QCheckBox* generateLods_{};
    QCheckBox* generateCollider_{};

    // Texture profile
    QComboBox* textureColorSpace_{};
    QComboBox* textureCompression_{};
    QSpinBox* textureMaxSize_{};
    QCheckBox* textureMipmaps_{};
    QCheckBox* textureFlipY_{};

    // Audio profile
    QComboBox* audioFormat_{};
    QSpinBox* audioSampleRate_{};
    QDoubleSpinBox* audioQuality_{};
    QCheckBox* audioLoop_{};
    QCheckBox* audioNormalize_{};

    // Font profile
    QComboBox* fontMode_{};
    QSpinBox* fontSize_{};
    QSpinBox* fontSdfRange_{};
    QSpinBox* fontPadding_{};

    // Animation profile
    QSpinBox* animationRate_{};
    QCheckBox* animationLoop_{};
    QCheckBox* animationRootMotion_{};
};

} // namespace irrcry::editor
