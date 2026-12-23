#include "editor/AssetBrowserDock.h"
#include "editor/AssetCreationDialog.h"
#include "editor/EditorIconCatalog.h"
#include "core/Logger.h"
#include "assets/AssetDatabase.h"
#include "core/Utf8Path.h"
#if IRRCRY_ENABLE_SHADER_HOT_TIERING
#include "shader_lang/tiers/ShaderWarmupService.h"
#include "shader_lang/tiers/WarmupManifest.h"
#endif

#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QDrag>
#include <QMimeData>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListView>
#include <QSize>
#include <QPointer>
#include <QStringList>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <map>
#include <optional>
#include <string>

namespace irrcry::editor {
namespace {

class AssetDragList final : public QListWidget {
public:
    using QListWidget::QListWidget;
protected:
    void startDrag(Qt::DropActions supportedActions) override {
        auto* item = currentItem();
        if (!item || item->flags() == Qt::NoItemFlags) return;
        auto* mime = new QMimeData;
        const QString path = item->data(Qt::UserRole).toString();
        const QString tag = item->data(Qt::UserRole + 1).toString();
        const QString name = item->data(Qt::UserRole + 2).toString();
        const QString guid = item->data(Qt::UserRole + 3).toString();
        if (path.isEmpty() || guid.isEmpty()) { delete mime; return; }
        const QString absolutePath = QFileInfo(path).absoluteFilePath();
        QJsonObject payload;
        payload.insert(QStringLiteral("schemaVersion"), 1);
        payload.insert(QStringLiteral("guid"), guid);
        payload.insert(QStringLiteral("guidSource"), QStringLiteral("asset-registry"));
        payload.insert(QStringLiteral("type"), tag);
        payload.insert(QStringLiteral("path"), absolutePath);
        payload.insert(QStringLiteral("pluginId"), QString());
        payload.insert(QStringLiteral("name"), name);
        mime->setData("application/x-engine-asset", QJsonDocument(payload).toJson(QJsonDocument::Compact));
        // Temporary compatibility for older external tools; the viewport consumes
        // the canonical JSON payload first.
        mime->setData("application/x-irrcry-asset", (absolutePath + QLatin1Char('\n') + tag + QLatin1Char('\n') + name).toUtf8());
        mime->setText(absolutePath);
        auto* drag = new QDrag(this);
        drag->setMimeData(mime);
        drag->exec(supportedActions, Qt::CopyAction);
    }
};
}

AssetBrowserDock::AssetBrowserDock(QWidget* parent)
    : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);

    auto* topRow = new QHBoxLayout();
    m_rootLabel = new QLabel(this);
    m_browseButton = new QPushButton(this);
    m_newAssetButton = new QPushButton(this);
    m_rcButton = new QPushButton(this);
    icons::applyButtonIcon(m_browseButton, QStringLiteral("open_folder"), QStringLiteral("Choose asset root folder"), 16);
    icons::applyButtonIcon(m_newAssetButton, QStringLiteral("add"), QStringLiteral("Create or import a new asset"), 16);
    icons::applyButtonIcon(m_rcButton, QStringLiteral("build"), QStringLiteral("Cook / Verify asset containers"), 16);
    m_browseButton->setMinimumHeight(30);
    m_newAssetButton->setMinimumHeight(30);
    m_rcButton->setMinimumHeight(30);
    m_rcButton->setToolTip(QStringLiteral("Cook a source asset into .easset or verify an existing .easset/.epak using IrrCry Asset Pipeline"));
    connect(m_browseButton, &QPushButton::clicked, this, &AssetBrowserDock::onBrowseRootClicked);
    connect(m_newAssetButton, &QPushButton::clicked, this, &AssetBrowserDock::onCreateAssetClicked);
    connect(m_rcButton, &QPushButton::clicked, this, &AssetBrowserDock::onRunResourceCompilerClicked);

    topRow->addWidget(m_rootLabel, 1);
    topRow->addWidget(m_newAssetButton);
    topRow->addWidget(m_browseButton);
    topRow->addWidget(m_rcButton);
    layout->addLayout(topRow);

    auto* filterRow = new QHBoxLayout();
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search assets (meshes, graphs, prefabs, levels)..."));
    m_typeFilter = new QComboBox(this);
    m_typeFilter->addItems({
        QStringLiteral("All Assets"),
        QStringLiteral("Meshes (.obj/.3ds/.x/.b3d/.irrmesh)"),
        QStringLiteral("FlowGraphs (.xml/.egraph)"),
        QStringLiteral("Materials (.emat)"),
        QStringLiteral("Shaders (.eshader)"),
        QStringLiteral("Prefabs (.prefab/.eprefab)"),
        QStringLiteral("Levels (.elevel/.elbin; legacy .crylevel/.scene)"),
        QStringLiteral("Asset Containers (.easset/.epak)"),
        QStringLiteral("Textures (.png/.jpg/.dds/.tga)"),
        QStringLiteral("Audio (.wav/.ogg/.mp3/.flac)"),
        QStringLiteral("Fonts (.ttf/.otf)"),
        QStringLiteral("Input Maps (*.inputmap.json)"),
        QStringLiteral("Runtime UI (*.uilayout.json)"),
        QStringLiteral("Graph Classes (.eclass)"),
        QStringLiteral("Lua Scripts (.lua/.elua)"),
        QStringLiteral("Animated Sprite Frames (.spriteframes)"),
        QStringLiteral("Other Source Files"),
        QStringLiteral("Material Instances (.ematinst)"),
        QStringLiteral("Authoring Documents (*.emesh.json, *.eterrain.json, *.evegetation.json, *.ematdoc.json, *.eparticle.json, *.ebtree.json, *.esmartworld.json, *.euqshistory.json, *.edrs.json, *.eschematyc.json, *.efacerig.json, *.emannequin.json, *.eace.json)")
    });
    const QStringList filterIcons{
        QStringLiteral("project_file"), QStringLiteral("wireframe_mesh"), QStringLiteral("flow_graph"),
        QStringLiteral("material_graph"), QStringLiteral("shader_compile"), QStringLiteral("prefab_asset"),
        QStringLiteral("level_scene"), QStringLiteral("asset_folder"), QStringLiteral("texture_albedo"),
        QStringLiteral("audio"), QStringLiteral("script_file"), QStringLiteral("game_variable"),
        QStringLiteral("layout_grid"), QStringLiteral("behavior_tree"), QStringLiteral("script_code"),
        QStringLiteral("animation_clip"), QStringLiteral("project_file"), QStringLiteral("material_asset"),
        QStringLiteral("material_graph")
    };
    for (int i = 0; i < filterIcons.size() && i < m_typeFilter->count(); ++i)
        m_typeFilter->setItemIcon(i, icons::get(filterIcons.at(i)));
    connect(m_searchEdit, &QLineEdit::textChanged, this, &AssetBrowserDock::onFilterChanged);
    connect(m_typeFilter, qOverload<int>(&QComboBox::currentIndexChanged), this, &AssetBrowserDock::onFilterChanged);
    filterRow->addWidget(m_searchEdit, 1);
    filterRow->addWidget(m_typeFilter);
    layout->addLayout(filterRow);

    m_assetList = new AssetDragList(this);
    m_assetList->setDragEnabled(true);
    m_assetList->setViewMode(QListView::IconMode);
    m_assetList->setFlow(QListView::LeftToRight);
    m_assetList->setWrapping(true);
    m_assetList->setResizeMode(QListView::Adjust);
    m_assetList->setMovement(QListView::Static);
    m_assetList->setIconSize(QSize(48, 48));
    m_assetList->setGridSize(QSize(112, 82));
    m_assetList->setWordWrap(true);
    m_assetList->setTextElideMode(Qt::ElideMiddle);
    connect(m_assetList, &QListWidget::itemDoubleClicked, this, &AssetBrowserDock::onItemDoubleClicked);
    connect(m_assetList, &QListWidget::currentItemChanged, this, &AssetBrowserDock::onCurrentAssetChanged);
    layout->addWidget(m_assetList, 1);

    // Default to workspace root or assets folder if present
    QDir dir(QCoreApplication::applicationDirPath());
    if (QDir(dir.filePath(QStringLiteral("assets"))).exists()) {
        setRootPath(dir.filePath(QStringLiteral("assets")));
    } else {
        setRootPath(QDir::currentPath());
    }
}

