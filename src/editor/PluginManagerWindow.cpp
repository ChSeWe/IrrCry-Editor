#include "editor/PluginManagerWindow.h"
#include "core/CVarSystem.h"
#include "editor/EditorIconCatalog.h"

#include <QDir>
#include <QCoreApplication>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QDesktopServices>
#include <QUrl>
#include <QListWidgetItem>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QMessageBox>
#include <QPluginLoader>
#include <QPushButton>
#include <QSettings>
#include <QSysInfo>
#include <QVersionNumber>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <exception>

#ifndef IRCRY_PLUGIN_ABI_HASH
#define IRCRY_PLUGIN_ABI_HASH ""
#endif

namespace irrcry::editor {
namespace {
constexpr auto kVirtualGeometryId = "org.irrcry.virtual-geometry";
constexpr auto kPluginIdRole = Qt::UserRole + 31;
constexpr auto kPluginBuiltInRole = Qt::UserRole + 32;
constexpr auto kPluginAvailableRole = Qt::UserRole + 33;
#ifndef IRCRY_HAVE_VIRTUAL_GEOMETRY
#define IRCRY_HAVE_VIRTUAL_GEOMETRY 0
#endif

bool safeRelativeModulePath(const QString& value) {
    if (value.isEmpty() || value.size() > 512 || QDir::isAbsolutePath(value) || value.contains(QLatin1Char('\\')))
        return false;
    const QStringList pieces = value.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    if (pieces.isEmpty()) return false;
    for (const auto& piece : pieces) {
        if (piece.isEmpty() || piece == QStringLiteral(".") || piece == QStringLiteral("..")) return false;
    }
    return true;
}

bool packageModuleExists(const QString& packageDirectory, const QString& relativePath) {
    if (relativePath.isEmpty()) return true;
    if (!safeRelativeModulePath(relativePath)) return false;
    const QString root = QFileInfo(packageDirectory).canonicalFilePath();
    const QFileInfo moduleInfo(QDir(packageDirectory).filePath(relativePath));
    const QString module = moduleInfo.canonicalFilePath();
    return !root.isEmpty() && moduleInfo.isFile() && !module.isEmpty() &&
        module.startsWith(root + QDir::separator());
}

QString safePluginDirectoryName(QString id) {
    for (QChar& ch : id) {
        if (!(ch.isLetterOrNumber() || ch == QLatin1Char('.') || ch == QLatin1Char('-') || ch == QLatin1Char('_')))
            ch = QLatin1Char('_');
    }
    return id;
}
}

PluginManagerWindow::PluginManagerWindow(QMainWindow* editor, QWidget* parent)
    : QDialog(parent), editor_(editor) {
    setWindowTitle(QStringLiteral("IrrCry Editor — Extensions & Asset Databases"));
    setWindowIcon(icons::get(QStringLiteral("meshlet")));
    setObjectName(QStringLiteral("PluginManagerWindow"));
    setWindowFlag(Qt::Window, true);
    resize(900, 600);

    auto* root = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);
    root->addWidget(tabs, 1);

    auto* pluginsPage = new QWidget(tabs);
    auto* pluginsLayout = new QVBoxLayout(pluginsPage);
    pluginsLayout->addWidget(new QLabel(QStringLiteral("Install extensions only from trusted sources. Native modules execute code inside the editor and must implement IEditorExtension with the same Qt major version."), pluginsPage));
    pluginsTree_ = new QTreeWidget(pluginsPage);
    pluginsTree_->setColumnCount(5);
    pluginsTree_->setHeaderLabels({QStringLiteral("Extension"), QStringLiteral("Version"), QStringLiteral("Type"), QStringLiteral("State"), QStringLiteral("Description")});
    pluginsTree_->setRootIsDecorated(false);
    pluginsTree_->setAlternatingRowColors(true);
    pluginsTree_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    pluginsTree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    pluginsTree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    pluginsTree_->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    pluginsTree_->header()->setSectionResizeMode(4, QHeaderView::Stretch);
    pluginsLayout->addWidget(pluginsTree_, 1);
    auto* pluginButtons = new QHBoxLayout();
    auto* install = new QPushButton(QStringLiteral("Install from Folder…"), pluginsPage);
    install->setIcon(icons::get(QStringLiteral("pak_epak")));
    toggleButton_ = new QPushButton(QStringLiteral("Enable / Disable"), pluginsPage);
    toggleButton_->setIcon(icons::get(QStringLiteral("hot_reload")));
    uninstallButton_ = new QPushButton(QStringLiteral("Uninstall"), pluginsPage);
    uninstallButton_->setIcon(icons::get(QStringLiteral("delta_journal")));
    auto* refresh = new QPushButton(QStringLiteral("Refresh"), pluginsPage);
    refresh->setIcon(icons::get(QStringLiteral("hot_reload")));
    pluginButtons->addWidget(install);
    pluginButtons->addWidget(toggleButton_);
    pluginButtons->addWidget(uninstallButton_);
    pluginButtons->addStretch(1);
    pluginButtons->addWidget(refresh);
    pluginsLayout->addLayout(pluginButtons);
    tabs->addTab(pluginsPage, icons::get(QStringLiteral("meshlet")), QStringLiteral("Editor Extensions"));

