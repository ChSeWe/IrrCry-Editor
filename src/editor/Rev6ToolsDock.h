#pragma once

#include <QWidget>
#include <QString>
#include "core/Utf8Path.h"
#include "runtime/RuntimeUI.h"
#include "project/ProjectFile.h"
#include <filesystem>
#include <memory>

class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QGraphicsScene;
class QGraphicsView;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QTabWidget;
class QTimer;
class QWidget;

namespace irrcry::editor {

// Revision 6 developer tools: shader/material source, input maps, runtime UI
// layout designer and native .eproj save/autosave/recovery controls.
class Rev6ToolsDock final : public QWidget {
    Q_OBJECT
public:
    explicit Rev6ToolsDock(QWidget* parent=nullptr);
    ~Rev6ToolsDock() override;
    void openShaderFile(const QString& path);
    void openMaterialFile(const QString& path);
    /** Select a named tool page (Shader Language, Material Graph, Input Actions, Runtime UI Designer, Project / Recovery). */
    bool activateToolPage(const QString& pageName);
    /** Rev. 10: the open project's store, or null when no .eproj session is active. */
    [[nodiscard]] project::ProjectStore* projectStore() const { return projectStore_.get(); }
    [[nodiscard]] std::filesystem::path lastAutosavePath() const { return lastAutosavePath_; }
    /** Public entry point used by File > Open Project and command-line integrations. */
    bool openProjectFile(const QString& path) { return openProject(path); }
    /** Absolute path of the open .eproj (empty when no project session is active). */
    [[nodiscard]] QString projectFilePath() const {
        return projectPath_.empty() ? QString() : QString::fromStdString(core::pathToUtf8(projectPath_));
    }
    /** Adds a newly created/imported source asset to the active .eproj manifest. */
    bool registerAssetFile(const QString& absolutePath, const QString& assetTag);
    /** Unity-style Build Settings scene list editor. */
    void showBuildSettings();
    [[nodiscard]] QString buildScenePath(std::size_t buildIndex, bool enabledOnly=true) const;
    [[nodiscard]] int buildSceneIndex(const QString& path) const;
    [[nodiscard]] int adjacentBuildSceneIndex(int currentIndex, int direction) const;
    [[nodiscard]] project::Project projectSnapshot() const;
    [[nodiscard]] QString shaderTargetId() const;
signals:
    /** Emitted after a project was opened or created; the path is empty on close/failure. */
    void projectOpened(const QString& path);
    void buildSceneRequested(const QString& projectRelativePath, int buildIndex);
    void buildSettingsChanged();
    void shaderTargetChanged(const QString& targetId);
private:
    QWidget* buildShaderTab();
    QWidget* buildMaterialTab();
    QWidget* buildInputTab();
    QWidget* buildUiTab();
    QWidget* buildProjectTab();
    void compileShader();
    void compileMaterial();
    void previewMaterialGraph();
    void validateInputMap();
    void saveInputMap();
    void addUiElement(int type,const QString& label);
    void exportUiLayout();
    void updateUiInspector();
    void applyUiInspector();
    bool openProject(const QString& path);
    void saveProject(bool autosave);
    void recoverProject();

    QTabWidget* tabs_{};
    QPlainTextEdit* shaderSource_{};
    QPlainTextEdit* materialJson_{};
    QGraphicsScene* materialScene_{};
    QGraphicsView* materialView_{};
    QLabel* materialStatus_{};
    QPlainTextEdit* shaderOutput_{};
    QComboBox* shaderTarget_{};
    QLabel* shaderStatus_{};
    QPlainTextEdit* inputJson_{};
    QLabel* inputStatus_{};
    QGraphicsScene* uiScene_{};
    QGraphicsView* uiView_{};
    QLabel* uiStatus_{};
    QDoubleSpinBox* uiX_{};
    QDoubleSpinBox* uiY_{};
    QDoubleSpinBox* uiW_{};
    QDoubleSpinBox* uiH_{};
    QLineEdit* uiText_{};
    QCheckBox* uiNineSlice_{};
    runtime::UITheme uiTheme_{};
    bool uiInspectorUpdating_{};
    QLabel* projectStatus_{};
    QTimer* projectAutosaveTimer_{};
    std::filesystem::path projectPath_;
    std::filesystem::path lastAutosavePath_;
    bool projectLockOwned_{};
    std::unique_ptr<project::ProjectStore> projectStore_;
    struct ProjectData;
    std::unique_ptr<ProjectData> projectData_;
};

} // namespace irrcry::editor