AssetBrowserDock::~AssetBrowserDock() {
    if (m_alive) {
        *m_alive = false;
    }
    for (QProcess* proc : findChildren<QProcess*>()) {
        if (proc == nullptr) continue;
        proc->disconnect(this);
        proc->disconnect();
        if (proc->state() != QProcess::NotRunning) {
            proc->kill();
            proc->waitForFinished(500);
        }
    }
}

void AssetBrowserDock::setShaderTargetId(const QString& targetId) {
    const QString normalized = (targetId == QStringLiteral("legacy_gl21") ||
                                targetId == QStringLiteral("kepler_gl33") ||
                                targetId == QStringLiteral("nvidia_kepler_gl33"))
        ? targetId : QStringLiteral("nvidia_kepler_gl33");
    if (m_shaderTargetId == normalized) return;
    m_shaderTargetId = normalized;
    m_lastWarmupKey.clear();
    if (!m_rootPath.isEmpty()) runShaderWarmup();
}

void AssetBrowserDock::setRootPath(const QString& path) {
    m_rootPath = QDir(path).absolutePath();
    m_assetDatabase = std::make_unique<assets::AssetDatabase>(core::pathFromUtf8(m_rootPath.toUtf8().toStdString()));
    assets::AssetDatabaseDiagnostic databaseDiagnostic;
    if (!m_assetDatabase->open(&databaseDiagnostic) || !m_assetDatabase->refresh(&databaseDiagnostic)) {
        core::Logger::instance().error("Asset Browser GUID database: " + databaseDiagnostic.message);
        m_assetDatabase.reset();
    }
    if (m_rootLabel != nullptr) {
        m_rootLabel->setText(QStringLiteral("Root: %1").arg(m_rootPath));
    }
#if IRRCRY_ENABLE_SHADER_HOT_TIERING
    // The warmup cache lives beside the assets; a different root must not reuse it.
    m_warmupService.reset();
    m_lastWarmupKey.clear();
#endif
    refreshAssets();
}