    auto* databasesPage = new QWidget(tabs);
    auto* dbLayout = new QVBoxLayout(databasesPage);
    dbLayout->addWidget(new QLabel(QStringLiteral("Registered asset databases are searchable project/content roots. Activating one switches the Asset Browser root."), databasesPage));
    assetDatabaseList_ = new QListWidget(databasesPage);
    dbLayout->addWidget(assetDatabaseList_, 1);
    auto* dbButtons = new QHBoxLayout();
    auto* addDb = new QPushButton(QStringLiteral("Add Database Folder…"), databasesPage);
    addDb->setIcon(icons::get(QStringLiteral("project_eproj")));
    auto* removeDb = new QPushButton(QStringLiteral("Remove"), databasesPage);
    removeDb->setIcon(icons::get(QStringLiteral("delta_journal")));
    activateDatabaseButton_ = new QPushButton(QStringLiteral("Use in Asset Browser"), databasesPage);
    activateDatabaseButton_->setIcon(icons::get(QStringLiteral("sprite_atlas")));
    auto* openDb = new QPushButton(QStringLiteral("Open Folder"), databasesPage);
    openDb->setIcon(icons::get(QStringLiteral("project_eproj")));
    dbButtons->addWidget(addDb);
    dbButtons->addWidget(removeDb);
    dbButtons->addStretch(1);
    dbButtons->addWidget(openDb);
    dbButtons->addWidget(activateDatabaseButton_);
    dbLayout->addLayout(dbButtons);
    tabs->addTab(databasesPage, icons::get(QStringLiteral("project_eproj")), QStringLiteral("Asset Databases"));

    auto* footer = new QHBoxLayout();
    footer->addWidget(new QLabel(QStringLiteral("Built-in modules are compiled into the editor; their availability can be toggled, but their code is not uninstalled."), this), 1);
    auto* close = new QPushButton(QStringLiteral("Close"), this);
    footer->addWidget(close);
    root->addLayout(footer);

