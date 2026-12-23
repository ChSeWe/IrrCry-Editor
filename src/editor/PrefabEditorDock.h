#pragma once
#include "prefab/PrefabSystem.h"
#include <QWidget>
#include <QString>
class QLineEdit;
class QTreeWidget;
class QPlainTextEdit;
namespace irrcry::editor {
class PrefabEditorDock final : public QWidget {
    Q_OBJECT
public:
    explicit PrefabEditorDock(QWidget* parent = nullptr);
    void openAsset(const QString& path);
    bool focusTool(const QString& toolId);
signals:
    void instantiateRequested(const QString& assetPath);
private:
    void browse();
    void loadAsset();
    void saveAsset();
    void addNode();
    void addOverride();
    void addNestedPrefab();
    void validatePrefab();
    void refreshTree();
    void loadRegistryDirectory();
    QLineEdit* path_{};
    QLineEdit* guid_{};
    QLineEdit* name_{};
    QLineEdit* baseGuid_{};
    QLineEdit* nodeId_{};
    QLineEdit* component_{};
    QLineEdit* property_{};
    QLineEdit* value_{};
    QLineEdit* nestedId_{};
    QLineEdit* nestedGuid_{};
    QLineEdit* mountNode_{};
    QTreeWidget* tree_{};
    QPlainTextEdit* log_{};
    prefab::PrefabDefinition definition_;
    prefab::PrefabRegistry registry_;
};
} // namespace irrcry::editor