void AssetBrowserDock::onBrowseRootClicked() {
    const QPointer<AssetBrowserDock> self(this);
    const QString chosen = QFileDialog::getExistingDirectory(this, QStringLiteral("Select Asset Root"), m_rootPath);
    if (!self || chosen.isEmpty()) {
        return;
    }
    self->setRootPath(chosen);
}

void AssetBrowserDock::requestCreateAsset() {
    onCreateAssetClicked();
}

void AssetBrowserDock::onCreateAssetClicked() {
    if (m_rootPath.isEmpty() || !QDir(m_rootPath).exists()) {
        const QString root = QFileDialog::getExistingDirectory(
            this, QStringLiteral("Choose Project Asset Root"), QDir::currentPath());
        if (root.isEmpty()) return;
        setRootPath(root);
    }
    AssetCreationDialog dialog(m_rootPath, this);
    if (dialog.exec() != QDialog::Accepted || dialog.createdPath().isEmpty()) return;
    if (m_typeFilter != nullptr) m_typeFilter->setCurrentIndex(0);
    refreshAssets();
    const QString createdPath = dialog.createdPath();
    for (int i = 0; m_assetList != nullptr && i < m_assetList->count(); ++i) {
        auto* item = m_assetList->item(i);
        if (item != nullptr && item->data(Qt::UserRole).toString() == createdPath) {
            m_assetList->setCurrentItem(item);
            m_assetList->scrollToItem(item);
            break;
        }
    }
    emit assetCreated(createdPath, dialog.createdTag());
    core::Logger::instance().info("Created asset: " + createdPath.toStdString());
}

void AssetBrowserDock::onCurrentAssetChanged(QListWidgetItem* current, QListWidgetItem*) {
    if (current == nullptr) return;
    const QString path = current->data(Qt::UserRole).toString();
    const QString tag = current->data(Qt::UserRole + 1).toString();
    if (!path.isEmpty()) emit assetSelected(path, tag);
}

void AssetBrowserDock::onFilterChanged() {
    refreshAssets();
}