    connect(install, &QPushButton::clicked, this, &PluginManagerWindow::installPluginFolder);
    connect(toggleButton_, &QPushButton::clicked, this, &PluginManagerWindow::toggleSelectedPlugin);
    connect(uninstallButton_, &QPushButton::clicked, this, &PluginManagerWindow::uninstallSelectedPlugin);
    connect(refresh, &QPushButton::clicked, this, &PluginManagerWindow::refreshPlugins);
    connect(addDb, &QPushButton::clicked, this, &PluginManagerWindow::addAssetDatabase);
    connect(removeDb, &QPushButton::clicked, this, &PluginManagerWindow::removeAssetDatabase);
    connect(activateDatabaseButton_, &QPushButton::clicked, this, &PluginManagerWindow::activateAssetDatabase);
    connect(openDb, &QPushButton::clicked, this, [this]() {
        if (!assetDatabaseList_ || !assetDatabaseList_->currentItem()) return;
        const auto path = assetDatabaseList_->currentItem()->data(Qt::UserRole).toString();
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
    connect(assetDatabaseList_, &QListWidget::itemDoubleClicked, this, [this]() { activateAssetDatabase(); });
    connect(close, &QPushButton::clicked, this, &QDialog::hide);
    connect(pluginsTree_, &QTreeWidget::itemSelectionChanged, this, [this]() {
        const auto selected = pluginsTree_->selectedItems();
        const bool hasSelection = !selected.isEmpty();
        const bool available = hasSelection && selected.front()->data(0, kPluginAvailableRole).toBool();
        if (toggleButton_) toggleButton_->setEnabled(hasSelection && available);
        if (uninstallButton_) uninstallButton_->setEnabled(hasSelection && available && !selected.front()->data(0, kPluginBuiltInRole).toBool());
    });

    refreshPlugins();
    refreshAssetDatabases();
}

PluginManagerWindow::~PluginManagerWindow() {
    const auto ids = loaders_.keys();
    for (const auto& id : ids) unloadExtension(id);
}

QString PluginManagerWindow::pluginRoot() const {
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(appData).filePath(QStringLiteral("Plugins"));
}

bool PluginManagerWindow::readManifest(const QString& directory, PluginRecord& out, QString* error) const {
    const QString epluginPath = QDir(directory).filePath(QStringLiteral("plugin.eplugin"));
    const bool isEplugin = QFileInfo::exists(epluginPath);
    const QString path = isEplugin ? epluginPath : QDir(directory).filePath(QStringLiteral("plugin.json"));
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Plugin manifest could not be opened: %1").arg(path);
        return false;
    }
    constexpr qint64 kMaximumManifestBytes = 1024 * 1024;
    if (file.size() <= 0 || file.size() > kMaximumManifestBytes) {
        if (error) *error = QStringLiteral("Plugin manifest must be non-empty and no larger than 1 MiB.");
        return false;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("Invalid plugin manifest: %1").arg(parseError.errorString());
        return false;
    }
    const auto object = document.object();
    if (isEplugin && object.value(QStringLiteral("schemaVersion")).toInt(1) != 1) {
        if (error) *error = QStringLiteral("Unsupported .eplugin schemaVersion; expected 1.");
        return false;
    }
    out.isEplugin = isEplugin;
    out.id = object.value(QStringLiteral("id")).toString().trimmed();
    out.name = object.value(isEplugin ? QStringLiteral("displayName") : QStringLiteral("name"))
                   .toString(out.id).trimmed();
    out.version = object.value(QStringLiteral("version")).toString(QStringLiteral("0.0.0"));
    out.description = object.value(QStringLiteral("description")).toString();
    out.binary = object.value(isEplugin ? QStringLiteral("editorModule") : QStringLiteral("binary")).toString().trimmed();
    out.gameModule = isEplugin ? object.value(QStringLiteral("gameModule")).toString().trimmed() : QString();
    out.abiHash = object.value(QStringLiteral("abiHash")).toString().trimmed();
    out.api = object.value(QStringLiteral("api")).toString().trimmed();
    out.qtMajor = object.value(QStringLiteral("qtMajor")).toInt(0);
    out.directory = QFileInfo(directory).absoluteFilePath();

    const bool safeId = !out.id.isEmpty() && out.id.size() <= 128 &&
        out.id.at(0).isLetterOrNumber() && !out.id.endsWith(QLatin1Char('.')) &&
        out.id != QStringLiteral(".") && out.id != QStringLiteral("..") &&
        safePluginDirectoryName(out.id) == out.id;
    if (!safeId) {
        if (error) *error = QStringLiteral("Manifest requires a safe id of 1–128 characters (starts with a letter/digit; then letters, digits, dot, dash or underscore).");
        return false;
    }
    if (QFileInfo(directory).fileName().compare(out.id, Qt::CaseSensitive) != 0) {
        if (error) *error = QStringLiteral("Package directory name must match manifest id '%1'.").arg(out.id);
        return false;
    }
    if (isEplugin) {
        static const QRegularExpression abiPattern(QStringLiteral("^[0-9A-Fa-f]{64}$"));
        if (!abiPattern.match(out.abiHash).hasMatch()) {
            if (error) *error = QStringLiteral(".eplugin requires abiHash as a 64-character SHA-256 hexadecimal string.");
            return false;
        }
        const QString expectedAbi = QString::fromLatin1(IRCRY_PLUGIN_ABI_HASH);
        if (!expectedAbi.isEmpty() && out.abiHash.compare(expectedAbi, Qt::CaseInsensitive) != 0) {
            if (error) *error = QStringLiteral("Plugin ABI hash mismatch. Rebuild this plugin with the matching IrrCry SDK/toolchain; expected %1, received %2.")
                .arg(expectedAbi, out.abiHash);
            return false;
        }
        if (out.binary.isEmpty() && out.gameModule.isEmpty()) {
            if (error) *error = QStringLiteral(".eplugin must declare editorModule, gameModule, or both.");
            return false;
        }
        const auto capabilityValue = object.value(QStringLiteral("capabilities"));
        if (!capabilityValue.isUndefined()) {
            if (!capabilityValue.isArray()) {
                if (error) *error = QStringLiteral("Manifest field 'capabilities' must be an array of strings.");
                return false;
            }
            for (const auto& value : capabilityValue.toArray()) {
                if (!value.isString() || value.toString().trimmed().isEmpty()) {
                    if (error) *error = QStringLiteral("Manifest capabilities must contain non-empty strings.");
                    return false;
                }
                const QString capability = value.toString().trimmed();
                if (!out.capabilities.contains(capability)) out.capabilities.push_back(capability);
            }
            if (out.description.isEmpty()) out.description = out.capabilities.join(QStringLiteral(", "));
        }
        // The manifest distinguishes editor and game binaries. The Qt editor only
        // loads editorModule; gameModule remains for the standalone runtime host.
        if (!out.binary.isEmpty() && out.api.isEmpty())
            out.api = QString::fromLatin1(IRCRY_EDITOR_EXTENSION_IID);
    }
    if (!out.api.isEmpty() && out.api != QString::fromLatin1(IRCRY_EDITOR_EXTENSION_IID)) {
        if (error) *error = QStringLiteral("Unsupported extension API '%1'. This editor requires %2.").arg(out.api, QString::fromLatin1(IRCRY_EDITOR_EXTENSION_IID));
        return false;
    }
    if (out.qtMajor != 0 && out.qtMajor != QT_VERSION_MAJOR) {
        if (error) *error = QStringLiteral("Qt major version mismatch: package requires Qt %1, editor uses Qt %2.").arg(out.qtMajor).arg(QT_VERSION_MAJOR);
        return false;
    }
    const auto dependencyValue = object.value(QStringLiteral("dependencies"));
    if (!dependencyValue.isUndefined()) {
        if (!dependencyValue.isArray()) {
            if (error) *error = QStringLiteral("Manifest field 'dependencies' must be an array of plugin ids.");
            return false;
        }
        for (const auto& value : dependencyValue.toArray()) {
            if (!value.isString()) {
                if (error) *error = QStringLiteral("Manifest dependency entries must be strings.");
                return false;
            }
            const QString dependency = value.toString().trimmed();
            const bool safeDependency = !dependency.isEmpty() && dependency.size() <= 128 &&
                dependency.at(0).isLetterOrNumber() && safePluginDirectoryName(dependency) == dependency;
            if (!safeDependency || dependency == out.id) {
                if (error) *error = QStringLiteral("Manifest contains an invalid or self-referencing dependency id.");
                return false;
            }
            if (!out.dependencies.contains(dependency)) out.dependencies.push_back(dependency);
        }
    }
    if (!out.binary.isEmpty() || !out.gameModule.isEmpty()) {
        if ((!out.binary.isEmpty() && !safeRelativeModulePath(out.binary)) ||
            (!out.gameModule.isEmpty() && !safeRelativeModulePath(out.gameModule))) {
            if (error) *error = QStringLiteral("Plugin module paths must be relative in-package paths without '.', '..', or absolute roots.");
            return false;
        }
        const QString requiredEditorVersion = object.value(QStringLiteral("minimumEditorVersion")).toString().trimmed();
        if (!out.binary.isEmpty() && !requiredEditorVersion.isEmpty()) {
            const auto required = QVersionNumber::fromString(requiredEditorVersion);
            const auto current = QVersionNumber::fromString(QCoreApplication::applicationVersion());
            if (required.isNull() || current.isNull() || QVersionNumber::compare(current, required) < 0) {
                if (error) *error = QStringLiteral("Extension requires editor version %1 or newer; current version is %2.")
                    .arg(requiredEditorVersion, QCoreApplication::applicationVersion());
                return false;
            }
        }
        const QString requiredArchitecture = object.value(QStringLiteral("architecture")).toString().trimmed();
        if (!out.binary.isEmpty() && !requiredArchitecture.isEmpty() &&
            requiredArchitecture.compare(QSysInfo::buildCpuArchitecture(), Qt::CaseInsensitive) != 0) {
            if (error) *error = QStringLiteral("Extension architecture '%1' does not match editor architecture '%2'.")
                .arg(requiredArchitecture, QSysInfo::buildCpuArchitecture());
            return false;
        }
        if (!packageModuleExists(out.directory, out.binary) || !packageModuleExists(out.directory, out.gameModule)) {
            if (error) *error = QStringLiteral("Declared plugin module must exist inside its package directory.");
            return false;
        }
    }
    return true;
}

void PluginManagerWindow::refreshPlugins() {
    if (!pluginsTree_) return;
    pluginsTree_->clear();
    records_.clear();
    QSettings settings;

    PluginRecord vgeom;
    vgeom.id = QString::fromLatin1(kVirtualGeometryId);
    vgeom.name = QStringLiteral("Virtual Geometry / Clustered Meshes");
    vgeom.version = QStringLiteral("Built-in");
    vgeom.description = QStringLiteral("Meshlet clustering, hierarchy and visibility-buffer support");
    vgeom.builtIn = true;
#if IRCRY_HAVE_VIRTUAL_GEOMETRY
    vgeom.available = true;
    vgeom.enabled = settings.value(QStringLiteral("Extensions/%1/enabled").arg(vgeom.id), true).toBool();
#else
    vgeom.available = false;
    vgeom.enabled = false;
    vgeom.description += QStringLiteral(" — not compiled in; configure ENABLE_VIRTUAL_GEOMETRY=ON and rebuild.");
#endif
    core::CVarSystem::instance().setBool("editor_virtualGeometryEnabled", vgeom.enabled);
    records_.push_back(vgeom);

    QSet<QString> seenIds;
    seenIds.insert(vgeom.id);
    QDir root(pluginRoot());
    if (root.exists()) {
        const auto dirs = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const auto& info : dirs) {
            PluginRecord record;
            QString error;
            if (!readManifest(info.absoluteFilePath(), record, &error)) continue;
            if (seenIds.contains(record.id)) continue; // Do not load ambiguous duplicate IDs.
            seenIds.insert(record.id);
            record.enabled = settings.value(QStringLiteral("Extensions/%1/enabled").arg(record.id), false).toBool();
            records_.push_back(record);
        }
    }

