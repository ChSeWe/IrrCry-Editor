#pragma once

#include "editor/EditorExtensionInterface.h"

#include <QDialog>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <memory>

class QMainWindow;
class QTreeWidget;
class QListWidget;
class QPushButton;
class QPluginLoader;

namespace irrcry::editor {

/** Standalone Unity-like extension and asset-database manager. */
class PluginManagerWindow final : public QDialog {
    Q_OBJECT
public:
    explicit PluginManagerWindow(QMainWindow* editor, QWidget* parent = nullptr);
    ~PluginManagerWindow() override;

signals:
    void assetDatabaseActivated(const QString& path);
    void builtInFeatureChanged(const QString& featureId, bool enabled);

private slots:
    void refreshPlugins();
    void installPluginFolder();
    void toggleSelectedPlugin();
    void uninstallSelectedPlugin();
    void addAssetDatabase();
    void removeAssetDatabase();
    void activateAssetDatabase();

private:
    struct PluginRecord {
        QString id;
        QString name;
        QString version;
        QString description;
        QString directory;
        QString binary;
        QString gameModule;
        QString abiHash;
        QStringList capabilities;
        QStringList dependencies;
        QString api;
        int qtMajor{0};
        bool isEplugin{false};
        bool builtIn{false};
        bool enabled{false};
        bool available{true};
        QString loadError;
    };

    [[nodiscard]] QString pluginRoot() const;
    [[nodiscard]] bool readManifest(const QString& directory, PluginRecord& out, QString* error) const;
    [[nodiscard]] bool setPluginEnabled(const PluginRecord& record, bool enabled, QString* error);
    [[nodiscard]] bool loadExtension(const PluginRecord& record, QString* error);
    [[nodiscard]] bool loadExtensionWithDependencies(const PluginRecord& record, QString* error, QSet<QString>& visiting);
    [[nodiscard]] bool hasInstalledDependents(const QString& id) const;
    [[nodiscard]] bool hasEnabledDependents(const QString& id) const;
    void unloadExtension(const QString& id) noexcept;
    void refreshAssetDatabases();
    static bool copyDirectory(const QString& source, const QString& destination, QString* error);

    QPointer<QMainWindow> editor_;
    QTreeWidget* pluginsTree_{};
    QListWidget* assetDatabaseList_{};
    QPushButton* toggleButton_{};
    QPushButton* uninstallButton_{};
    QPushButton* activateDatabaseButton_{};
    QHash<QString, QPluginLoader*> loaders_;
    QHash<QString, IEditorExtension*> extensions_;
    QList<PluginRecord> records_;
};

} // namespace irrcry::editor