void AssetBrowserDock::refreshAssets() {
    if (m_assetList == nullptr) return;
    m_assetList->clear();
#if IRRCRY_ENABLE_SHADER_HOT_TIERING
    m_warmupShaderFiles.clear();
#endif
    if (m_rootPath.isEmpty()) return;

    const QString search = m_searchEdit != nullptr ? m_searchEdit->text().trimmed().toLower() : QString();
    const int filterIdx = m_typeFilter != nullptr ? m_typeFilter->currentIndex() : 0;
    const QDir rootDir(m_rootPath);
    if (m_assetDatabase) {
        assets::AssetDatabaseDiagnostic diagnostic;
        if (!m_assetDatabase->refresh(&diagnostic))
            core::Logger::instance().error("Asset Browser GUID database refresh failed: " + diagnostic.message);
    }

    QDirIterator it(m_rootPath, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString filePath = it.next();
        const QFileInfo fi(filePath);
        const QString ext = fi.suffix().toLower();
        const QString fileNameLower = fi.fileName().toLower();
        if (fileNameLower.endsWith(QStringLiteral(".import.json")) ||
            fileNameLower.endsWith(QStringLiteral(".eproj")) ||
            fileNameLower.endsWith(QStringLiteral(".lock")) ||
            fileNameLower.endsWith(QStringLiteral(".tmp")) ||
            fileNameLower.endsWith(QStringLiteral(".bak")) ||
            fileNameLower == QStringLiteral("latest-crash.txt")) continue;
        const QString rel = rootDir.relativeFilePath(filePath);
        if (rel.startsWith(QStringLiteral(".irrcry/"), Qt::CaseInsensitive) ||
            rel.startsWith(QStringLiteral(".irrcry-pipeline/"), Qt::CaseInsensitive) ||
            rel.startsWith(QStringLiteral(".irrcry_cooked/"), Qt::CaseInsensitive) ||
            rel.startsWith(QStringLiteral(".shadercache/"), Qt::CaseInsensitive) ||
            rel.startsWith(QStringLiteral(".autosave/"), Qt::CaseInsensitive)) continue;
#if IRRCRY_ENABLE_SHADER_HOT_TIERING
        // Warmup collection is independent of search/filter so that typing in the
        // search box never narrows or invalidates the driver cache.
        if (ext == "eshader") m_warmupShaderFiles.push_back(rel);
#endif

        QString tag;
        int category = 0;
        const bool isAuthoringDocument =
            fileNameLower.endsWith(QStringLiteral(".emesh.json")) ||
            fileNameLower.endsWith(QStringLiteral(".eterrain.json")) ||
            fileNameLower.endsWith(QStringLiteral(".evegetation.json")) ||
            fileNameLower.endsWith(QStringLiteral(".ematdoc.json")) ||
            fileNameLower.endsWith(QStringLiteral(".eparticle.json")) ||
            fileNameLower.endsWith(QStringLiteral(".ebtree.json")) ||
            fileNameLower.endsWith(QStringLiteral(".esmartworld.json")) ||
            fileNameLower.endsWith(QStringLiteral(".euqshistory.json")) ||
            fileNameLower.endsWith(QStringLiteral(".edrs.json")) ||
            fileNameLower.endsWith(QStringLiteral(".eschematyc.json")) ||
            fileNameLower.endsWith(QStringLiteral(".efacerig.json")) ||
            fileNameLower.endsWith(QStringLiteral(".emannequin.json")) ||
            fileNameLower.endsWith(QStringLiteral(".eace.json"));
        if (isAuthoringDocument) {
            tag = QStringLiteral("Authoring Document"); category = 18;
        } else if (ext == "obj" || ext == "3ds" || ext == "x" || ext == "b3d" || ext == "ms3d" || ext == "fbx" || ext == "irrmesh") {
            tag = QStringLiteral("Mesh"); category = 1;
        } else if (ext == "xml" || ext == "egraph") {
            tag = QStringLiteral("Graph"); category = 2;
        } else if (ext == "emat") {
            tag = QStringLiteral("Material"); category = 3;
        } else if (ext == "ematinst") {
            tag = QStringLiteral("Material Instance"); category = 17;
        } else if (ext == "eshader") {
            tag = QStringLiteral("Shader"); category = 4;
        } else if (ext == "prefab") {
            tag = QStringLiteral("Legacy Prefab"); category = 5;
        } else if (ext == "eprefab") {
            tag = QStringLiteral("Prefab Asset"); category = 5;
        } else if (ext == "crylevel" || ext == "scene" || ext == "elevel" || ext == "elbin") {
            tag = QStringLiteral("Level"); category = 6;
        } else if (ext == "tscn") {
            tag = QStringLiteral("2D Scene"); category = 6;
        } else if (ext == "easset" || ext == "epak") {
            tag = QStringLiteral("Container"); category = 7;
        } else if (ext == "eclass") {
            tag = QStringLiteral("Graph Class"); category = 13;
        } else if (ext == "lua" || ext == "elua") {
            tag = QStringLiteral("Lua Script"); category = 14;
        } else if (ext == "elbin") {
            tag = QStringLiteral("Cooked Level"); category = 6;
        } else if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "dds" || ext == "tga" ||
                   ext == "bmp" || ext == "tif" || ext == "tiff") {
            tag = QStringLiteral("Texture"); category = 8;
        } else if (ext == "wav" || ext == "ogg" || ext == "mp3" || ext == "flac") {
            tag = QStringLiteral("Audio"); category = 9;
        } else if (ext == "ttf" || ext == "otf") {
            tag = QStringLiteral("Font"); category = 10;
        } else if (fi.fileName().endsWith(QStringLiteral(".inputmap.json"))) {
            tag = QStringLiteral("Input Map"); category = 11;
        } else if (fi.fileName().endsWith(QStringLiteral(".uilayout.json"))) {
            tag = QStringLiteral("Runtime UI"); category = 12;
        } else if (ext == "spriteframes") {
            tag = QStringLiteral("Sprite Frames"); category = 15;
        } else {
            tag = QStringLiteral("Raw File"); category = 16;
        }
        if (filterIdx != 0 && filterIdx != category) continue;

        if (!search.isEmpty() && !rel.toLower().contains(search)) {
            continue;
        }

        auto* item = new QListWidgetItem(fi.fileName(), m_assetList);
        item->setIcon(icons::get(icons::assetTypeIcon(tag)));
        item->setTextAlignment(Qt::AlignHCenter);
        item->setToolTip(QStringLiteral("%1\n%2").arg(tag, rel));
        item->setData(Qt::UserRole, filePath);
        item->setData(Qt::UserRole + 1, tag);
        item->setData(Qt::UserRole + 2, fi.baseName());
        if (m_assetDatabase) {
            const auto guidRecord = m_assetDatabase->findByPath(rel.toUtf8().toStdString());
            if (guidRecord != nullptr) item->setData(Qt::UserRole + 3, QString::fromStdString(guidRecord->guid.toString()));
        }
    }

    if (m_assetList->count() == 0) {
        auto* hint = new QListWidgetItem(
            QStringLiteral("(No matching assets found — use New Asset… to create or import files)"),
            m_assetList
        );
        hint->setFlags(Qt::NoItemFlags);
    }