    const bool safeMode = QCoreApplication::instance() && QCoreApplication::instance()->property("irrcry.safeMode").toBool();
    for (const auto& record : records_) {
        if (record.builtIn || !record.enabled || record.binary.isEmpty()) continue;
        if (safeMode) {
            for (auto& mutableRecord : records_) if (mutableRecord.id == record.id)
                mutableRecord.loadError = QStringLiteral("Skipped in Safe Mode; restart without --safe-mode to load this extension.");
            continue;
        }
        QString loadError;
        QSet<QString> visiting;
        if (!loadExtensionWithDependencies(record, &loadError, visiting)) {
            for (auto& mutableRecord : records_) if (mutableRecord.id == record.id) mutableRecord.loadError = loadError;
        }
    }

    for (const auto& record : records_) {
        auto* item = new QTreeWidgetItem(pluginsTree_);
        item->setText(0, record.name);
        item->setText(1, record.version);
        const QString pluginType = record.builtIn ? QStringLiteral("Built-in") :
            (!record.binary.isEmpty() && !record.gameModule.isEmpty() ? QStringLiteral("Editor + Game") :
             (!record.gameModule.isEmpty() ? QStringLiteral("Game plugin") : QStringLiteral("Editor plugin")));
        item->setText(2, pluginType);
        QString state = record.enabled ? QStringLiteral("Enabled") : QStringLiteral("Disabled");
        if (!record.builtIn && record.enabled && !record.binary.isEmpty() && extensions_.contains(record.id))
            state = QStringLiteral("Loaded");
        if (!record.builtIn && record.enabled && record.binary.isEmpty())
            state = !record.gameModule.isEmpty() ? QStringLiteral("Game module (runtime host)") : QStringLiteral("Metadata only");
        if (!record.loadError.isEmpty()) state = record.loadError.startsWith(QStringLiteral("Skipped")) ? QStringLiteral("Skipped (Safe Mode)") : QStringLiteral("Load failed");
        if (!record.available) state = QStringLiteral("Not built");
        item->setText(3, state);
        item->setText(4, record.description);
        item->setData(0, kPluginIdRole, record.id);
        item->setData(0, kPluginBuiltInRole, record.builtIn);
        item->setData(0, kPluginAvailableRole, record.available);
        item->setToolTip(0, record.loadError.isEmpty() ? record.directory : record.loadError);
    }
    if (toggleButton_) toggleButton_->setEnabled(!records_.isEmpty());
    if (uninstallButton_) uninstallButton_->setEnabled(false);
}

