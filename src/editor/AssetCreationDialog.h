#pragma once

#include <QDialog>
#include <QString>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QLabel;
class QSpinBox;
class QStackedWidget;

namespace irrcry::editor {

/**
 * Project-aware native asset creator and source-file importer.
 * Generated files use the editor's existing on-disk formats. Imported source
 * files get a versioned .import.json profile which is embedded into the cooked
 * .easset META chunk by irrcry-asset-pipeline.
 */
class AssetCreationDialog final : public QDialog {
    Q_OBJECT
public:
    explicit AssetCreationDialog(QString assetRoot, QWidget* parent = nullptr);

    [[nodiscard]] QString createdPath() const { return createdPath_; }
    [[nodiscard]] QString createdTag() const { return createdTag_; }
    [[nodiscard]] bool createdGraphClass() const { return createdTag_ == QStringLiteral("Graph Class"); }

private slots:
    void updateTypeUi();
    void browseFolder();
    void browseSource();
    void createAsset();

private:
    QString assetRoot_;
    QString createdPath_;
    QString createdTag_;
    QComboBox* typeCombo_{};
    QLineEdit* nameEdit_{};
    QLineEdit* folderEdit_{};
    QLineEdit* sourceEdit_{};
    QLabel* sourceLabel_{};
    QStackedWidget* settingsStack_{};

    QComboBox* materialModel_{};
    QCheckBox* materialDoubleSided_{};
    QLineEdit* materialParentGuid_{};
    bool folderWasEdited_{};
    QComboBox* shaderDomain_{};
    QComboBox* classBase_{};
    QComboBox* classBackend_{};
    QDoubleSpinBox* meshScale_{};
    QCheckBox* meshNormals_{};
    QCheckBox* meshWeld_{};
    QComboBox* textureColorSpace_{};
    QCheckBox* textureMipmaps_{};
    QComboBox* textureCompression_{};
    QDoubleSpinBox* audioQuality_{};
    QCheckBox* audioMono_{};
    QSpinBox* fontSdfSize_{};
    QCheckBox* fontUseSdf_{};
};

} // namespace irrcry::editor