#if IRRCRY_ENABLE_SHADER_HOT_TIERING
    runShaderWarmup();
#endif
}

#if IRRCRY_ENABLE_SHADER_HOT_TIERING
void AssetBrowserDock::setDriverFingerprint(const QString& renderer, const QString& version) {
    if (m_driverRenderer == renderer && m_driverVersion == version) return;
    m_driverRenderer = renderer;
    m_driverVersion = version;
    m_lastWarmupKey.clear(); // Different GL driver generation: the cache must be rebuilt.
    if (!m_rootPath.isEmpty()) runShaderWarmup();
}

void AssetBrowserDock::runShaderWarmup() {
    if (m_warmupShaderFiles.empty()) return;
    QStringList sortedFiles;
    for (const auto& rel : m_warmupShaderFiles) sortedFiles << rel;
    sortedFiles.sort();
    const QString cacheKey = m_shaderTargetId + QLatin1Char('|') + m_driverRenderer + QLatin1Char('|') + m_driverVersion +
                            QLatin1Char('|') + sortedFiles.join(QLatin1Char(','));
    if (cacheKey == m_lastWarmupKey) return;
    m_lastWarmupKey = cacheKey;

    const QDir rootDir(m_rootPath);
    const QDir cacheDir(rootDir.filePath(QStringLiteral(".shadercache")));
    if (!m_warmupService) {
        m_warmupService = std::make_unique<shader::tiers::ShaderWarmupService>(
            shader::tiers::TierVariantCompiler{}, cacheDir.absolutePath().toUtf8().toStdString());
    }
    shader::tiers::DriverFingerprint driver{m_driverRenderer.toStdString(), m_driverVersion.toStdString()};
    std::map<std::string, std::string> loadedSources;
    auto loader = [&loadedSources, &rootDir](const std::string& assetPath, std::string& error)
        -> std::optional<std::string> {
        if (const auto cached = loadedSources.find(assetPath); cached != loadedSources.end()) return cached->second;
        QFile file(rootDir.filePath(QString::fromStdString(assetPath)));
        if (!file.open(QIODevice::ReadOnly)) { error = "cannot open shader asset"; return std::nullopt; }
        auto text = QString::fromUtf8(file.readAll()).toStdString();
        loadedSources.emplace(assetPath, text);
        return text;
    };

    // A hand-authored shader_warmup.txt in the asset root limits warmup to the listed
    // variants; without it every discovered .eshader warms all three tiers.
    const auto warmupTarget = m_shaderTargetId == QStringLiteral("legacy_gl21") ? shader::Target::LegacyGL21 :
        (m_shaderTargetId == QStringLiteral("nvidia_kepler_gl33") ? shader::Target::KeplerGL33Nvidia : shader::Target::KeplerGL33);
    shader::tiers::WarmupStats stats;
    std::string warmupError;
    const QString manifestPath = rootDir.filePath(QStringLiteral("shader_warmup.txt"));
    if (QFile::exists(manifestPath)) {
        shader::tiers::WarmupManifest manifest;
        QFile manifestFile(manifestPath);
        if (manifestFile.open(QIODevice::ReadOnly) &&
            manifest.parse(manifestFile.readAll().toStdString(), &warmupError)) {
            stats = m_warmupService->warmup(manifest, warmupTarget, driver, loader, &warmupError);
        } else {
            core::Logger::instance().warn("Shader warmup manifest ignored: " + warmupError);
            warmupError.clear();
        }
    }
    if (stats.entries == 0 && stats.failed == 0) {
        std::vector<std::string> assetPaths;
        assetPaths.reserve(sortedFiles.size());
        for (const auto& rel : sortedFiles) assetPaths.push_back(rel.toStdString());
        stats = m_warmupService->warmupAll(assetPaths, warmupTarget, driver, loader, nullptr, &warmupError);
    }
    const auto summary = QStringLiteral("Shader warmup [%1] (%2): compiled %3, reused %4, failed %5")
        .arg(m_shaderTargetId, cacheDir.absolutePath())
        .arg(static_cast<int>(stats.compiled))
        .arg(static_cast<int>(stats.reused))
        .arg(static_cast<int>(stats.failed));
    if (stats.failed > 0)
        core::Logger::instance().warn(summary.toStdString() + " — " + stats.firstError);
    else
        core::Logger::instance().info(summary.toStdString());
    emit shaderWarmupCompleted(static_cast<int>(stats.compiled), static_cast<int>(stats.reused),
                               static_cast<int>(stats.failed));
}
#endif