bool PluginManagerWindow::copyDirectory(const QString& source, const QString& destination, QString* error) {
    QDir sourceDir(source);
    const QString canonicalSourceRoot = QFileInfo(source).canonicalFilePath();
    if (!sourceDir.exists()) {
        if (error) *error = QStringLiteral("Source folder does not exist.");
        return false;
    }
    if (!QDir().mkpath(destination)) {
        if (error) *error = QStringLiteral("Could not create extension destination folder.");
        return false;
    }
    QDirIterator it(source, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString sourceFile = it.next();
        const QFileInfo sourceInfo(sourceFile);
        const QString canonicalFile = sourceInfo.canonicalFilePath();
        if (sourceInfo.isSymLink() || canonicalSourceRoot.isEmpty() || canonicalFile.isEmpty() ||
            !canonicalFile.startsWith(canonicalSourceRoot + QDir::separator())) {
            if (error) *error = QStringLiteral("Package contains a symlink or file escaping its source directory: %1").arg(sourceFile);
            return false;
        }
        const QString relative = sourceDir.relativeFilePath(sourceFile);
        const QString targetFile = QDir(destination).filePath(relative);
        if (!QDir().mkpath(QFileInfo(targetFile).absolutePath())) {
            if (error) *error = QStringLiteral("Could not create package subdirectory: %1").arg(targetFile);
            return false;
        }
        if (QFileInfo::exists(targetFile)) QFile::remove(targetFile);
        if (!QFile::copy(sourceFile, targetFile)) {
            if (error) *error = QStringLiteral("Failed to copy package file: %1").arg(relative);
            return false;
        }
    }
    return true;
}

