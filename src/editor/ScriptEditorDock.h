#pragma once

#include "core/Types.h"
#include "engine/IrrlichtSceneService.h"

#include <QWidget>
#include <QString>

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QVBoxLayout;

namespace irrcry::editor {

/**
 * @brief Integrated Godot-style Script Editor (GDScript / C# style) embedded in MainWindow,
 *        supporting @export var declaration, _ready()/_process(dt) editing, and single-step test.
 *        Rev. 11 adds the .eclass graph-class panel: validation of user classes and the
 *        dual-target codegen (Lua prototype + C++20 <Class>.generated.h/.cpp for exports).
 */
class ScriptEditorDock final : public QWidget {
    Q_OBJECT

public:
    explicit ScriptEditorDock(engine::IrrlichtSceneService* sceneService, QWidget* parent = nullptr);

    void setSelectedNode2D(core::Node2DId id);
    /** Loads a .eclass graph-class definition into the class panel. */
    void openScriptClass(const QString& path);
    /** Loads .lua/.elua source text into the script editor pane. */
    void openLuaFile(const QString& path);
    bool focusTool(const QString& toolId);

signals:
    void scriptApplied(irrcry::core::Node2DId id);

private slots:
    void onApplyClicked();
    void onLoadTemplateClicked();
    void onStepTestClicked();
    void onOpenEClassClicked();
    void onValidateEClassClicked();
    void onGenerateLuaClicked();
    void onGenerateCppClicked();

private:
    void buildScriptClassTab(QVBoxLayout* rootLayout);
    void refreshEClassSummary();

    engine::IrrlichtSceneService* m_sceneService{nullptr};
    core::Node2DId m_selectedId;

    QLabel*         m_targetLabel{nullptr};
    QComboBox*      m_templateCombo{nullptr};
    QPlainTextEdit* m_editor{nullptr};

    // Rev. 11 .eclass panel
    QString m_classPath;
    QPlainTextEdit* m_classSummary{nullptr};
    QLabel*         m_classStatus{nullptr};
    QPushButton*    m_validateButton{nullptr};
    QPushButton*    m_generateLuaButton{nullptr};
    QPushButton*    m_generateCppButton{nullptr};
};

} // namespace irrcry::editor