void AssetBrowserDock::onItemDoubleClicked(QListWidgetItem* item) {
    if (item == nullptr || m_assetList == nullptr) return;
    m_assetList->setCurrentItem(item);
    const QString path = item->data(Qt::UserRole).toString();
    const QString tag = item->data(Qt::UserRole + 1).toString();
    const QString base = item->data(Qt::UserRole + 2).toString();
    if (path.isEmpty()) return;

    if (tag == "Mesh") {
        emit spawnMeshAssetRequested(path, base);
    } else if (tag == "Graph") {
        emit openFlowGraphRequested(path);
    } else if (tag == "Legacy Prefab") {
        emit instantiatePrefabRequested(path);
    } else if (tag == "Prefab Asset") {
        emit openPrefabAssetRequested(path);
    } else if (tag == "Level" || tag == "Cooked Level") {
        emit openLevelRequested(path);
    } else if (tag == "2D Scene") {
        emit open2DSceneRequested(path);
    } else if (tag == "Graph Class") {
        emit openScriptClassRequested(path);
    } else if (tag == "Lua Script") {
        emit openLuaScriptRequested(path);
    } else if (tag == "Material") {
        emit openMaterialRequested(path);
    } else if (tag == "Shader") {
        emit openShaderRequested(path);
    } else if (tag == "Authoring Document") {
        emit openAuthoringDocumentRequested(path);
    } else if (tag == "Container") {
        onRunResourceCompilerClicked();
    } else if (tag == "Audio" || tag == "Font" || tag == "Input Map" || tag == "Runtime UI" ||
               tag == "Sprite Frames" || tag == "Texture" || tag == "Raw File" || tag == "Material Instance") {
        emit assetSelected(path, tag);
        core::Logger::instance().info("[Asset Browser] Selected asset is available to compatible editor docks; use Cook / Verify to create an .easset container.");
    }
}