void PluginManagerWindow::installPluginFolder() {
    const QString source = QFileDialog::getExistingDirectory(this, QStringLiteral("Select extension package folder"));
    if (source.isEmpty()) return;
    PluginRecord record;
    QString error;
    if (!readManifest(source, record, &error)) {
        QMessageBox::warning(this, QStringLiteral("Invalid extension package"), error);
        return;
    }
    const QString destination = QDir(pluginRoot()).filePath(record.id);
    if (QFileInfo(source).absoluteFilePath() == QFileInfo(destination).absoluteFilePath()) {
        QMessageBox::information(this, QStringLiteral("Extension already installed"), QStringLiteral("This package is already in the extension directory."));
        return;
    }
    if (QFileInfo::exists(destination) && QMessageBox::question(this, QStringLiteral("Replace extension"),
        QStringLiteral("An extension with id '%1' is already installed. Replace its files?").arg(record.id)) != QMessageBox::Yes) return;
    const QString staging = destination + QStringLiteral(".installing");
    const QString backup = destination + QStringLiteral(".backup");
    if (QDir(staging).exists() && !QDir(staging).removeRecursively()) {
        QMessageBox::warning(this, QStringLiteral("Install failed"), QStringLiteral("Could not clear the previous staging directory."));
        return;
    }
    if (!copyDirectory(source, staging, &error)) {
        QDir(staging).removeRecursively();
        QMessageBox::critical(this, QStringLiteral("Install failed"), error);
        return;
    }
    if (hasEnabledDependents(record.id)) {
        QDir(staging).removeRecursively();
        QMessageBox::warning(this, QStringLiteral("Install blocked"), QStringLiteral("This extension is required by another enabled extension. Disable dependents before replacing it."));
        return;
    }
    unloadExtension(record.id); // Unload DLL/SO before swapping package directories (required on Windows).
    bool movedOld = false;
    if (QDir(destination).exists()) {
        if (QDir(backup).exists()) QDir(backup).removeRecursively();
        movedOld = QDir().rename(destination, backup);
        if (!movedOld) {
            QDir(staging).removeRecursively();
            QMessageBox::warning(this, QStringLiteral("Install failed"), QStringLiteral("Could not stage the existing extension for replacement."));
            return;
        }
    }
    if (!QDir().rename(staging, destination)) {
        if (movedOld) QDir().rename(backup, destination);
        QDir(staging).removeRecursively();
        QMessageBox::critical(this, QStringLiteral("Install failed"), QStringLiteral("Could not activate the new extension package; the previous package was restored."));
        return;
    }
    if (movedOld) QDir(backup).removeRecursively();
    QSettings().setValue(QStringLiteral("Extensions/%1/enabled").arg(record.id), false);
    refreshPlugins();
    QMessageBox::information(this, QStringLiteral("Extension installed"), QStringLiteral("Installed '%1'. Enable it to load the extension module.").arg(record.name));
}

bool PluginManagerWindow::loadExtension(const PluginRecord& record, QString* error) {
    if (record.binary.isEmpty()) return true; // Manifest-only packages can contribute metadata/content.
    if (loaders_.contains(record.id)) return true;
    const QString binaryPath = QDir(record.directory).filePath(record.binary);
    auto* loader = new QPluginLoader(binaryPath, this);
    QObject* instance = nullptr;
    try {
        // Plugin constructors are third-party code. Catch C++ exceptions at the
        // boundary before the interface is queried or initialized.
        instance = loader->instance();
    } catch (const std::exception& exception) {
        if (error) *error = QStringLiteral("Extension constructor threw: %1").arg(QString::fromUtf8(exception.what()));
        delete loader;
        return false;
    } catch (...) {
        if (error) *error = QStringLiteral("Extension constructor threw an unknown exception.");
        delete loader;
        return false;
    }
    if (!instance) {
        if (error) *error = loader->errorString();
        delete loader;
        return false;
    }
    auto* extension = qobject_cast<IEditorExtension*>(instance);
    if (!extension) {
        if (error) *error = QStringLiteral("Binary does not implement IEditorExtension v1.0.");
        loader->unload();
        delete loader;
        return false;
    }
    try {
        if (extension->extensionId() != record.id) {
            if (error) *error = QStringLiteral("Extension id in binary does not match plugin.json.");
            loader->unload();
            delete loader;
            return false;
        }
        QString initError;
        if (!editor_ || !extension->initialize(editor_, &initError)) {
            if (error) *error = initError.isEmpty() ? QStringLiteral("Extension initialization failed.") : initError;
            try { extension->shutdown(); } catch (...) {}
            loader->unload();
            delete loader;
            return false;
        }
    } catch (const std::exception& exception) {
        if (error) *error = QStringLiteral("Extension threw during initialization: %1").arg(QString::fromUtf8(exception.what()));
        try { extension->shutdown(); } catch (...) {}
        loader->unload();
        delete loader;
        return false;
    } catch (...) {
        if (error) *error = QStringLiteral("Extension threw an unknown exception during initialization.");
        try { extension->shutdown(); } catch (...) {}
        loader->unload();
        delete loader;
        return false;
    }
    loaders_.insert(record.id, loader);
    extensions_.insert(record.id, extension);
    return true;
}

bool PluginManagerWindow::loadExtensionWithDependencies(const PluginRecord& record, QString* error, QSet<QString>& visiting) {
    if (loaders_.contains(record.id) || record.binary.isEmpty()) return true;
    if (visiting.contains(record.id)) {
        if (error) *error = QStringLiteral("Plugin dependency cycle detected at '%1'.").arg(record.id);
        return false;
    }
    visiting.insert(record.id);
    for (const auto& dependencyId : record.dependencies) {
        const PluginRecord* dependency = nullptr;
        for (const auto& candidate : records_) if (candidate.id == dependencyId) { dependency = &candidate; break; }
        if (!dependency || !dependency->available) {
            if (error) *error = QStringLiteral("Required plugin dependency '%1' is not installed or available.").arg(dependencyId);
            visiting.remove(record.id);
            return false;
        }
        if (!dependency->enabled) {
            if (error) *error = QStringLiteral("Required plugin dependency '%1' is disabled. Enable it before enabling '%2'.").arg(dependencyId, record.id);
            visiting.remove(record.id);
            return false;
        }
        if (!dependency->builtIn && !loadExtensionWithDependencies(*dependency, error, visiting)) {
            visiting.remove(record.id);
            return false;
        }
    }
    visiting.remove(record.id);
    return loadExtension(record, error);
}

bool PluginManagerWindow::hasInstalledDependents(const QString& id) const {
    for (const auto& candidate : records_) if (candidate.id != id && candidate.dependencies.contains(id)) return true;
    return false;
}

bool PluginManagerWindow::hasEnabledDependents(const QString& id) const {
    for (const auto& candidate : records_) {
        if (candidate.id != id && candidate.enabled && candidate.dependencies.contains(id)) return true;
    }
    return false;
}

void PluginManagerWindow::unloadExtension(const QString& id) noexcept {
    auto* extension = extensions_.take(id);
    if (extension) {
        try { extension->shutdown(); } catch (...) { /* A plugin must not block editor shutdown. */ }
    }
    auto* loader = loaders_.take(id);
    if (loader) {
        try { loader->unload(); } catch (...) { /* Never let a plugin destructor block editor shutdown. */ }
        loader->deleteLater();
    }
}

bool PluginManagerWindow::setPluginEnabled(const PluginRecord& record, bool enabled, QString* error) {
    if (!record.available) {
        if (error) *error = QStringLiteral("This built-in module is not present in the current editor build.");
        return false;
    }
    if (record.builtIn) {
#if !IRCRY_HAVE_VIRTUAL_GEOMETRY
        if (error) *error = QStringLiteral("Virtual Geometry is not compiled in. Configure ENABLE_VIRTUAL_GEOMETRY=ON and rebuild.");
        return false;
#endif
        QSettings().setValue(QStringLiteral("Extensions/%1/enabled").arg(record.id), enabled);
        // This is an editor availability flag; compiled code cannot be physically removed.
        core::CVarSystem::instance().setBool("editor_virtualGeometryEnabled", enabled);
        emit builtInFeatureChanged(record.id, enabled);
        return true;
    }
    if (enabled) {
        if (QCoreApplication::instance() && QCoreApplication::instance()->property("irrcry.safeMode").toBool()) {
            if (error) *error = QStringLiteral("Safe Mode blocks loading native editor extensions.");
            return false;
        }
        QSet<QString> visiting;
        if (!loadExtensionWithDependencies(record, error, visiting)) return false;
    } else {
        if (hasEnabledDependents(record.id)) {
            if (error) *error = QStringLiteral("This extension is required by another enabled extension. Disable its dependents first.");
            return false;
        }
        unloadExtension(record.id);
    }
    QSettings().setValue(QStringLiteral("Extensions/%1/enabled").arg(record.id), enabled);
    return true;
}