void AssetBrowserDock::onRunResourceCompilerClicked() {
    if (m_assetList == nullptr) return;
    auto* cur = m_assetList->currentItem();
    if (cur == nullptr || cur->data(Qt::UserRole).toString().isEmpty()) {
        core::Logger::instance().info("[Asset Pipeline] Select an asset to cook or verify.");
        return;
    }

    const QString inputPath = cur->data(Qt::UserRole).toString();
    const QFileInfo input(inputPath);
    const QString ext = input.suffix().toLower();
    const auto toolPathFor = [](QString baseName) {
#ifdef Q_OS_WIN
        baseName += QStringLiteral(".exe");
#endif
        return QDir(QCoreApplication::applicationDirPath()).filePath(baseName);
    };
    QString toolPath;
    QStringList arguments;
    const bool isMaterialSource = ext == QStringLiteral("emat") || ext == QStringLiteral("eshader");
    const bool isGraphSource = ext == QStringLiteral("xml") || ext == QStringLiteral("egraph");
    const QString relative = QDir(m_rootPath).relativeFilePath(inputPath);
    QString cookedPath = QDir(m_rootPath).filePath(QStringLiteral(".irrcry_cooked/") + relative);

    if (ext == QStringLiteral("easset") || ext == QStringLiteral("epak")) {
        toolPath = toolPathFor(QStringLiteral("irrcry-asset-pipeline"));
        arguments << QStringLiteral("verify") << inputPath;
    } else if (isMaterialSource) {
        toolPath = toolPathFor(QStringLiteral("irrcry-material-compiler"));
        cookedPath += QStringLiteral(".easset");
        arguments << inputPath << cookedPath << m_shaderTargetId;
    } else if (isGraphSource) {
        toolPath = toolPathFor(QStringLiteral("irrcry-graph-compiler"));
        cookedPath += QStringLiteral(".icgr");
        arguments << inputPath << cookedPath;
    } else {
        toolPath = toolPathFor(QStringLiteral("irrcry-asset-pipeline"));
        cookedPath += QStringLiteral(".easset");
        QString assetType = QStringLiteral("raw");
        if (ext == QStringLiteral("obj") || ext == QStringLiteral("3ds") || ext == QStringLiteral("fbx") ||
            ext == QStringLiteral("x") || ext == QStringLiteral("irrmesh") || ext == QStringLiteral("b3d") ||
            ext == QStringLiteral("ms3d")) assetType = QStringLiteral("mesh");
        else if (ext == QStringLiteral("png") || ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg") ||
                 ext == QStringLiteral("dds") || ext == QStringLiteral("tga") || ext == QStringLiteral("bmp") ||
                 ext == QStringLiteral("tif") || ext == QStringLiteral("tiff")) assetType = QStringLiteral("texture");
        else if (ext == QStringLiteral("wav") || ext == QStringLiteral("ogg") || ext == QStringLiteral("mp3") || ext == QStringLiteral("flac")) assetType = QStringLiteral("audio");
        else if (ext == QStringLiteral("prefab") || ext == QStringLiteral("eprefab")) assetType = QStringLiteral("prefab");
        else if (ext == QStringLiteral("scene") || ext == QStringLiteral("elevel") || ext == QStringLiteral("elbin") || ext == QStringLiteral("crylevel")) assetType = QStringLiteral("scene");
        else if (ext == QStringLiteral("ttf") || ext == QStringLiteral("otf")) assetType = QStringLiteral("font");
        else if (input.fileName().endsWith(QStringLiteral(".inputmap.json"))) assetType = QStringLiteral("input");
        else if (input.fileName().endsWith(QStringLiteral(".uilayout.json"))) assetType = QStringLiteral("ui");
        else if (ext == QStringLiteral("spriteframes")) assetType = QStringLiteral("animation");
        else if (ext == QStringLiteral("ematinst")) assetType = QStringLiteral("materialinstance");
        if (ext == QStringLiteral("eprefab")) cookedPath += QStringLiteral(".easset");
        const QString assetGuid = QStringLiteral("asset:") + QDir(m_rootPath).relativeFilePath(inputPath);
        arguments << QStringLiteral("create") << inputPath << cookedPath << assetType << assetGuid;
        const QString importSettings = inputPath + QStringLiteral(".import.json");
        if (QFileInfo::exists(importSettings)) arguments << importSettings;
    }
    if (!QFileInfo::exists(toolPath)) {
        core::Logger::instance().error("[Asset Pipeline] Required tool not found beside editor: " + toolPath.toUtf8().toStdString());
        return;
    }
    const bool verifiesExisting = ext == QStringLiteral("easset") || ext == QStringLiteral("epak");
    if (!verifiesExisting && !QDir().mkpath(QFileInfo(cookedPath).absolutePath())) {
        core::Logger::instance().error("[Asset Pipeline] Cannot create cooked asset directory.");
        return;
    }

    auto* process = new QProcess(this);
    process->setProgram(toolPath);
    process->setArguments(arguments);
    process->setWorkingDirectory(m_rootPath);
    if (m_rcButton != nullptr) {
        m_rcButton->setEnabled(false);
        m_rcButton->setText(QStringLiteral("Processing…"));
    }
    const QPointer<AssetBrowserDock> self(this);
    const QPointer<QProcess> proc(process);
    const auto alive = m_alive;
    connect(process, &QProcess::readyReadStandardOutput, this, [alive, proc] {
        if (!alive || !*alive || !proc) return;
        const QByteArray output = proc->readAllStandardOutput();
        if (!output.isEmpty()) core::Logger::instance().info(QString::fromUtf8(output).trimmed().toStdString());
    });
    connect(process, &QProcess::readyReadStandardError, this, [alive, proc] {
        if (!alive || !*alive || !proc) return;
        const QByteArray output = proc->readAllStandardError();
        if (!output.isEmpty()) core::Logger::instance().warn(QString::fromUtf8(output).trimmed().toStdString());
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [alive, self, proc, inputPath](int exitCode, QProcess::ExitStatus status) {
            if (!alive || !*alive || !self || !proc) return;
            if (status == QProcess::NormalExit && exitCode == 0) {
                core::Logger::instance().info("[Asset Pipeline] Cook/verify succeeded: " + inputPath.toUtf8().toStdString());
            } else {
                core::Logger::instance().error("[Asset Pipeline] Cook/verify failed for: " + inputPath.toUtf8().toStdString());
                const QByteArray error = proc->readAllStandardError();
                if (!error.isEmpty()) core::Logger::instance().error(QString::fromUtf8(error).toStdString());
            }
            if (self->m_rcButton != nullptr) {
                self->m_rcButton->setEnabled(true);
                self->m_rcButton->setText(QStringLiteral("Cook / Verify"));
            }
            proc->deleteLater();
        });
    connect(process, &QProcess::errorOccurred, this, [alive, self, proc](QProcess::ProcessError error) {
        if (!alive || !*alive || !self || !proc) return;
        if (error == QProcess::FailedToStart) {
            core::Logger::instance().error("[Asset Pipeline] Failed to start: " + proc->program().toStdString());
            if (self->m_rcButton != nullptr) {
                self->m_rcButton->setEnabled(true);
                self->m_rcButton->setText(QStringLiteral("Cook / Verify"));
            }
            proc->deleteLater();
        }
    });
    process->start();
}


} // namespace irrcry::editor