void PluginManagerWindow::toggleSelectedPlugin() {
    if (!pluginsTree_ || pluginsTree_->selectedItems().isEmpty()) return;
    const QString id = pluginsTree_->selectedItems().front()->data(0, kPluginIdRole).toString();
    for (const auto& record : records_) {
        if (record.id != id) continue;
        const bool enabling = !record.enabled;
        if (enabling && !record.binary.isEmpty() &&
            QMessageBox::warning(this, QStringLiteral("Load native editor extension?"),
                QStringLiteral("'%1' will execute native code inside IrrCry Editor. A faulty extension can crash the editor or corrupt project data. Only enable packages from sources you trust.\n\nContinue?").arg(record.name),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
            return;
        }
        QString error;
        if (!setPluginEnabled(record, enabling, &error)) {
            QMessageBox::warning(this, QStringLiteral("Extension state unchanged"), error);
        }
        refreshPlugins();
        return;
    }
}

void PluginManagerWindow::uninstallSelectedPlugin() {
    if (!pluginsTree_ || pluginsTree_->selectedItems().isEmpty()) return;
    const auto item = pluginsTree_->selectedItems().front();
    if (item->data(0, kPluginBuiltInRole).toBool()) return;
    const QString id = item->data(0, kPluginIdRole).toString();
    for (const auto& record : records_) {
        if (record.id != id || record.builtIn) continue;
        if (hasInstalledDependents(id)) {
            QMessageBox::warning(this, QStringLiteral("Uninstall blocked"), QStringLiteral("Another installed extension declares '%1' as a dependency. Remove or update those packages first.").arg(id));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("Uninstall extension"),
            QStringLiteral("Uninstall '%1'? Its installed package directory will be removed.").arg(record.name)) != QMessageBox::Yes) return;
        unloadExtension(id);
        const QString root = QFileInfo(pluginRoot()).canonicalFilePath();
        const QString directory = QFileInfo(record.directory).canonicalFilePath();
        if (root.isEmpty() || directory.isEmpty() || !directory.startsWith(root + QDir::separator())) {
            QMessageBox::critical(this, QStringLiteral("Uninstall blocked"), QStringLiteral("Package path is outside the managed extension directory."));
            return;
        }
        if (!QDir(directory).removeRecursively()) {
            QMessageBox::warning(this, QStringLiteral("Uninstall failed"), QStringLiteral("Could not remove the extension directory."));
            return;
        }
        QSettings().remove(QStringLiteral("Extensions/%1").arg(id));
        refreshPlugins();
        return;
    }
}

void PluginManagerWindow::refreshAssetDatabases() {
    if (!assetDatabaseList_) return;
    assetDatabaseList_->clear();
    QSettings settings;
    const QStringList paths = settings.value(QStringLiteral("AssetDatabases/paths")).toStringList();
    for (const QString& path : paths) {
        if (!path.isEmpty() && QDir(path).exists()) {
            auto* item = new QListWidgetItem(QFileInfo(path).fileName() + QStringLiteral("  —  ") + path, assetDatabaseList_);
            item->setData(Qt::UserRole, path);
        }
    }
    if (activateDatabaseButton_) activateDatabaseButton_->setEnabled(assetDatabaseList_->count() > 0);
}

void PluginManagerWindow::addAssetDatabase() {
    const QString path = QFileDialog::getExistingDirectory(this, QStringLiteral("Add asset database folder"));
    if (path.isEmpty()) return;
    QSettings settings;
    QStringList paths = settings.value(QStringLiteral("AssetDatabases/paths")).toStringList();
    const QString normalized = QDir(path).absolutePath();
    if (!paths.contains(normalized)) paths.push_back(normalized);
    settings.setValue(QStringLiteral("AssetDatabases/paths"), paths);
    refreshAssetDatabases();
}

void PluginManagerWindow::removeAssetDatabase() {
    if (!assetDatabaseList_ || !assetDatabaseList_->currentItem()) return;
    const QString removePath = assetDatabaseList_->currentItem()->data(Qt::UserRole).toString();
    QSettings settings;
    QStringList paths = settings.value(QStringLiteral("AssetDatabases/paths")).toStringList();
    paths.removeAll(removePath);
    settings.setValue(QStringLiteral("AssetDatabases/paths"), paths);
    refreshAssetDatabases();
}

void PluginManagerWindow::activateAssetDatabase() {
    if (!assetDatabaseList_ || !assetDatabaseList_->currentItem()) return;
    const QString path = assetDatabaseList_->currentItem()->data(Qt::UserRole).toString();
    if (QDir(path).exists()) emit assetDatabaseActivated(path);
}

} // namespace irrcry::editor
