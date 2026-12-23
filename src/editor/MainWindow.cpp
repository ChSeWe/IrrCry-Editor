#include "editor/MainWindow.h"
#include "core/Utf8Path.h"
#include "core/CVarSystem.h"
#include "core/Json.h"
#include "core/Logger.h"
#include "core/PluginSystem.h"
#include "editor/AssetBrowserDock.h"
#include "editor/EventDock.h"
#include "editor/ConsoleDock.h"
#include "editor/CreateObjectsDock.h"
#include "editor/AssetWorkbenchWindow.h"
#include "editor/EditorIconCatalog.h"
#include "editor/PluginManagerWindow.h"
#include "editor/GraphEditorWidget.h"
#include "editor/InspectorDock.h"
#include "editor/IrrViewportWidget.h"
#include "editor/OutlinerDock.h"
#include "editor/PhysicsInspectorPanel.h"
#include "editor/Rev6ToolsDock.h"
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
#include "editor/Scene2DDock.h"
#include "editor/Viewport2DWidget.h"
#endif
#include "editor/ScriptEditorDock.h"
#include "editor/SandboxFeatureCatalogDock.h"
#if IRCRY_EDITOR_HAS_AUTHORING
#include "editor/AuthoringSuiteDock.h"
#endif
#include "editor/TerrainEnvDock.h"
#include "editor/TrackViewDock.h"
#include "editor/UndoCommands.h"
#include "editor/UnityToolsDock.h"
#include "project/ProjectFile.h"

#if IRCRY_EDITOR_HAS_WORLD_TOOLS
#include "editor/WorldToolsDock.h"
#endif
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
#include "editor/DiagnosticsDock.h"
#endif
#if IRCRY_EDITOR_HAS_PREFABS
#include "editor/PrefabEditorDock.h"
#include "editor/IrrlichtPrefabSceneAdapter.h"
#endif

#include <QAction>
#include <QActionGroup>
#include <QHash>
#include <QSize>
#include <QSet>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QClipboard>
#include <QGuiApplication>
#include <QFile>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextCursor>
#include <QDesktopServices>
#include <QUrl>
#include <QKeySequence>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QPalette>
#include <QSettings>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTabWidget>
#include <QTimer>
#include <QVariantMap>
#include <QToolBar>
#include <QUndoStack>
#include <QUndoView>
#include <QApplication>
#include <QLineEdit>
#include <QInputDialog>
#include <QHeaderView>
#include <QAbstractItemView>
#include <QJsonParseError>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QTableWidgetItem>
#include <QTableWidget>
#include <QListWidgetItem>
#include <QListWidget>
#include <QKeySequenceEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDateTime>
#include <QFormLayout>
#include <QGroupBox>
#include <QProcess>
#include <QProgressDialog>
#include <QVBoxLayout>
#include <QDir>
#include <QSysInfo>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <unordered_set>
#include <cmath>
#include <filesystem>
#include <limits>
#include <algorithm>
#include <sstream>

namespace irrcry::editor {

namespace {
constexpr const char* kSettingsGroupWindow = "Workspace/IrrCryEditor_4_ConceptWorkspace";
constexpr const char* kSettingsKeyGeometry = "geometry";
constexpr const char* kSettingsKeyState    = "windowState";
} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , m_undoStack(new QUndoStack(this)) {
    icons::initialize();
    setObjectName(QStringLiteral("MainWindow"));
    setWindowTitle(QStringLiteral("IrrCry Editor — Game Development Workspace"));
    // Use the supplied IrrCry Editor brand mark as the native window icon.
    // Register multiple source sizes so Qt can select a crisp image for the
    // title bar, taskbar and high-DPI window surfaces instead of scaling a
    // single small bitmap.
    QIcon applicationIcon;
    for (const int iconSize : {16, 24, 32, 48, 64, 128, 256, 512}) {
        applicationIcon.addFile(
            QStringLiteral(":/irrcry/icons/irrcry_editor_logo_%1.png").arg(iconSize),
            QSize(iconSize, iconSize), QIcon::Normal, QIcon::Off);
    }
    setWindowIcon(applicationIcon);
    setMinimumSize(1280, 720);
    resize(1536, 960);

    setDockNestingEnabled(true);
    setDockOptions(
        QMainWindow::AllowNestedDocks |
        QMainWindow::AllowTabbedDocks |
        QMainWindow::GroupedDragging
    );
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);

    try {
        if (!QCoreApplication::instance()->property("irrcry.safeMode").toBool()) {
            core::PluginManager::instance().initializeAll();
        } else {
            core::Logger::instance().warn("Safe mode: third-party static editor plugins were not initialized.");
        }
    } catch (const std::exception& e) {
        core::Logger::instance().error(std::string("Static editor plugin initialization failed: ") + e.what());
    } catch (...) {
        core::Logger::instance().error("Static editor plugin initialization failed with an unknown exception.");
    }

    m_viewportModeTabs = new QTabWidget(this);
    m_viewportModeTabs->setObjectName(QStringLiteral("CentralViewportModeTabs"));

    m_viewport = new IrrViewportWidget(&m_sceneService, m_viewportModeTabs);
    m_viewport->setObjectName(QStringLiteral("CentralIrrViewport"));
    m_viewportModeTabs->addTab(m_viewport, icons::get(QStringLiteral("primitive_cube")), QStringLiteral("Perspective"));
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    m_viewport2D = new Viewport2DWidget(&m_sceneService, m_viewportModeTabs);
    m_viewport2D->setObjectName(QStringLiteral("CentralViewport2D"));
    m_viewportModeTabs->addTab(m_viewport2D, icons::get(QStringLiteral("sprite_2d")), QStringLiteral("2D Scene"));
#endif
    setCentralWidget(m_viewportModeTabs);

    setupDockWidgets();
    setupMenusAndToolbar();
    setupStatusBar();
    const QPointer<MainWindow> self(this);
    const auto alive = m_alive;

#if IRCRY_EDITOR_HAS_PREFABS
    if (m_prefabEditorWidget != nullptr) {
        connect(m_prefabEditorWidget, &PrefabEditorDock::instantiateRequested, this,
            [self, alive](const QString& assetPath) {
                if (!alive->load(std::memory_order_acquire) || !self) {
                    return;
                }
                self->instantiatePrefabUndoable(assetPath, {});
            });
    }
    if (m_assetBrowserWidget != nullptr) {
        connect(m_assetBrowserWidget, &AssetBrowserDock::openPrefabAssetRequested, this, [self](const QString& path) {
            if (!self) {
                return;
            }
            if (self->m_prefabEditorWidget != nullptr) {
                self->m_prefabEditorWidget->openAsset(path);
                if (self->m_prefabEditorDock != nullptr) {
                    self->m_prefabEditorDock->raise();
                }
            }
        });
    }
#endif
    std::filesystem::path crashReportPath;
    std::filesystem::path editorLogPath;
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    diagnostics::CrashMetadata crashMetadata;
    crashMetadata.application = "IrrCry Editor";
    crashMetadata.version = "1.1.0";
#ifdef NDEBUG
    crashMetadata.configuration = "Release";
#else
    crashMetadata.configuration = "Debug";
#endif
#if defined(_MSC_VER)
    crashMetadata.compiler = "MSVC " + std::to_string(_MSC_VER);
#elif defined(__clang__)
    crashMetadata.compiler = "Clang " __clang_version__;
#elif defined(__GNUC__)
    crashMetadata.compiler = "GCC " __VERSION__;
#endif
    const auto appDataDirectory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const auto reportDirectory = appDataDirectory + QStringLiteral("/crash-reports");
    const auto logDirectory = appDataDirectory + QStringLiteral("/logs");
    QDir().mkpath(reportDirectory);
    QDir().mkpath(logDirectory);
    crashReportPath = core::pathFromUtf8((reportDirectory + QStringLiteral("/latest-crash.txt")).toUtf8().toStdString());
    editorLogPath = core::pathFromUtf8((logDirectory + QStringLiteral("/irrcry-editor.log")).toUtf8().toStdString());
    m_editorLogStream = std::make_shared<std::ofstream>(editorLogPath, std::ios::binary | std::ios::app);
    m_editorLogMutex = std::make_shared<std::mutex>();
    if (m_editorLogStream && m_editorLogStream->is_open()) {
        const auto stream = m_editorLogStream;
        const auto logMutex = m_editorLogMutex;
        m_fileLogSinkId = core::Logger::instance().addSink([stream, logMutex](const core::LogEntry& entry) {
            if (!logMutex || !stream) {
                return;
            }
            std::lock_guard lock(*logMutex);
            if (!stream->is_open()) return;
            *stream << '[' << static_cast<unsigned>(entry.level) << "] " << entry.message << '\n';
            stream->flush();
        }, true);
    }
    crashMetadata.logFile = editorLogPath;
    crashMetadata.platform = diagnostics::CrashReporter::platformName();
    crashMetadata.cpu = QSysInfo::currentCpuArchitecture().toStdString();
    crashMetadata.graphicsDriver = "Irrlicht 1.8.5 (driver queried after viewport initialization)";
    m_crashReporter.setMetadata(std::move(crashMetadata));
    m_crashReporter.addBreadcrumb("Editor main window initialized");
    m_crashReporter.installPlatformCrashHandlers(crashReportPath, true);
    if (m_diagnosticsWidget != nullptr) m_diagnosticsWidget->setCrashReportPath(QString::fromUtf8(core::pathToUtf8(crashReportPath).c_str()));
#endif

    m_defaultGeometry = saveGeometry();
    m_defaultState = saveState();

    if (m_createObjectsWidget != nullptr) {
        connect(m_createObjectsWidget, &CreateObjectsDock::createEntityRequested, this,
            [this](int rawKind) {
                if (m_undoStack == nullptr || rawKind < static_cast<int>(engine::EntityKind::Empty) ||
                    rawKind > static_cast<int>(engine::EntityKind::MeshAsset)) return;
                const auto kind = static_cast<engine::EntityKind>(rawKind);
                const QString entityName = QStringLiteral("New %1").arg(QString::fromStdString(engine::toString(kind)));
                const auto layer = m_outlinerWidget != nullptr ? m_outlinerWidget->activeLayer() : m_sceneService.defaultLayerId();
                const QPointer<MainWindow> self(this);
                const auto alive = m_alive;
                m_undoStack->push(new CreateEntityCommand(
                    &m_sceneService, kind, entityName.toStdString(), layer, core::Transform{},
                    [self, alive]() {
                        if (alive->load(std::memory_order_acquire) && self) self->onSceneStructureChanged();
                    },
                    [self, alive](core::EntityId id) {
                        if (alive->load(std::memory_order_acquire) && self) self->onEntitySelected(id);
                    },
                    m_projectDeltaSink
                ));
            });
    }

    // Wire Viewport <-> Outliner <-> Inspector <-> TerrainEnv <-> TrackView <-> FlowGraph
    connect(m_viewport, &IrrViewportWidget::sceneInitialized, this, &MainWindow::onSceneInitialized);
    connect(m_viewport, &IrrViewportWidget::entityPicked, this, &MainWindow::onEntitySelected);
    connect(m_viewport, &IrrViewportWidget::entityPicked, this, [this](core::EntityId id) {
        if(m_levelEventRuntime) (void)m_levelEventRuntime->trigger("Interact",id.value,"viewport-pick");
    });
    connect(m_viewport, &IrrViewportWidget::entityLiveDragged, this, [this](core::EntityId id) {
        if (id == m_selectedEntity && m_inspectorWidget != nullptr) {
            m_inspectorWidget->refreshFromService();
        }
    });
    connect(m_viewport, &IrrViewportWidget::entityTransformCommitted, this,
        [this, self, alive](core::EntityId id, const core::Transform& oldTf, const core::Transform& newTf) {
            if (m_undoStack == nullptr) {
                return;
            }
            m_undoStack->push(new SetTransformCommand(
                &m_sceneService,
                id,
                oldTf,
                newTf,
                [self, alive](core::EntityId mutatedId) {
                    if (!alive->load(std::memory_order_acquire) || !self) {
                        return;
                    }
                    if (mutatedId == self->m_selectedEntity && self->m_inspectorWidget != nullptr) {
                        self->m_inspectorWidget->refreshFromService();
                    }
                },
                false,
                m_projectDeltaSink
            ));
        }
    );
    connect(m_viewport, &IrrViewportWidget::deleteSelectedRequested, this, &MainWindow::onDeleteSelectedRequested);
    connect(m_viewport, &IrrViewportWidget::gizmoModeRequested, this, &MainWindow::onGizmoModeSelected);
    connect(m_viewport, &IrrViewportWidget::statsUpdated, this, &MainWindow::onViewportStatsUpdated);
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    connect(m_viewport, &IrrViewportWidget::frameTimeUpdated, this, &MainWindow::onViewportFrameTimeUpdated);
    connect(m_viewport, &IrrViewportWidget::gpuTimingUpdated, this, &MainWindow::onViewportGpuTimingUpdated);
#endif
    connect(m_viewport, &IrrViewportWidget::cameraMoved, this, &MainWindow::onCameraMoved);
    connect(m_viewport, &IrrViewportWidget::viewportInitialized, this, [this, self, alive, editorLogPath](const QString& driverName) {
        if (!alive->load(std::memory_order_acquire) || !self) {
            return;
        }
        if (auto* sb = statusBar()) {
            sb->showMessage(QStringLiteral("Viewport active (%1)").arg(driverName), 4000);
        }
#if IRRCRY_ENABLE_SHADER_HOT_TIERING
        // The Rev. 10 shader warmup cache is keyed by GL driver; re-warm the asset
        // browser's .eshader tier variants once the real driver is known.
        if (m_assetBrowserWidget != nullptr) {
            m_assetBrowserWidget->setDriverFingerprint(driverName, driverName);
        }
#endif
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
        diagnostics::CrashMetadata metadata;
        metadata.application = "IrrCry Editor";
        metadata.version = "1.1.0";
        metadata.platform = diagnostics::CrashReporter::platformName();
        metadata.cpu = QSysInfo::currentCpuArchitecture().toStdString();
        metadata.gpu = driverName.toStdString();
        metadata.graphicsDriver = driverName.toStdString();
        metadata.logFile = editorLogPath;
#ifdef NDEBUG
        metadata.configuration = "Release";
#else
        metadata.configuration = "Debug";
#endif
#if defined(_MSC_VER)
        metadata.compiler = "MSVC " + std::to_string(_MSC_VER);
#elif defined(__clang__)
        metadata.compiler = "Clang " __clang_version__;
#elif defined(__GNUC__)
        metadata.compiler = "GCC " __VERSION__;
#endif
        m_crashReporter.setMetadata(std::move(metadata));
        m_crashReporter.addBreadcrumb("Irrlicht viewport initialized: " + driverName.toStdString());
#endif
    });

    if (m_outlinerWidget != nullptr) {
        connect(m_outlinerWidget, &OutlinerDock::entitySelected, this, &MainWindow::onEntitySelected);
        if (m_viewport != nullptr) {
            connect(m_outlinerWidget, &OutlinerDock::focusEntityRequested, m_viewport, &IrrViewportWidget::focusOnEntity);
        }
        connect(m_outlinerWidget, &OutlinerDock::sceneStructureChanged, this, &MainWindow::onSceneStructureChanged);
        connect(m_outlinerWidget, &OutlinerDock::entityMutated, this, &MainWindow::onEntityMutated);
    }

    if (m_inspectorWidget != nullptr) {
        connect(m_inspectorWidget, &InspectorDock::entityMutated, this, &MainWindow::onEntityMutated);
        // Material edits are journaled so crash recovery restores them.
        connect(m_inspectorWidget, &InspectorDock::materialChanged, this, [this](core::EntityId entityId) {
            if (const auto record = m_sceneService.getEntity(entityId))
                (void)appendProjectDelta(project::journal::makeMaterialRecord(
                    entityId.value, toJournalMaterial(record->material)));
        });
        connect(m_inspectorWidget, &InspectorDock::sceneStructureChanged, this, &MainWindow::onSceneStructureChanged);
        connect(m_inspectorWidget, &InspectorDock::entitySelected, this, &MainWindow::onEntitySelected);
    }

    if (m_terrainEnvWidget != nullptr) {
        connect(m_terrainEnvWidget, &TerrainEnvDock::terrainSculptModeChanged, this, [this](bool active) {
            if (m_viewport != nullptr && m_terrainEnvWidget != nullptr) {
                m_viewport->setTerrainSculptConfig(
                    active,
                    m_terrainEnvWidget->activeBrushMode(),
                    m_terrainEnvWidget->brushRadius(),
                    m_terrainEnvWidget->brushStrength()
                );
            }
        });
    }

    if (m_trackViewWidget != nullptr) {
        connect(m_trackViewWidget, &TrackViewDock::entityMutated, this, &MainWindow::onEntityMutated);
    }

#if IRRCRY_ENABLE_SHADER_HOT_TIERING
    if (m_assetBrowserWidget != nullptr) {
        connect(m_assetBrowserWidget, &AssetBrowserDock::shaderWarmupCompleted, this,
            [this](int compiled, int reused, int failed) {
                if (auto* sb = statusBar()) {
                    sb->showMessage(
                        QStringLiteral("Shader warmup: %1 compiled / %2 reused / %3 failed")
                            .arg(compiled).arg(reused).arg(failed), 5000);
                }
            });
    }
#endif

    if (m_assetBrowserWidget != nullptr) {
        connect(m_assetBrowserWidget, &AssetBrowserDock::spawnMeshAssetRequested, this,
            [this](const QString& filePath, const QString& assetName) {
                core::Transform tf;
                tf.position = {0.0f, 1.0f, 0.0f};
                const core::EntityId id = m_sceneService.createEntity(
                    engine::EntityKind::MeshAsset,
                    assetName.toStdString(),
                    m_sceneService.defaultLayerId(),
                    tf,
                    true,
                    {},
                    filePath.toUtf8().toStdString()
                );
                if (id.isValid()) {
                    // Direct (non-undoable) spawns journal their created state like the
                    // CreateEntityCommand does, so recovery can rebuild the entity.
                    if (const auto rec = m_sceneService.getEntity(id)) {
                        project::journal::EntitySnapshot snapshot;
                        snapshot.entityId = rec->id.value;
                        snapshot.kind = static_cast<std::uint32_t>(rec->kind);
                        snapshot.name = rec->name;
                        snapshot.layerId = rec->layerId.value;
                        snapshot.transform = rec->transform;
                        snapshot.visible = rec->visible;
                        snapshot.assetPath = rec->assetPath;
                        snapshot.groupName = rec->groupName;
                        (void)appendProjectDelta(project::journal::makeEntityCreateRecord(snapshot));
                    }
                    onSceneStructureChanged();
                    onEntitySelected(id);
                }
            }
        );
        connect(m_assetBrowserWidget, &AssetBrowserDock::assetSelected, this,
            [this](const QString& filePath, const QString& tag) {
                m_selectedAssetPath = filePath;
                if (m_assetWorkbenchWindow != nullptr) m_assetWorkbenchWindow->setAssetPath(filePath);
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
                if (m_scene2DWidget != nullptr) {
                    const QString root = m_assetBrowserWidget != nullptr ? m_assetBrowserWidget->rootPath() : QString();
                    m_scene2DWidget->setSelectedAsset(filePath, tag, root);
                }
#else
                Q_UNUSED(filePath);
                Q_UNUSED(tag);
#endif
            });
        connect(m_assetBrowserWidget, &AssetBrowserDock::assetCreated, this,
            [this](const QString& filePath, const QString& tag) {
                if (m_rev6ToolsWidget != nullptr && !m_rev6ToolsWidget->registerAssetFile(filePath, tag)) {
                    core::Logger::instance().warn("Asset created but not registered in an active project: " + filePath.toUtf8().toStdString());
                }
                if (tag == QStringLiteral("Graph Class")) {
                    addEClassToFlowGraph(filePath);
                    if (m_scriptEditorWidget != nullptr) {
                        m_scriptEditorWidget->openScriptClass(filePath);
                        if (m_scriptEditorDock != nullptr) { m_scriptEditorDock->show(); m_scriptEditorDock->raise(); m_scriptEditorDock->activateWindow(); }
                    }
                }
            });
        connect(m_assetBrowserWidget, &AssetBrowserDock::openFlowGraphRequested, this, [this](const QString& filePath) {
            if (m_graphEditorWidget != nullptr) {
                m_graphEditorWidget->loadXmlFile(filePath);
            }
            if (m_flowGraphDock != nullptr) {
                m_flowGraphDock->show();
                m_flowGraphDock->raise();
                m_flowGraphDock->activateWindow();
            }
        });
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
        connect(m_assetBrowserWidget, &AssetBrowserDock::openScriptClassRequested, this,
            [this](const QString& filePath) {
                addEClassToFlowGraph(filePath);
                if (m_scriptEditorWidget != nullptr) {
                    m_scriptEditorWidget->openScriptClass(filePath);
                    if (m_scriptEditorDock != nullptr) { m_scriptEditorDock->show(); m_scriptEditorDock->raise(); m_scriptEditorDock->activateWindow(); }
                }
            });
        connect(m_assetBrowserWidget, &AssetBrowserDock::openLuaScriptRequested, this,
            [this](const QString& filePath) {
                if (m_scriptEditorWidget != nullptr) {
                    m_scriptEditorWidget->openLuaFile(filePath);
                    if (m_scriptEditorDock != nullptr) { m_scriptEditorDock->show(); m_scriptEditorDock->raise(); m_scriptEditorDock->activateWindow(); }
                }
            });
#endif
        connect(m_assetBrowserWidget, &AssetBrowserDock::open2DSceneRequested, this, [this](const QString& filePath) {
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
            if (m_graphEditorWidget != nullptr) m_graphEditorWidget->stopSimulation();
            m_sceneService.scene2D().clear();
            std::string error;
            const auto rootNode = m_sceneService.scene2D().instantiateTscnFromFile(filePath.toUtf8().toStdString(), {}, {}, &error);
            if (rootNode.isValid()) {
                if (m_scene2DWidget != nullptr) {
                    m_scene2DWidget->rebuildTree();
                    m_scene2DWidget->setSelectedNode2D(rootNode);
                }
                if (m_viewport2D != nullptr) {
                    m_viewportModeTabs->setCurrentWidget(m_viewport2D);
                    m_viewport2D->update();
                }
            } else {
                QMessageBox::warning(this, QStringLiteral("Open 2D Scene Failed"), QString::fromStdString(error));
            }
#else
            Q_UNUSED(filePath);
            QMessageBox::information(this, QStringLiteral("2D Scene Editor Disabled"),
                QStringLiteral("This build was configured without the 2D Scene Editor."));
#endif
        });
        connect(m_assetBrowserWidget, &AssetBrowserDock::openLevelRequested, this, [this](const QString& filePath) {
            std::string err;
            if (m_sceneService.loadLevelFromFile(filePath.toUtf8().toStdString(), &err)) {
                if (m_undoStack != nullptr) m_undoStack->clear();
                onSceneInitialized();
                if (m_eventWidget) m_eventWidget->setEvents(m_sceneService.levelEvents());
        if (m_levelEventRuntime) { m_levelEventRuntime->setEvents(m_sceneService.levelEvents()); (void)m_levelEventRuntime->trigger("Auto",0,"level-open"); (void)m_levelEventRuntime->trigger("Parallel",0,"level-open"); }
            } else {
                core::Logger::instance().error(err);
            }
        });
        connect(m_assetBrowserWidget, &AssetBrowserDock::instantiatePrefabRequested, this, [this](const QString& filePath) {
            instantiatePrefabUndoable(filePath, {});
        });
        connect(m_assetBrowserWidget, &AssetBrowserDock::openMaterialRequested, this, [this](const QString& filePath) {
            if (m_rev6ToolsWidget != nullptr) m_rev6ToolsWidget->openMaterialFile(filePath);
            if (m_rev6ToolsDock != nullptr) { m_rev6ToolsDock->show(); m_rev6ToolsDock->raise(); m_rev6ToolsDock->activateWindow(); }
        });
        connect(m_assetBrowserWidget, &AssetBrowserDock::openShaderRequested, this, [this](const QString& filePath) {
            if (m_rev6ToolsWidget != nullptr) m_rev6ToolsWidget->openShaderFile(filePath);
            if (m_rev6ToolsDock != nullptr) { m_rev6ToolsDock->show(); m_rev6ToolsDock->raise(); m_rev6ToolsDock->activateWindow(); }
        });
#if IRCRY_EDITOR_HAS_AUTHORING
        connect(m_assetBrowserWidget, &AssetBrowserDock::openAuthoringDocumentRequested, this, [this](const QString& filePath) {
            if (m_authoringSuiteWidget == nullptr) return;
            const QString lower = filePath.toLower();
            const QStringList suffixes{QStringLiteral(".emesh.json"),QStringLiteral(".eterrain.json"),QStringLiteral(".evegetation.json"),QStringLiteral(".ematdoc.json"),QStringLiteral(".eparticle.json"),QStringLiteral(".ebtree.json"),QStringLiteral(".esmartworld.json"),QStringLiteral(".euqshistory.json"),QStringLiteral(".edrs.json"),QStringLiteral(".eschematyc.json"),QStringLiteral(".efacerig.json"),QStringLiteral(".emannequin.json"),QStringLiteral(".eace.json")};
            int page = 0;
            for (int i=0;i<suffixes.size();++i) if (lower.endsWith(suffixes.at(i))) { page=i; break; }
            if (auto* tabs = m_authoringSuiteWidget->findChild<QTabWidget*>()) tabs->setCurrentIndex(page);
            m_authoringSuiteWidget->openDocument(filePath);
            if (m_authoringSuiteDock != nullptr) { m_authoringSuiteDock->show(); m_authoringSuiteDock->raise(); m_authoringSuiteDock->activateWindow(); }
        });
#endif
    }
    if (m_consoleWidget != nullptr) {
        connect(m_consoleWidget, &ConsoleDock::commandSubmitted, this, &MainWindow::onConsoleCommandSubmitted);
    }
#if IRCRY_EDITOR_HAS_WORLD_TOOLS
    connect(m_worldToolsWidget, &WorldToolsDock::scatterRequested, this,
        [this](const QString& assetPath, int count, float centerX, float centerZ, float radius,
               float spacing, quint32 seed, float minSlope, float maxSlope, bool foliage) {
            worldtools::ScatterSettings settings;
            settings.radius = radius; settings.minimumSpacing = spacing; settings.seed = seed;
            settings.minimumSlopeDegrees = minSlope; settings.maximumSlopeDegrees = maxSlope;
            const worldtools::ScalarSampler slope = [this](float x, float z) {
                const auto normal = m_sceneService.terrain().normalAt(x, z);
                constexpr float radiansToDegrees = 57.29577951308232f;
                return std::acos(std::clamp(normal.y, -1.0f, 1.0f)) * radiansToDegrees;
            };
            const auto instances = foliage
                ? worldtools::scatterFoliage({centerX, 0.0f, centerZ}, static_cast<std::size_t>(count), settings, slope)
                : worldtools::scatterProps({centerX, 0.0f, centerZ}, static_cast<std::size_t>(count), settings, slope);
            const auto asset = QFileInfo(assetPath).completeBaseName().toStdString();
            for (const auto& instance : instances) {
                core::Transform transform;
                transform.position = instance.position;
                transform.position.y = m_sceneService.terrain().heightAt(instance.position.x, instance.position.z);
                transform.rotationEulerDeg.y = instance.yawDegrees;
                transform.scale = {instance.uniformScale, instance.uniformScale, instance.uniformScale};
                const auto id = m_sceneService.createEntity(
                    engine::EntityKind::MeshAsset,
                    asset.empty() ? (foliage ? "Foliage" : "Prop") : asset,
                    m_sceneService.defaultLayerId(), transform, true, {}, assetPath.toUtf8().toStdString(),
                    foliage ? "Foliage" : "Props");
                (void)id;
            }
            const auto minCellX = static_cast<std::int32_t>(std::floor((centerX-radius)/128.0f));
            const auto maxCellX = static_cast<std::int32_t>(std::floor((centerX+radius)/128.0f));
            const auto minCellZ = static_cast<std::int32_t>(std::floor((centerZ-radius)/128.0f));
            const auto maxCellZ = static_cast<std::int32_t>(std::floor((centerZ+radius)/128.0f));
            (void)m_worldRebuildQueue.markRectangle({minCellX,minCellZ},{maxCellX,maxCellZ},true);
            onSceneStructureChanged();
            core::Logger::instance().info("World scatter generated " + std::to_string(instances.size()) + " entities.");
        });
    connect(m_worldToolsWidget, &WorldToolsDock::splinePlacementRequested, this,
        [this](const QString& assetPath, const QString& pointText, float spacing, float centerY) {
            std::vector<worldtools::SplineControlPoint> controls;
            const auto records = pointText.split(QLatin1Char(';'), Qt::SkipEmptyParts);
            for (const auto& record : records) {
                const auto values = record.trimmed().split(QLatin1Char(','), Qt::SkipEmptyParts);
                if (values.size() != 3) continue;
                bool xOk=false,yOk=false,zOk=false;
                const float x=values[0].trimmed().toFloat(&xOk), y=values[1].trimmed().toFloat(&yOk), z=values[2].trimmed().toFloat(&zOk);
                if (xOk && yOk && zOk) controls.push_back({{x,y,z},{},{}});
            }
            if (controls.size() >= 2) {
                for (std::size_t i = 0; i < controls.size(); ++i) {
                    const auto previous = controls[i == 0 ? 0 : i - 1].position;
                    const auto next = controls[i + 1 < controls.size() ? i + 1 : i].position;
                    const auto tangent = (next - previous) * (1.0f / 6.0f);
                    controls[i].tangentIn = tangent * -1.0f;
                    controls[i].tangentOut = tangent;
                }
            }
            const auto samples=worldtools::sampleBezierSpline(controls,spacing,false,24);
            const auto asset=QFileInfo(assetPath).completeBaseName().toStdString();
            std::int32_t minCellX=std::numeric_limits<std::int32_t>::max(), minCellZ=std::numeric_limits<std::int32_t>::max();
            std::int32_t maxCellX=std::numeric_limits<std::int32_t>::min(), maxCellZ=std::numeric_limits<std::int32_t>::min();
            for (const auto& sample : samples) {
                core::Transform transform; transform.position=sample.position;
                transform.position.y=m_sceneService.terrain().heightAt(sample.position.x,sample.position.z)+centerY;
                const float yaw=std::atan2(sample.tangent.x,sample.tangent.z)*57.29577951308232f;
                transform.rotationEulerDeg.y=yaw;
                const auto id=m_sceneService.createEntity(engine::EntityKind::MeshAsset,
                    asset.empty()?"Spline Asset":asset,m_sceneService.defaultLayerId(),transform,true,{},assetPath.toUtf8().toStdString(),"Spline");
                (void)id;
                const auto cx=static_cast<std::int32_t>(std::floor(sample.position.x/128.0f));
                const auto cz=static_cast<std::int32_t>(std::floor(sample.position.z/128.0f));
                minCellX=std::min(minCellX,cx); minCellZ=std::min(minCellZ,cz);
                maxCellX=std::max(maxCellX,cx); maxCellZ=std::max(maxCellZ,cz);
            }
            if(!samples.empty()) (void)m_worldRebuildQueue.markRectangle({minCellX,minCellZ},{maxCellX,maxCellZ},true);
            onSceneStructureChanged();
            core::Logger::instance().info("Spline placement generated " + std::to_string(samples.size()) + " entities.");
        });
    connect(m_worldToolsWidget, &WorldToolsDock::terrainBrushRequested, this,
        [this](int modeValue, float x, float z, float radius, float strength, float flattenTarget) {
            if (modeValue < 0 || modeValue > 6) return;
            const auto mode = static_cast<engine::TerrainBrushMode>(modeValue);
            const bool changed = m_sceneService.terrain().sculpt({x,0.0f,z}, mode, radius, strength, flattenTarget);
            if (changed) {
                const auto minX=static_cast<std::int32_t>(std::floor((x-radius)/128.0f));
                const auto maxX=static_cast<std::int32_t>(std::floor((x+radius)/128.0f));
                const auto minZ=static_cast<std::int32_t>(std::floor((z-radius)/128.0f));
                const auto maxZ=static_cast<std::int32_t>(std::floor((z+radius)/128.0f));
                (void)m_worldRebuildQueue.markRectangle({minX,minZ},{maxX,maxZ},true);
                core::Logger::instance().info("Terrain brush applied; affected world cells queued for HLOD/streaming/nav rebuild.");
            }
        });
    connect(m_worldToolsWidget, &WorldToolsDock::decalRequested, this,
        [this](const QString& texturePath, float x, float z, float size, float rotation) {
            core::Transform transform;
            transform.position = {x, m_sceneService.terrain().heightAt(x,z) + 0.02f, z};
            transform.rotationEulerDeg = {-90.0f, rotation, 0.0f};
            transform.scale = {size/2.4f, 1.0f, size/2.4f};
            const auto id = m_sceneService.createEntity(engine::EntityKind::Decal,
                "Surface Decal", m_sceneService.defaultLayerId(), transform, true, {}, texturePath.toUtf8().toStdString(), "Decals");
            if (id.isValid()) {
                engine::MaterialParams material; material.texturePath=texturePath.toUtf8().toStdString();
                material.transparent=true; material.lighting=false; material.backfaceCulling=false;
                (void)m_sceneService.setEntityMaterial(id, material);
                (void)m_worldRebuildQueue.markDirty({{static_cast<std::int32_t>(std::floor(x/128.0f)),static_cast<std::int32_t>(std::floor(z/128.0f))},true,true,false});
                onSceneStructureChanged();
            }
        });
#endif

    // Wire Physics TriggerVolume -> FlowGraph named events
    m_sceneService.physics().setTriggerCallback(
        [self, alive](const std::string& eventName, core::EntityId srcEntity, const std::string& payload) {
            if (!alive->load(std::memory_order_acquire) || !self) return;
            if (self->m_graphEditorWidget) self->m_graphEditorWidget->triggerNamedEvent(eventName, srcEntity, payload);
            if (self->m_levelEventRuntime) (void)self->m_levelEventRuntime->trigger("Signal",srcEntity.value,payload);
        }
    );

    // Wire 2D Area2D & Script emit_signal() -> FlowGraph named events (2D:OnAreaEntered / Signal:Listen)
    m_sceneService.scene2D().setEventCallback(
        [self, alive](const std::string& signalName, core::Node2DId areaId, core::Node2DId bodyId, const std::string& phase) {
            if (!alive->load(std::memory_order_acquire) || !self) return;
            const std::string payload = "bodyId=" + std::to_string(bodyId.value) + ";phase=" + phase;
            if (self->m_graphEditorWidget) self->m_graphEditorWidget->triggerNamedEvent(signalName, core::EntityId{areaId.value}, payload);
            if(self->m_levelEventRuntime) {
                if(bodyId.value!=0) (void)self->m_levelEventRuntime->trigger((phase=="Exit" || phase=="exit")?"ExitArea":"EnterArea",areaId.value,payload);
                (void)self->m_levelEventRuntime->trigger("Signal",areaId.value,payload);
            }
        }
    );

    // Wire Jolt 3D & Box2D 2D Contact/Trigger events -> FlowGraph nodes (OnCollisionEnter / OnCollisionExit / OnTriggerEnter)
    m_sceneService.physicsBridge().setEventCallback(
        [self, alive](const physics::ContactEvent& ev) {
            if (!alive->load(std::memory_order_acquire) || !self) return;
            using PE = graph::GraphEvaluator::PhysicsGraphEventKind;
            PE kind = PE::CollisionEnter;
            if (ev.type == physics::ContactEventType::CollisionExit) {
                kind = PE::CollisionExit;
            } else if (ev.type == physics::ContactEventType::TriggerEnter) {
                kind = PE::TriggerEnter;
            } else if (ev.type == physics::ContactEventType::TriggerExit) {
                kind = PE::TriggerExit;
            }
            const core::EntityId a = ev.is2D ? core::EntityId{ev.node2DA.value} : ev.entityA;
            const core::EntityId b = ev.is2D ? core::EntityId{ev.node2DB.value} : ev.entityB;
            if (self->m_graphEditorWidget) self->m_graphEditorWidget->triggerPhysicsEvent(kind, a, b, ev.hitPoint, ev.normal);
            if(self->m_levelEventRuntime) {
                const char* trigger=(ev.type==physics::ContactEventType::TriggerEnter)?"EnterArea":(ev.type==physics::ContactEventType::TriggerExit)?"ExitArea":"Collision";
                (void)self->m_levelEventRuntime->trigger(trigger,a.value,"physics");
                (void)self->m_levelEventRuntime->trigger(trigger,b.value,"physics");
            }
        }
    );

    if (m_physicsInspectorWidget != nullptr) {
        connect(m_physicsInspectorWidget, &PhysicsInspectorPanel::entityMutated, this, &MainWindow::onEntityMutated);
        connect(m_physicsInspectorWidget, &PhysicsInspectorPanel::debugDrawToggled, this, [this](bool enabled) {
            if (m_physicsDebugDrawAction != nullptr && m_physicsDebugDrawAction->isChecked() != enabled) {
                QSignalBlocker blocker(m_physicsDebugDrawAction);
                m_physicsDebugDrawAction->setChecked(enabled);
            }
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
            if (m_viewport2D != nullptr) m_viewport2D->update();
#endif
        });
    }

#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    // Wire 2D Viewport <-> Scene2DDock <-> ScriptEditorDock
    if (m_viewport2D != nullptr) {
        connect(m_viewport2D, &Viewport2DWidget::node2DPicked, this, [this](core::Node2DId id) {
            if (m_scene2DWidget != nullptr) m_scene2DWidget->setSelectedNode2D(id);
            if (m_scriptEditorWidget != nullptr) m_scriptEditorWidget->setSelectedNode2D(id);
        });
        connect(m_viewport2D, &Viewport2DWidget::node2DMoved, this, [this](core::Node2DId /*id*/) {
            if (m_scene2DWidget != nullptr) m_scene2DWidget->refreshInspector();
        });
    }
    if (m_scene2DWidget != nullptr) {
        connect(m_scene2DWidget, &Scene2DDock::node2DSelected, this, [this](core::Node2DId id) {
            if (m_viewport2D != nullptr) m_viewport2D->setSelectedNode2D(id);
            if (m_scriptEditorWidget != nullptr) m_scriptEditorWidget->setSelectedNode2D(id);
        });
        if (m_viewport2D != nullptr) {
            connect(m_scene2DWidget, &Scene2DDock::toolChanged, m_viewport2D, &Viewport2DWidget::setTool);
            connect(m_scene2DWidget, &Scene2DDock::scene2DMutated, m_viewport2D, QOverload<>::of(&QWidget::update));
        }
    }
    if (m_scriptEditorWidget != nullptr) {
        connect(m_scriptEditorWidget, &ScriptEditorDock::scriptApplied, this, [this](core::Node2DId /*id*/) {
            if (m_scene2DWidget != nullptr) m_scene2DWidget->refreshInspector();
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
            if (m_viewport2D != nullptr) m_viewport2D->update();
#endif
        });
    }
    if (m_viewportModeTabs != nullptr) {
        connect(m_viewportModeTabs, &QTabWidget::currentChanged, this, [this](int index) {
            if (index == 1) {
                if (m_scene2DDock != nullptr) m_scene2DDock->raise();
                if (m_scriptEditorDock != nullptr) m_scriptEditorDock->raise();
            } else {
                if (m_outlinerDock != nullptr) m_outlinerDock->raise();
            }
        });
    }
#endif

    if (m_graphEditorWidget != nullptr) {
        connect(m_graphEditorWidget, &GraphEditorWidget::simulationTicked, this, [this](float deltaSec) {
            // Keep viewport sculpt config fresh and advance Physics + AI + TrackView + 2D + Unity Coroutines
            if (m_viewport != nullptr && m_terrainEnvWidget != nullptr) {
                m_viewport->setTerrainSculptConfig(
                    m_terrainEnvWidget->isTerrainSculptActive(),
                    m_terrainEnvWidget->activeBrushMode(),
                    m_terrainEnvWidget->brushRadius(),
                    m_terrainEnvWidget->brushStrength()
                );
            }
            m_sceneService.stepSimulation(deltaSec);
            if (m_trackViewWidget != nullptr) m_trackViewWidget->refreshFromService();
            if (m_physicsInspectorWidget != nullptr) m_physicsInspectorWidget->refreshMetrics();
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
            if (m_viewport2D != nullptr) m_viewport2D->update();
#endif
        });

        connect(m_graphEditorWidget, &GraphEditorWidget::simulationMutatedScene, this, [this]() {
            if (m_selectedEntity.isValid()) {
                if (m_inspectorWidget != nullptr) m_inspectorWidget->refreshFromService();
                if (m_physicsInspectorWidget != nullptr) m_physicsInspectorWidget->refreshFromService();
            }
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
            if (m_viewport2D != nullptr) m_viewport2D->update();
#endif
        });

        connect(m_graphEditorWidget, &GraphEditorWidget::simulationStateChanged, this, [this](bool running) {
            if (running) {
                m_sceneService.resetSimulation();
            } else {
                m_sceneService.stopSimulation();
                if (m_selectedEntity.isValid()) {
                    if (m_inspectorWidget != nullptr) m_inspectorWidget->refreshFromService();
                    if (m_physicsInspectorWidget != nullptr) m_physicsInspectorWidget->refreshFromService();
                }
                if (m_outlinerWidget != nullptr) m_outlinerWidget->rebuildTree();
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
                if (m_scene2DWidget != nullptr) m_scene2DWidget->refreshInspector();
                if (m_viewport2D != nullptr) m_viewport2D->update();
#endif
            }
            if (m_physicsInspectorWidget != nullptr) m_physicsInspectorWidget->refreshMetrics();
            if (m_playSimulateAction != nullptr && m_playSimulateAction->isChecked() != running) {
                QSignalBlocker blocker(m_playSimulateAction);
                m_playSimulateAction->setChecked(running);
            }
            if (m_statusModeLabel != nullptr) {
                m_statusModeLabel->setText(
                    running ? QStringLiteral("Mode: SIMULATE (Jolt 3D + Box2D + FlowGraph)")
                            : QStringLiteral("Mode: Edit")
                );
            }
        });
    }

    restoreWorkspaceLayout();

    // Persist the workspace incrementally: a forced shutdown should not discard
    // the user's dock arrangement. Project content continues to use ProjectStore autosave.
    auto* workspaceTimer = new QTimer(this);
    workspaceTimer->setInterval(30000);
    connect(workspaceTimer, &QTimer::timeout, this, [this]() {
        QSettings settings;
        settings.beginGroup(QLatin1String(kSettingsGroupWindow));
        settings.setValue(QLatin1String(kSettingsKeyGeometry), saveGeometry());
        settings.setValue(QLatin1String(kSettingsKeyState), saveState());
        settings.endGroup();
        settings.sync();
    });
    workspaceTimer->start();

    core::Logger::instance().info("IrrCry Editor ready (CryEngine-inspired layout / Irrlicht 1.8.5 / Qt6 / 2D+3D).");
}

MainWindow::~MainWindow() {
    if (m_alive) {
        m_alive->store(false, std::memory_order_release);
    }
    m_projectDeltaSink = {};
    if(m_levelEventTimer) m_levelEventTimer->stop();
    if(m_levelEventRuntime) m_levelEventRuntime->stopAll();
    if (m_outlinerWidget != nullptr) {
        m_outlinerWidget->setProjectDeltaSink({});
    }
    if (m_inspectorWidget != nullptr) {
        m_inspectorWidget->setProjectDeltaSink({});
    }
    m_sceneService.physics().setTriggerCallback({});
    m_sceneService.scene2D().setEventCallback({});
    m_sceneService.physicsBridge().setEventCallback({});
    if (m_graphEditorWidget != nullptr) {
        m_graphEditorWidget->stopSimulation();
    }
    // Unload native extensions while the editor and its scene/services are still alive.
    if (m_pluginManagerWindow != nullptr) {
        delete m_pluginManagerWindow;
        m_pluginManagerWindow = nullptr;
    }
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    if (m_fileLogSinkId != 0) {
        core::Logger::instance().removeSink(m_fileLogSinkId);
        m_fileLogSinkId = 0;
    }
    if (m_editorLogMutex && m_editorLogStream) {
        std::lock_guard lock(*m_editorLogMutex);
        if (m_editorLogStream->is_open()) {
            m_editorLogStream->flush();
            m_editorLogStream->close();
        }
    }
    m_crashReporter.uninstallPlatformCrashHandlers();
    m_crashReporter.uninstallTerminateHandler();
#endif
    core::PluginManager::instance().shutdownAll();
}

void MainWindow::setupDockWidgets() {
    // Left stack: CryEngine-style Create Objects palette above the Scene Explorer.
    m_createObjectsDock = new QDockWidget(QStringLiteral("Create Object"), this);
    m_createObjectsDock->setObjectName(QStringLiteral("CreateObjectsDock"));
    m_createObjectsDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_createObjectsWidget = new CreateObjectsDock(m_createObjectsDock);
    m_createObjectsDock->setWidget(m_createObjectsWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_createObjectsDock);

    // Left Dock: Layer & Group Scene Explorer
    m_outlinerDock = new QDockWidget(QStringLiteral("Level Explorer"), this);
    m_outlinerDock->setObjectName(QStringLiteral("SceneOutlinerDock"));
    m_outlinerDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_outlinerWidget = new OutlinerDock(&m_sceneService, m_undoStack, m_outlinerDock);
    m_outlinerDock->setWidget(m_outlinerWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_outlinerDock);
    splitDockWidget(m_createObjectsDock, m_outlinerDock, Qt::Vertical);

#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    // Left Dock 2: Godot-style 2D Scene Tree & @export Inspector
    m_scene2DDock = new QDockWidget(QStringLiteral("2D Scene & TileMap"), this);
    m_scene2DDock->setObjectName(QStringLiteral("Scene2DDock"));
    m_scene2DDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_scene2DWidget = new Scene2DDock(&m_sceneService, m_scene2DDock);
    m_scene2DDock->setWidget(m_scene2DWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_scene2DDock);
    tabifyDockWidget(m_outlinerDock, m_scene2DDock);
    m_outlinerDock->raise();

#endif

    // Right Dock 1: CE 3.5.8 RollupBar / Inspector / Components / Material
    m_rollupInspectorDock = new QDockWidget(QStringLiteral("Properties"), this);
    m_rollupInspectorDock->setObjectName(QStringLiteral("RollupInspectorDock"));
    m_rollupInspectorDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_inspectorWidget = new InspectorDock(&m_sceneService, m_undoStack, m_rollupInspectorDock);
    m_rollupInspectorDock->setWidget(m_inspectorWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_rollupInspectorDock);

    // Right Dock 2: Terrain, Environment & Profiler/CVars
    m_terrainEnvDock = new QDockWidget(QStringLiteral("Terrain Editor"), this);
    m_terrainEnvDock->setObjectName(QStringLiteral("TerrainEnvDock"));
    m_terrainEnvDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_terrainEnvWidget = new TerrainEnvDock(&m_sceneService, m_terrainEnvDock);
    m_terrainEnvDock->setWidget(m_terrainEnvWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_terrainEnvDock);
    tabifyDockWidget(m_rollupInspectorDock, m_terrainEnvDock);

    // Right Dock 3: Unity Workflow (UPM, ScriptableObjects, Prefab Variants, Animator, Fast Play)
    m_unityToolsDock = new QDockWidget(QStringLiteral("Unity Workflow & Animator"), this);
    m_unityToolsDock->setObjectName(QStringLiteral("UnityToolsDock"));
    m_unityToolsDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_unityToolsWidget = new UnityToolsDock(&m_sceneService, m_unityToolsDock);
    m_unityToolsDock->setWidget(m_unityToolsWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_unityToolsDock);
    tabifyDockWidget(m_rollupInspectorDock, m_unityToolsDock);

    // Right Dock 4: Jolt 3D & Box2D Physics Inspector + Benchmarks
    m_physicsInspectorDock = new QDockWidget(QStringLiteral("Physics (Jolt 3D / Box2D)"), this);
    m_physicsInspectorDock->setObjectName(QStringLiteral("PhysicsInspectorDock"));
    m_physicsInspectorDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_physicsInspectorWidget = new PhysicsInspectorPanel(&m_sceneService, m_physicsInspectorDock);
    m_physicsInspectorDock->setWidget(m_physicsInspectorWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_physicsInspectorDock);
    tabifyDockWidget(m_rollupInspectorDock, m_physicsInspectorDock);

    // Revision 6: Material/Shader, Input Action Map, Runtime UI Designer and .eproj recovery.
    m_rev6ToolsDock = new QDockWidget(QStringLiteral("Material Editor"), this);
    m_rev6ToolsDock->setObjectName(QStringLiteral("Rev6ToolsDock"));
    m_rev6ToolsDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_rev6ToolsWidget = new Rev6ToolsDock(m_rev6ToolsDock);
    m_rev6ToolsDock->setWidget(m_rev6ToolsWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_rev6ToolsDock);
    tabifyDockWidget(m_rollupInspectorDock, m_rev6ToolsDock);

    // Rev. 10: forward serialized editor mutations into the open project's delta
    // journal, and offer journal-based recovery once a project has been opened.
    setupProjectJournal();
    connect(m_rev6ToolsWidget, &Rev6ToolsDock::projectOpened, this, &MainWindow::onProjectOpened);
    connect(m_rev6ToolsWidget, &Rev6ToolsDock::shaderTargetChanged, this, [this](const QString& targetId) {
        if (m_assetBrowserWidget) m_assetBrowserWidget->setShaderTargetId(targetId);
    });
    if (m_assetBrowserWidget) m_assetBrowserWidget->setShaderTargetId(m_rev6ToolsWidget->shaderTargetId());
    connect(m_rev6ToolsWidget, &Rev6ToolsDock::buildSceneRequested, this, &MainWindow::onBuildSceneRequested);
    connect(m_rev6ToolsWidget, &Rev6ToolsDock::buildSettingsChanged, this, [this] {
        if (!m_rev6ToolsWidget) return;
        const auto snapshot = m_rev6ToolsWidget->projectSnapshot();
        std::string error;
        if (!m_sceneSequence.updateConfiguration(snapshot, &error)) {
            QMessageBox::warning(this, QStringLiteral("Build Settings"), QString::fromStdString(error));
            return;
        }
        if (const auto active = m_sceneSequence.activeBuildIndex())
            m_activeBuildSceneIndex = *active;
        else
            m_activeBuildSceneIndex = 0;
    });

#if IRCRY_EDITOR_HAS_WORLD_TOOLS
    m_worldToolsDock = new QDockWidget(QStringLiteral("World Authoring (Terrain / Foliage / Splines / Decals)"), this);
    m_worldToolsDock->setObjectName(QStringLiteral("WorldToolsDock"));
    m_worldToolsDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_worldToolsWidget = new WorldToolsDock(m_worldToolsDock);
    m_worldToolsDock->setWidget(m_worldToolsWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_worldToolsDock);
    tabifyDockWidget(m_rollupInspectorDock, m_worldToolsDock);
#endif
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    m_diagnosticsDock = new QDockWidget(QStringLiteral("Profiler / Frame Debugger / Crash Report"), this);
    m_diagnosticsDock->setObjectName(QStringLiteral("DiagnosticsDock"));
    m_diagnosticsDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_diagnosticsWidget = new DiagnosticsDock(m_diagnosticsDock);
    m_diagnosticsDock->setWidget(m_diagnosticsWidget);
    addDockWidget(Qt::BottomDockWidgetArea, m_diagnosticsDock);
#endif
#if IRCRY_EDITOR_HAS_PREFABS
    m_prefabEditorDock = new QDockWidget(QStringLiteral("Prefab / Scene Inheritance"), this);
    m_prefabEditorDock->setObjectName(QStringLiteral("PrefabEditorDock"));
    m_prefabEditorDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_prefabEditorWidget = new PrefabEditorDock(m_prefabEditorDock);
    m_prefabEditorDock->setWidget(m_prefabEditorWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_prefabEditorDock);
    tabifyDockWidget(m_rollupInspectorDock, m_prefabEditorDock);
#endif

    // Implemented-feature catalog. Only features with a concrete implementation
    // and source-level coverage are exposed as available editor tools.
    m_sandboxFeaturesDock = new QDockWidget(QStringLiteral("Sandbox Feature Coverage"), this);
    m_sandboxFeaturesDock->setObjectName(QStringLiteral("SandboxFeatureCatalogDock"));
    m_sandboxFeaturesDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_sandboxFeaturesWidget = new SandboxFeatureCatalogDock(m_sandboxFeaturesDock);
    m_sandboxFeaturesDock->setWidget(m_sandboxFeaturesWidget);
    addDockWidget(Qt::BottomDockWidgetArea, m_sandboxFeaturesDock);

#if IRCRY_EDITOR_HAS_AUTHORING
    m_authoringSuiteDock = new QDockWidget(QStringLiteral("Advanced Authoring Suite"), this);
    m_authoringSuiteDock->setObjectName(QStringLiteral("AdvancedAuthoringSuiteDock"));
    m_authoringSuiteDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_authoringSuiteWidget = new AuthoringSuiteDock(&m_sceneService, m_authoringSuiteDock);
    m_authoringSuiteDock->setWidget(m_authoringSuiteWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_authoringSuiteDock);
    tabifyDockWidget(m_rollupInspectorDock, m_authoringSuiteDock);
#endif

    m_rollupInspectorDock->raise();

    // Use the provided icon atlas consistently on dock-window actions and title chrome.
    const auto setDockIcon = [](QDockWidget* dock, const QString& iconName) {
        if (dock != nullptr) dock->setWindowIcon(icons::get(iconName));
    };
    setDockIcon(m_createObjectsDock, QStringLiteral("primitive_cube"));
    setDockIcon(m_outlinerDock, QStringLiteral("level_scene"));
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    setDockIcon(m_scene2DDock, QStringLiteral("texture_albedo"));
#endif
    setDockIcon(m_rollupInspectorDock, QStringLiteral("object_reference"));
    setDockIcon(m_terrainEnvDock, QStringLiteral("terrain"));
    setDockIcon(m_unityToolsDock, QStringLiteral("animation_clip"));
    setDockIcon(m_physicsInspectorDock, QStringLiteral("collision_volume"));
    setDockIcon(m_rev6ToolsDock, QStringLiteral("material_graph"));
#if IRCRY_EDITOR_HAS_WORLD_TOOLS
    setDockIcon(m_worldToolsDock, QStringLiteral("spline_area"));
#endif
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    setDockIcon(m_diagnosticsDock, QStringLiteral("profiler_graph"));
#endif
#if IRCRY_EDITOR_HAS_PREFABS
    setDockIcon(m_prefabEditorDock, QStringLiteral("prefab_asset"));
#endif
    setDockIcon(m_sandboxFeaturesDock, QStringLiteral("flow_graph"));
#if IRCRY_EDITOR_HAS_AUTHORING
    setDockIcon(m_authoringSuiteDock, QStringLiteral("material_graph"));
#endif

    // Bottom Docks: Console, Flow Graph, Script Editor 2D, TrackView, Asset Browser
    m_consoleDock = new QDockWidget(QStringLiteral("Console / Output"), this);
    m_consoleDock->setObjectName(QStringLiteral("ConsoleDock"));
    m_consoleDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_consoleWidget = new ConsoleDock(m_consoleDock);
    m_consoleDock->setWidget(m_consoleWidget);
    m_consoleDock->setWindowIcon(icons::get(QStringLiteral("console")));
    addDockWidget(Qt::BottomDockWidgetArea, m_consoleDock);
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    if (m_diagnosticsDock != nullptr) tabifyDockWidget(m_consoleDock, m_diagnosticsDock);
#endif

    m_flowGraphDock = new QDockWidget(QStringLiteral("Flow Graph"), this);
    m_flowGraphDock->setObjectName(QStringLiteral("FlowGraphDock"));
    m_flowGraphDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_graphEditorWidget = new GraphEditorWidget(&m_sceneService, m_flowGraphDock);
    m_flowGraphDock->setWidget(m_graphEditorWidget);
    m_flowGraphDock->setWindowIcon(icons::get(QStringLiteral("flow_graph")));
    addDockWidget(Qt::BottomDockWidgetArea, m_flowGraphDock);
    tabifyDockWidget(m_consoleDock, m_flowGraphDock);

    m_scriptEditorDock = new QDockWidget(QStringLiteral("2D Script Editor"), this);
    m_scriptEditorDock->setObjectName(QStringLiteral("ScriptEditorDock"));
    m_scriptEditorDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_scriptEditorWidget = new ScriptEditorDock(&m_sceneService, m_scriptEditorDock);
    m_scriptEditorDock->setWidget(m_scriptEditorWidget);
    m_scriptEditorDock->setWindowIcon(icons::get(QStringLiteral("script_code")));
    addDockWidget(Qt::BottomDockWidgetArea, m_scriptEditorDock);
    tabifyDockWidget(m_consoleDock, m_scriptEditorDock);

    m_trackViewDock = new QDockWidget(QStringLiteral("Track View / Sequencer"), this);
    m_trackViewDock->setObjectName(QStringLiteral("TrackViewDock"));
    m_trackViewDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_trackViewWidget = new TrackViewDock(&m_sceneService, m_trackViewDock);
    m_trackViewDock->setWidget(m_trackViewWidget);
    m_trackViewDock->setWindowIcon(icons::get(QStringLiteral("time_ruler")));
    addDockWidget(Qt::BottomDockWidgetArea, m_trackViewDock);
    tabifyDockWidget(m_consoleDock, m_trackViewDock);

    m_assetBrowserDock = new QDockWidget(QStringLiteral("Asset Browser"), this);
    m_assetBrowserDock->setObjectName(QStringLiteral("AssetBrowserDock"));
    m_assetBrowserDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_assetBrowserWidget = new AssetBrowserDock(m_assetBrowserDock);
    m_assetBrowserDock->setWidget(m_assetBrowserWidget);
    m_assetBrowserDock->setWindowIcon(icons::get(QStringLiteral("project_file")));
    addDockWidget(Qt::RightDockWidgetArea, m_assetBrowserDock);

    // Asset and material browsing occupy the inner-right column; output and
    // graph/timeline tools remain grouped in the lower work area.

    m_eventDock = new QDockWidget(QStringLiteral("Level Events"), this);
    m_eventDock->setObjectName(QStringLiteral("LevelEventDock"));
    m_eventDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_eventWidget = new EventDock(m_eventDock);
    m_eventDock->setWidget(m_eventWidget);
    m_eventDock->setWindowIcon(icons::get(QStringLiteral("event_trigger")));
    addDockWidget(Qt::RightDockWidgetArea, m_eventDock);
    tabifyDockWidget(m_rollupInspectorDock, m_eventDock);
    connect(m_eventWidget, &EventDock::eventsChanged, this, [this]() {
        if (m_eventWidget) { m_sceneService.setLevelEvents(m_eventWidget->events()); if(m_levelEventRuntime)m_levelEventRuntime->setEvents(m_eventWidget->events()); }
        if (statusBar()) statusBar()->showMessage(QStringLiteral("Level events updated — save the level to persist changes"), 2500);
    });
    m_eventWidget->setEvents(m_sceneService.levelEvents());

    events::EventHost eventHost;
    eventHost.variableExists = [this](std::string_view key) { const std::string name(key); return m_eventNumbers.contains(name) || m_eventBooleans.contains(name) || m_eventStrings.contains(name); };
    eventHost.getNumber = [this](std::string_view key) { const auto it=m_eventNumbers.find(std::string(key)); return it==m_eventNumbers.end()?0.0:it->second; };
    eventHost.getBoolean = [this](std::string_view key) { const auto it=m_eventBooleans.find(std::string(key)); return it!=m_eventBooleans.end()&&it->second; };
    eventHost.getString = [this](std::string_view key) { const auto it=m_eventStrings.find(std::string(key)); return it==m_eventStrings.end()?std::string{}:it->second; };
    eventHost.getVector3 = [this](std::string_view key) -> std::optional<core::Vec3> {
        const std::string name(key);
        if (const auto it=m_eventVectors.find(name); it!=m_eventVectors.end()) return it->second;
        std::string value=name;
        if (value.rfind("entity:",0)==0) value.erase(0,7);
        else if (value.rfind("object:",0)==0) value.erase(0,7);
        std::string property="position";
        if (const auto dot=value.find('.'); dot!=std::string::npos) { property=value.substr(dot+1); value.resize(dot); }
        try {
            const auto id=static_cast<std::uint64_t>(std::stoull(value));
            const auto entity=m_sceneService.getEntity(core::EntityId{id});
            if (!entity) return std::nullopt;
            if (property=="position") return entity->transform.position;
            if (property=="rotation" || property=="rotationEulerDeg") return entity->transform.rotationEulerDeg;
            if (property=="scale") return entity->transform.scale;
        } catch (...) {}
        return std::nullopt;
    };
    eventHost.objectExists = [this](std::uint64_t id) { return m_sceneService.getEntity(core::EntityId{id}).has_value(); };
    eventHost.objectName = [this](std::uint64_t id) { const auto entity=m_sceneService.getEntity(core::EntityId{id}); return entity?entity->name:std::string{}; };
    eventHost.flowGraphPoint = [](std::uint64_t id) -> std::optional<bool> { bool found=false; const bool value=events::readFlowGraphConditionPoint(id,&found); return found ? std::optional<bool>{value} : std::nullopt; };
    eventHost.setNumber = [this](std::string_view key,double value) { m_eventNumbers[std::string(key)]=value; };
    eventHost.setBoolean = [this](std::string_view key,bool value) { m_eventBooleans[std::string(key)]=value; };
    eventHost.setString = [this](std::string_view key,std::string_view value) { m_eventStrings[std::string(key)]=std::string(value); };
    eventHost.showMessage = [this](std::string_view message) { if(statusBar()) statusBar()->showMessage(QString::fromUtf8(message.data(),int(message.size())),3000); };
    eventHost.emitSignal = [this](std::string_view signal,std::uint64_t entity,std::string_view payload) {
        if(m_graphEditorWidget) m_graphEditorWidget->triggerNamedEvent(std::string(signal),core::EntityId{entity},std::string(payload));
    };
    eventHost.execute = [this](const events::EventCommandData& cmd,std::uint64_t source)->bool {
        auto parseId=[&](const std::string& text,std::uint64_t fallback){ try { return text.empty()?fallback:static_cast<std::uint64_t>(std::stoull(text)); } catch(...) { return fallback; } };
        const auto target=parseId(cmd.target,source);
        const core::EntityId id{target};
        switch(cmd.type) {
        case events::EventCommand::PlayAnimation:
            if (m_sceneService.playEntityAnimation(id, cmd.name)) return true;
            return m_sceneService.playSpriteAnim2D(core::Node2DId{target},cmd.name);
        case events::EventCommand::StopAnimation:
            if (m_sceneService.stopEntityAnimation(id)) return true;
            return m_sceneService.stopSpriteAnim2D(core::Node2DId{target});
        case events::EventCommand::SetTransform: {
            if(auto rec=m_sceneService.getEntity(id)){ auto tf=rec->transform; tf.position={float(cmd.x),float(cmd.y),float(cmd.z)}; return m_sceneService.setEntityTransform(id,tf); }
            return m_sceneService.setNode2DPosition(core::Node2DId{target},{float(cmd.x),float(cmd.y)});
        }
        case events::EventCommand::SetVisibility: return m_sceneService.setEntityVisible(id,cmd.value!=0.0) || m_sceneService.setNode2DVisible(core::Node2DId{target},cmd.value!=0.0);
        case events::EventCommand::SetTile: return m_sceneService.setTile2D(core::Node2DId{target},int(cmd.x),int(cmd.y),int(cmd.value));
        case events::EventCommand::SpawnEntity: {
            core::Transform tf; tf.position={float(cmd.x),float(cmd.y),float(cmd.z)};
            const auto created=m_sceneService.createEntity(engine::EntityKind::MeshAsset,cmd.name.empty()?"Event Spawn":cmd.name,m_sceneService.defaultLayerId(),tf,true,{},cmd.target);
            if(created.isValid()) { onSceneStructureChanged(); return true; } return false;
        }
        case events::EventCommand::DestroyEntity: { const bool ok=m_sceneService.destroyEntity(id); if(ok)onSceneStructureChanged(); return ok; }
        case events::EventCommand::PlayAudio: return m_sceneService.playAudioTrigger(cmd.name.empty()?cmd.target:cmd.name,id);
        case events::EventCommand::ChangeLevel: {
            std::string err;
            if(cmd.target.rfind("build:",0)==0 || cmd.target.rfind("build-index:",0)==0 || cmd.target.rfind("scene-index:",0)==0) {
                const auto colon=cmd.target.find(':'); const std::string selector=cmd.target.substr(colon+1);
                int index=-1;
                if(selector=="next") index=m_rev6ToolsWidget?m_rev6ToolsWidget->adjacentBuildSceneIndex(static_cast<int>(m_activeBuildSceneIndex),1):-1;
                else if(selector=="previous" || selector=="prev") index=m_rev6ToolsWidget?m_rev6ToolsWidget->adjacentBuildSceneIndex(static_cast<int>(m_activeBuildSceneIndex),-1):-1;
                else { try { std::size_t parsed=0; index=std::stoi(selector,&parsed); if(parsed!=selector.size())index=-1; } catch(...) { index=-1; } }
                if(index<0) { core::Logger::instance().warn("Change Level could not resolve the requested Build Settings scene: "+selector); return false; }
                return loadBuildSceneIndex(static_cast<std::size_t>(index),project::SceneLoadMode::Replace,&err);
            }
            const bool ok=m_sceneService.loadLevelFromFile(cmd.target,&err);
            if(ok){
                if(m_rev6ToolsWidget){const int index=m_rev6ToolsWidget->buildSceneIndex(QString::fromStdString(cmd.target));if(index>=0){m_activeBuildSceneIndex=static_cast<std::size_t>(index);}}
                onSceneInitialized();if(m_eventWidget)m_eventWidget->setEvents(m_sceneService.levelEvents());
                QTimer::singleShot(0,this,[this]{if(m_levelEventRuntime){m_levelEventRuntime->setEvents(m_sceneService.levelEvents());(void)m_levelEventRuntime->trigger("Auto",0,"level-change");(void)m_levelEventRuntime->trigger("Parallel",0,"level-change");}});
            } else if(!err.empty())core::Logger::instance().error(err);
            return ok;
        }
        case events::EventCommand::Camera: if(m_viewport){m_viewport->focusOnEntity(id);return true;} return false;
        default: return false;
        }
    };
    m_levelEventRuntime=std::make_unique<events::LevelEventRuntime>(std::move(eventHost));
    m_levelEventRuntime->setEvents(m_sceneService.levelEvents());
    m_sceneService.setAnimationNotifyCallback([this](core::EntityId entity, const std::string& notify, const std::string& payload) {
        if (m_levelEventRuntime) {
            const std::string message = notify + (payload.empty() ? std::string{} : ":" + payload);
            (void)m_levelEventRuntime->trigger("Animation", entity.value, message);
        }
        if (m_graphEditorWidget) m_graphEditorWidget->triggerNamedEvent(notify, entity, payload);
    });
    m_sceneService.scene2D().setSpriteEventCallback([this](core::Node2DId node, const std::string& notify) {
        if (m_levelEventRuntime) (void)m_levelEventRuntime->trigger("Animation", node.value, notify);
        if (m_graphEditorWidget) m_graphEditorWidget->triggerNamedEvent(notify, core::EntityId{node.value}, {});
    });
    (void)m_levelEventRuntime->trigger("Auto",0,"level-start");
    (void)m_levelEventRuntime->trigger("Parallel",0,"level-start");
    m_levelEventTimer=new QTimer(this); m_levelEventTimer->setInterval(16);
    connect(m_levelEventTimer,&QTimer::timeout,this,[this]{ m_sceneService.tickEntityAnimations(); if(m_levelEventRuntime)m_levelEventRuntime->tick(0.016,256); });
    m_levelEventTimer->start();
    connect(m_viewport,&IrrViewportWidget::assetDroppedDetailed,this,[this](const QString& assetGuid,const QString& tag,const QString& path,const QString& pluginId,const QString& name,float worldX,float worldY,float worldZ){
        Q_UNUSED(assetGuid);
        Q_UNUSED(pluginId);
        if (!m_undoStack) return;
        if(tag==QStringLiteral("Mesh")) {
            core::Transform tf; tf.position={worldX,worldY,worldZ};
            m_undoStack->push(new CreateEntityCommand(
                &m_sceneService, engine::EntityKind::MeshAsset, name.toStdString(),
                m_sceneService.defaultLayerId(), tf,
                [this](){ onSceneStructureChanged(); },
                [this](core::EntityId id){ onEntitySelected(id); },
                m_projectDeltaSink, path.toUtf8().toStdString()));
        } else if(tag==QStringLiteral("Legacy Prefab") || tag==QStringLiteral("Prefab Asset")) {
            instantiatePrefabUndoable(path, {worldX, worldY, worldZ});
        } else if(tag==QStringLiteral("Texture") && m_selectedEntity.isValid()) {
            // Assign the dropped texture as the diffuse layer while keeping every
            // other material parameter of the entity.
            const auto record=m_sceneService.getEntity(m_selectedEntity);
            if(record){
                engine::MaterialParams material=record->material;
                material.setTextureLayer(0,path.toUtf8().toStdString());
                m_undoStack->push(new SetMaterialCommand(
                    &m_sceneService,m_selectedEntity,record->material,material,
                    [this](core::EntityId id){onEntityMutated(id);},
                    m_projectDeltaSink));
            }
        } else if(tag==QStringLiteral("Material") && m_rev6ToolsWidget) {
            m_rev6ToolsWidget->openMaterialFile(path); if(m_rev6ToolsDock){m_rev6ToolsDock->show();m_rev6ToolsDock->raise();}
        }
    });

    // Build the default workspace in native C++ using the submitted .ui only as
    // a design/reference document. No QUUiLoader/uic-generated UI is used.
    // Left column: creation palette over the Level Explorer.
    addDockWidget(Qt::LeftDockWidgetArea, m_createObjectsDock);
    addDockWidget(Qt::LeftDockWidgetArea, m_outlinerDock);
    splitDockWidget(m_createObjectsDock, m_outlinerDock, Qt::Vertical);
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    if (m_scene2DDock) tabifyDockWidget(m_outlinerDock, m_scene2DDock);
#endif

    // Inner-right column: Asset Browser / Material Editor.
    addDockWidget(Qt::RightDockWidgetArea, m_assetBrowserDock);
    addDockWidget(Qt::RightDockWidgetArea, m_rev6ToolsDock);
    splitDockWidget(m_assetBrowserDock, m_rollupInspectorDock, Qt::Horizontal);
    tabifyDockWidget(m_assetBrowserDock, m_rev6ToolsDock);

    // Outer-right column: Properties and context-specific authoring tabs.
    tabifyDockWidget(m_rollupInspectorDock, m_terrainEnvDock);
    tabifyDockWidget(m_rollupInspectorDock, m_eventDock);
    tabifyDockWidget(m_rollupInspectorDock, m_unityToolsDock);
    tabifyDockWidget(m_rollupInspectorDock, m_physicsInspectorDock);
#if IRCRY_EDITOR_HAS_WORLD_TOOLS
    if (m_worldToolsDock) tabifyDockWidget(m_rollupInspectorDock, m_worldToolsDock);
#endif
#if IRCRY_EDITOR_HAS_PREFABS
    if (m_prefabEditorDock) tabifyDockWidget(m_rollupInspectorDock, m_prefabEditorDock);
#endif

    // Bottom workbench: Track View, Flow Graph, Console, Script and diagnostics.
    addDockWidget(Qt::BottomDockWidgetArea, m_trackViewDock);
    addDockWidget(Qt::BottomDockWidgetArea, m_flowGraphDock);
    addDockWidget(Qt::BottomDockWidgetArea, m_consoleDock);
    addDockWidget(Qt::BottomDockWidgetArea, m_scriptEditorDock);
    tabifyDockWidget(m_trackViewDock, m_flowGraphDock);
    tabifyDockWidget(m_trackViewDock, m_consoleDock);
    tabifyDockWidget(m_trackViewDock, m_scriptEditorDock);
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    if (m_diagnosticsDock) {
        addDockWidget(Qt::BottomDockWidgetArea, m_diagnosticsDock);
        tabifyDockWidget(m_trackViewDock, m_diagnosticsDock);
    }
#endif
    tabifyDockWidget(m_trackViewDock, m_sandboxFeaturesDock);

    // The feature catalogue is available from Window/View but does not displace
    // production panels in the default workspace.
    m_sandboxFeaturesDock->hide();
    m_rollupInspectorDock->show();
    m_assetBrowserDock->show();
    m_trackViewDock->show();
    m_assetBrowserDock->raise();
    m_trackViewDock->raise();

    // Match the supplied 1280x720 minimum-size layout: compact object palette,
    // larger scene tree, narrow browser/property columns and a shallow timeline.
    resizeDocks({m_createObjectsDock, m_outlinerDock}, {230, 520}, Qt::Vertical);
    resizeDocks({m_createObjectsDock, m_outlinerDock}, {238, 238}, Qt::Horizontal);
    resizeDocks({m_assetBrowserDock, m_rollupInspectorDock}, {270, 300}, Qt::Horizontal);
    resizeDocks({m_trackViewDock}, {235}, Qt::Vertical);

}

void MainWindow::setupMenusAndToolbar() {
    auto* bar = menuBar();
    if (bar == nullptr) {
        return;
    }
    // --- File Menu ---
    auto* fileMenu = bar->addMenu(QStringLiteral("&File"));
    auto* openProjectAction = fileMenu->addAction(QStringLiteral("Open Project (.eproj)..."), this, &MainWindow::onOpenProjectClicked);
    openProjectAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+O")));
    auto* buildSettingsAction = fileMenu->addAction(QStringLiteral("Build Settings…"), this, [this]() {
        if (m_rev6ToolsWidget) { m_rev6ToolsWidget->activateToolPage(QStringLiteral("Project / Recovery")); m_rev6ToolsWidget->showBuildSettings(); }
    });
    buildSettingsAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+B")));
    auto* newAction = fileMenu->addAction(QStringLiteral("&New Scene"), this, [this]() {
        if (m_undoStack != nullptr) m_undoStack->clear();
        m_sceneService.populateDefaultScene();
        m_sceneService.scene2D().populateDefault2DScene();
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
        if (m_scene2DWidget != nullptr) m_scene2DWidget->rebuildTree();
        if (m_viewport2D != nullptr) m_viewport2D->update();
#endif
        onSceneInitialized();
        core::Logger::instance().info("3D & 2D scenes reset to defaults.");
    });
    newAction->setShortcut(QKeySequence::New);

    auto* openAction = fileMenu->addAction(QStringLiteral("&Open Level (.elevel)..."), this, &MainWindow::onOpenLevelClicked);
    openAction->setShortcut(QKeySequence::Open);

    auto* saveAction = fileMenu->addAction(QStringLiteral("&Save Level (.elevel)..."), this, &MainWindow::onSaveLevelClicked);
    auto* exportGameAction = fileMenu->addAction(QStringLiteral("&Export Game..."), this, &MainWindow::onExportGameClicked);
    exportGameAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+E")));
    saveAction->setShortcut(QKeySequence::Save);

    fileMenu->addSeparator();
    auto* exitAction = fileMenu->addAction(QStringLiteral("E&xit"), this, &QWidget::close);
    exitAction->setShortcut(QKeySequence::Quit);

    // --- Edit Menu (QUndoStack) ---
    auto* editMenu = bar->addMenu(QStringLiteral("&Edit"));
    QAction* undoAction = m_undoStack != nullptr ? m_undoStack->createUndoAction(this, QStringLiteral("&Undo")) : nullptr;
    QAction* redoAction = m_undoStack != nullptr ? m_undoStack->createRedoAction(this, QStringLiteral("&Redo")) : nullptr;
    if (undoAction != nullptr) {
        undoAction->setShortcut(QKeySequence::Undo);
        editMenu->addAction(undoAction);
    }
    if (redoAction != nullptr) {
        redoAction->setShortcut(QKeySequence::Redo);
        editMenu->addAction(redoAction);
    }
    auto* undoHistoryAction = editMenu->addAction(QStringLiteral("Undo History..."), this, [this]() {
        if (m_undoStack == nullptr) return;
        auto* dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose, true);
        dialog->setWindowTitle(QStringLiteral("Undo History"));
        dialog->resize(340, 480);
        auto* layout = new QVBoxLayout(dialog);
        auto* view = new QUndoView(m_undoStack, dialog);
        view->setEmptyLabel(QStringLiteral("No editor actions yet"));
        layout->addWidget(view);
        dialog->show();
    });
    undoHistoryAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+Z")));
    editMenu->addSeparator();
    auto* deleteAction = editMenu->addAction(
        QStringLiteral("&Delete Selected"),
        this,
        &MainWindow::onDeleteSelectedRequested
    );
    deleteAction->setShortcut(QKeySequence::Delete);
    editMenu->addSeparator();
    auto* cutAction = editMenu->addAction(QStringLiteral("Cut Selected"), this, [this]() {
        QString error;
        if (!copySelectedEntitiesToClipboard(&error)) {
            QMessageBox::warning(this, QStringLiteral("Cut Selection"), error);
            return;
        }
        onDeleteSelectedRequested();
    });
    cutAction->setShortcut(QKeySequence::Cut);
    auto* copyAction = editMenu->addAction(QStringLiteral("Copy Selected"), this, [this]() {
        QString error;
        if (!copySelectedEntitiesToClipboard(&error))
            QMessageBox::warning(this, QStringLiteral("Copy Selection"), error);
        else
            statusBar()->showMessage(QStringLiteral("Copied %1 scene entities").arg(
                static_cast<qulonglong>(m_entityClipboardEntityCount)), 4000);
    });
    // Clone is the legacy Sandbox Ctrl+C operation. Copy remains available in
    // the Edit menu so text editors and the explicit scene command are not
    // forced to share a conflicting global shortcut.
    auto* pasteAction = editMenu->addAction(QStringLiteral("Paste Entities"), this, [this]() {
        pasteEntitiesFromClipboard();
    });
    pasteAction->setShortcut(QKeySequence::Paste);
    auto* duplicateAction = editMenu->addAction(QStringLiteral("Duplicate Selected"), this, [this]() {
        duplicateSelectedEntities();
    });
    duplicateAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    auto* cloneAction = editMenu->addAction(QStringLiteral("Clone Selected"), this, [this]() {
        duplicateSelectedEntities({3.0f, 0.0f, 3.0f});
    });
    cloneAction->setShortcut(QKeySequence::Copy);
    editMenu->addSeparator();
    auto* holdAction = editMenu->addAction(QStringLiteral("Hold Scene"), this, [this]() {
        bool hold2D = false;
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
        hold2D = m_viewportModeTabs != nullptr && m_viewport2D != nullptr &&
                 m_viewportModeTabs->currentWidget() == m_viewport2D;
#endif
        const QString suffix = hold2D ? QStringLiteral(".tscn") : QStringLiteral(".elevel");
        auto* holdFile = new QTemporaryFile(
            QDir::tempPath() + QStringLiteral("/irrcry_hold_XXXXXX") + suffix, this);
        holdFile->setAutoRemove(true);
        if (!holdFile->open()) {
            QMessageBox::warning(this, QStringLiteral("Hold Scene"),
                QStringLiteral("Could not create a temporary scene snapshot: %1").arg(holdFile->errorString()));
            delete holdFile;
            return;
        }
        const QString path = holdFile->fileName();
        holdFile->close();
        std::string error;
        bool saved = false;
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
        if (hold2D) saved = m_sceneService.scene2D().saveTscnToFile(path.toUtf8().toStdString(), {}, &error);
        else
#endif
            saved = m_sceneService.saveLevelToFile(path.toUtf8().toStdString(), &error);
        if (!saved) {
            QMessageBox::warning(this, QStringLiteral("Hold Scene"), QString::fromStdString(error));
            delete holdFile;
            return;
        }
        if (m_holdSnapshotFile != nullptr) delete m_holdSnapshotFile;
        m_holdSnapshotFile = holdFile;
        m_holdSnapshotIs2D = hold2D;
        statusBar()->showMessage(hold2D
            ? QStringLiteral("2D scene held for this editor session")
            : QStringLiteral("3D scene held for this editor session"), 5000);
    });
    holdAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+H")));
    auto* fetchAction = editMenu->addAction(QStringLiteral("Fetch Held Scene"), this, [this]() {
        if (m_holdSnapshotFile == nullptr || !QFileInfo::exists(m_holdSnapshotFile->fileName())) {
            QMessageBox::information(this, QStringLiteral("Fetch Held Scene"),
                QStringLiteral("No held scene exists in this editor session."));
            return;
        }
        const QString sceneKind = m_holdSnapshotIs2D ? QStringLiteral("2D") : QStringLiteral("3D");
        if (QMessageBox::question(this, QStringLiteral("Fetch Held Scene"),
                QStringLiteral("Replace the current %1 scene with the held snapshot? Current undo history will be cleared.").arg(sceneKind),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        if (m_graphEditorWidget != nullptr) m_graphEditorWidget->stopSimulation();
        std::string error;
        bool loaded = false;
        if (m_holdSnapshotIs2D) {
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
            m_sceneService.scene2D().clear();
            const auto rootNode = m_sceneService.scene2D().instantiateTscnFromFile(
                m_holdSnapshotFile->fileName().toUtf8().toStdString(), {}, {}, &error);
            loaded = rootNode.isValid();
            if (loaded) {
                if (m_scene2DWidget != nullptr) {
                    m_scene2DWidget->rebuildTree();
                    m_scene2DWidget->setSelectedNode2D(rootNode);
                }
                if (m_viewport2D != nullptr) m_viewport2D->update();
                if (m_viewportModeTabs != nullptr && m_viewport2D != nullptr)
                    m_viewportModeTabs->setCurrentWidget(m_viewport2D);
            }
#else
            error = "The 2D scene editor is disabled in this build.";
#endif
        } else {
            loaded = m_sceneService.loadLevelFromFile(m_holdSnapshotFile->fileName().toUtf8().toStdString(), &error);
            if (loaded) {
                onSceneInitialized();
                if (m_viewportModeTabs != nullptr && m_viewport != nullptr)
                    m_viewportModeTabs->setCurrentWidget(m_viewport);
            }
        }
        if (!loaded) {
            QMessageBox::warning(this, QStringLiteral("Fetch Held Scene"), QString::fromStdString(error));
            return;
        }
        if (m_undoStack != nullptr) m_undoStack->clear();
        statusBar()->showMessage(QStringLiteral("Held %1 scene restored").arg(sceneKind), 5000);
    });
    fetchAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+F")));

    editMenu->addSeparator();
    auto* selectAllAction = editMenu->addAction(QStringLiteral("Select &All"), this, [this]() {
        if (m_outlinerWidget != nullptr) m_outlinerWidget->selectAllEntities();
    });
    selectAllAction->setShortcut(QKeySequence::SelectAll);
    auto* selectNoneAction = editMenu->addAction(QStringLiteral("Select &None"), this, [this]() {
        if (m_outlinerWidget != nullptr) m_outlinerWidget->selectNoEntities();
    });
    selectNoneAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+A")));
    auto* invertSelectionAction = editMenu->addAction(QStringLiteral("Invert Selection"), this, [this]() {
        if (m_outlinerWidget != nullptr) m_outlinerWidget->invertEntitySelection();
    });
    invertSelectionAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+I")));

    auto selectedSceneEntities = [this]() {
        std::vector<core::EntityId> ids = m_outlinerWidget != nullptr
            ? m_outlinerWidget->selectedEntities() : std::vector<core::EntityId>{};
        if (ids.empty() && m_selectedEntity.isValid()) ids.push_back(m_selectedEntity);
        return ids;
    };
    auto pushVisibilityBatch = [this](const std::vector<core::EntityId>& ids, bool visible, const QString& label) {
        if (m_undoStack == nullptr || ids.empty()) return;
        std::vector<std::pair<core::EntityId, bool>> changes;
        changes.reserve(ids.size());
        for (const auto id : ids) {
            const auto record = m_sceneService.getEntity(id);
            if (record && record->visible != visible) changes.emplace_back(id, record->visible);
        }
        if (changes.empty()) return;
        m_undoStack->beginMacro(label);
        for (const auto& [id, oldVisible] : changes) {
            m_undoStack->push(new SetEntityVisibleCommand(
                &m_sceneService, id, oldVisible, visible,
                [this](core::EntityId changedId) { onEntityMutated(changedId); },
                m_projectDeltaSink));
        }
        m_undoStack->endMacro();
    };
    auto* hideSelectionAction = editMenu->addAction(QStringLiteral("Hide Selection"), this, [selectedSceneEntities, pushVisibilityBatch]() {
        pushVisibilityBatch(selectedSceneEntities(), false, QStringLiteral("Hide Selection"));
    });
    hideSelectionAction->setShortcut(QKeySequence(QStringLiteral("H")));
    auto* unhideAllAction = editMenu->addAction(QStringLiteral("Unhide All"), this, [this, pushVisibilityBatch]() {
        std::vector<core::EntityId> ids;
        for (const auto& entity : m_sceneService.entities()) ids.push_back(entity.id);
        pushVisibilityBatch(ids, true, QStringLiteral("Unhide All"));
    });
    unhideAllAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+H")));

    // --- View & Workspaces Menu ---
    auto* viewMenu = bar->addMenu(QStringLiteral("&View"));
    auto addDockToggle = [viewMenu](QDockWidget* dock) {
        if (dock == nullptr) return;
        QAction* action = dock->toggleViewAction();
        const QString objectName = dock->objectName();
        const QHash<QString, QString> dockIcons{
            {QStringLiteral("CreateObjectsDock"), QStringLiteral("select_cursor")},
            {QStringLiteral("SceneOutlinerDock"), QStringLiteral("mesh_cube")},
            {QStringLiteral("Scene2DDock"), QStringLiteral("sprite_atlas")},
            {QStringLiteral("RollupInspectorDock"), QStringLiteral("flow_graph")},
            {QStringLiteral("TerrainEnvDock"), QStringLiteral("terrain")},
            {QStringLiteral("UnityToolsDock"), QStringLiteral("ik_animation")},
            {QStringLiteral("PhysicsInspectorDock"), QStringLiteral("collision_volume")},
            {QStringLiteral("Rev6ToolsDock"), QStringLiteral("material_graph")},
            {QStringLiteral("WorldToolsDock"), QStringLiteral("rotate_gizmo")},
            {QStringLiteral("DiagnosticsDock"), QStringLiteral("fps_profiler")},
            {QStringLiteral("PrefabEditorDock"), QStringLiteral("prefab_asset")},
            {QStringLiteral("ConsoleDock"), QStringLiteral("job_threads")},
            {QStringLiteral("FlowGraphDock"), QStringLiteral("flow_graph")},
            {QStringLiteral("ScriptEditorDock"), QStringLiteral("script_code")},
            {QStringLiteral("TrackViewDock"), QStringLiteral("time_ruler")},
            {QStringLiteral("AssetBrowserDock"), QStringLiteral("project_file")}
        };
        const auto it = dockIcons.constFind(objectName);
        if (it != dockIcons.cend()) action->setIcon(icons::get(it.value()));
        viewMenu->addAction(action);
    };
    addDockToggle(m_createObjectsDock);
    addDockToggle(m_outlinerDock);
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    addDockToggle(m_scene2DDock);
#endif
    addDockToggle(m_rollupInspectorDock);
    addDockToggle(m_physicsInspectorDock);
    addDockToggle(m_terrainEnvDock);
    addDockToggle(m_unityToolsDock);
    addDockToggle(m_rev6ToolsDock);
#if IRCRY_EDITOR_HAS_WORLD_TOOLS
    addDockToggle(m_worldToolsDock);
#endif
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    addDockToggle(m_diagnosticsDock);
#endif
#if IRCRY_EDITOR_HAS_PREFABS
    addDockToggle(m_prefabEditorDock);
#endif
    addDockToggle(m_consoleDock);
    addDockToggle(m_flowGraphDock);
    addDockToggle(m_scriptEditorDock);
    addDockToggle(m_trackViewDock);
    addDockToggle(m_assetBrowserDock);
    addDockToggle(m_sandboxFeaturesDock);
    viewMenu->addSeparator();

    auto* workspaceMenu = viewMenu->addMenu(QStringLiteral("&Workspaces"));
    workspaceMenu->addAction(QStringLiteral("Save Layout As…"), this, &MainWindow::saveWorkspaceLayout);
    workspaceMenu->addAction(QStringLiteral("Load Layout…"), this, &MainWindow::loadWorkspaceLayout);
    workspaceMenu->addAction(QStringLiteral("Rename Layout…"), this, &MainWindow::renameWorkspaceLayout);
    workspaceMenu->addAction(QStringLiteral("Delete Layout…"), this, &MainWindow::deleteWorkspaceLayout);
    workspaceMenu->addSeparator();
    workspaceMenu->addAction(QStringLiteral("Reset Default Workspace"), this, &MainWindow::resetDefaultLayout);

    auto* skinMenu = viewMenu->addMenu(QStringLiteral("Editor Skin"));
    auto* skinGroup = new QActionGroup(skinMenu);
    skinGroup->setExclusive(true);
    const QStringList skinNames{QStringLiteral("System"), QStringLiteral("Dark"), QStringLiteral("Light")};
    QSettings skinSettings;
    skinSettings.beginGroup(QLatin1String(kSettingsGroupWindow));
    const QString savedSkin = skinSettings.value(QStringLiteral("skin"), QStringLiteral("Dark")).toString();
    skinSettings.endGroup();
    for (const QString& skin : skinNames) {
        auto* action = skinMenu->addAction(skin);
        action->setCheckable(true);
        action->setChecked(skin.compare(savedSkin, Qt::CaseInsensitive) == 0);
        skinGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, skin]() { applyEditorSkin(skin); });
    }
    applyEditorSkin(savedSkin);

    // --- Viewport Menu ---
    auto* viewportMenu = bar->addMenu(QStringLiteral("View&port"));
    m_gridAction = viewportMenu->addAction(QStringLiteral("Show Editor Grid"));
    m_gridAction->setCheckable(true);
    m_gridAction->setChecked(true);
    if (m_viewport != nullptr) {
        connect(m_gridAction, &QAction::toggled, m_viewport, &IrrViewportWidget::setGridVisible);
    }

    m_physicsDebugDrawAction = viewportMenu->addAction(QStringLiteral("Physics Debug-Draw"));
    m_physicsDebugDrawAction->setCheckable(true);
    m_physicsDebugDrawAction->setChecked(core::CVarSystem::instance().getBool("r_physicsDebugDraw", false));
    connect(m_physicsDebugDrawAction, &QAction::toggled, this, [this](bool enabled) {
        core::CVarSystem::instance().setBool("r_physicsDebugDraw", enabled);
        if (m_physicsInspectorWidget != nullptr) {
            m_physicsInspectorWidget->syncDebugDrawCheckbox();
        }
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
        if (m_viewport2D != nullptr) m_viewport2D->update();
#endif
    });

    m_multiViewAction = viewportMenu->addAction(QStringLiteral("Quad Multi-View (4x)"));
    m_multiViewAction->setCheckable(true);
    m_multiViewAction->setChecked(false);
    if (m_viewport != nullptr) {
        connect(m_multiViewAction, &QAction::toggled, m_viewport, &IrrViewportWidget::setMultiViewportEnabled);
    }

    m_demoSpinAction = viewportMenu->addAction(QStringLiteral("Rotate Default Cube"));
    m_demoSpinAction->setCheckable(true);
    m_demoSpinAction->setChecked(false);
    if (m_viewport != nullptr) {
        connect(m_demoSpinAction, &QAction::toggled, m_viewport, &IrrViewportWidget::setDemoSpinEnabled);
    }

    viewportMenu->addSeparator();
    m_gridSnapAction = viewportMenu->addAction(QStringLiteral("Grid Snap"));
    m_gridSnapAction->setCheckable(true);
    connect(m_gridSnapAction, &QAction::toggled, this, &MainWindow::onSnapToggled);

    m_angleSnapAction = viewportMenu->addAction(QStringLiteral("Angle Snap"));
    m_angleSnapAction->setCheckable(true);
    connect(m_angleSnapAction, &QAction::toggled, this, &MainWindow::onSnapToggled);

    viewportMenu->addSeparator();
    auto* focusAction = viewportMenu->addAction(QStringLiteral("Focus Selected (F)"), this, [this]() {
        if (m_viewport != nullptr) {
            m_viewport->focusOnEntity(m_selectedEntity);
        }
    });
    auto* resetCamAction = m_viewport != nullptr
        ? viewportMenu->addAction(QStringLiteral("Reset Camera"), m_viewport, &IrrViewportWidget::resetCamera)
        : viewportMenu->addAction(QStringLiteral("Reset Camera"));

    // --- Build / Play / Debug menus from the reference UI ---
    auto* buildMenu = bar->addMenu(QStringLiteral("&Build"));
    buildMenu->addAction(buildSettingsAction);
    buildMenu->addAction(exportGameAction);

    auto* playMenu = bar->addMenu(QStringLiteral("&Play"));
    auto* debugMenu = bar->addMenu(QStringLiteral("&Debug"));
    if (m_physicsDebugDrawAction) debugMenu->addAction(m_physicsDebugDrawAction);
    if (m_consoleDock) debugMenu->addAction(m_consoleDock->toggleViewAction());
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    if (m_diagnosticsDock) debugMenu->addAction(m_diagnosticsDock->toggleViewAction());
#endif
    if (m_flowGraphDock) debugMenu->addAction(m_flowGraphDock->toggleViewAction());

    // --- Individual editor tools (one canonical QAction per tool ID) ---
    auto* toolsMenu = bar->addMenu(QStringLiteral("&Tools"));
    auto* windowMenu = bar->addMenu(QStringLiteral("&Window"));

    auto registerToolAction = [this, toolsMenu, windowMenu](const QString& id, QAction* action,
                                                             bool addToWindowMenu) -> QAction* {
        if (id.isEmpty() || action == nullptr) return nullptr;
        if (m_toolActions.contains(id)) {
            // Duplicate IDs are programming errors: keep the original action and never
            // create a second command with ambiguous shortcut/activation semantics.
            core::Logger::instance().error(QStringLiteral("Duplicate editor tool QAction ID: %1").arg(id).toStdString());
            action->deleteLater();
            return m_toolActions.value(id);
        }
        action->setObjectName(QStringLiteral("tool.%1").arg(id));
        action->setData(id);
        action->setShortcutContext(Qt::WindowShortcut);
        m_toolActions.insert(id, action);
        toolsMenu->addAction(action);
        if (addToWindowMenu) windowMenu->addAction(action);
        return action;
    };

    auto addToolAction = [this, &registerToolAction](const QString& id, const QString& label,
                                                    const QString& iconName,
                                                    std::function<void()> handler,
                                                    bool addToWindowMenu = false) -> QAction* {
        auto* action = new QAction(icons::get(iconName), label, this);
        action->setText(label);
        action->setToolTip(label);
        QAction* canonical = registerToolAction(id, action, addToWindowMenu);
        if (canonical != action) return canonical;
        connect(action, &QAction::triggered, this, [handler = std::move(handler)]() {
            if (handler) handler();
        });
        return action;
    };

    auto showDock = [](QDockWidget* dock) {
        if (dock == nullptr) return;
        dock->show();
        dock->raise();
        dock->activateWindow();
    };
    auto addDockTool = [this, &addToolAction, &showDock](const QString& id, const QString& label,
                                                        const QString& iconName, QDockWidget* dock,
                                                        std::function<void()> activate = {}) -> QAction* {
        return addToolAction(id, label, iconName, [dock, activate = std::move(activate), showDock]() {
            showDock(dock);
            if (activate) activate();
        }, true);
    };

    toolsMenu->addSection(QStringLiteral("Scene & Objects"));
    // The creation palette owns the actual QAction objects; these are also the
    // default actions of the icon buttons inside Create Objects.
    if (m_createObjectsWidget != nullptr) {
        const auto creationActions = m_createObjectsWidget->findChildren<QAction*>();
        for (QAction* action : creationActions) {
            if (action == nullptr || !action->objectName().startsWith(QStringLiteral("tool.create."))) continue;
            const QString id = action->objectName().mid(QStringLiteral("tool.").size());
            action->setToolTip(QStringLiteral("Create %1").arg(action->text()));
            registerToolAction(id, action, false);
        }
    }
    addDockTool(QStringLiteral("scene.create_objects"), QStringLiteral("Create Objects Palette"),
                QStringLiteral("select_cursor"), m_createObjectsDock);
    addDockTool(QStringLiteral("scene.outliner"), QStringLiteral("Scene Explorer / Outliner"),
                QStringLiteral("mesh_cube"), m_outlinerDock);
    addDockTool(QStringLiteral("scene.inspector"), QStringLiteral("Entity Inspector / Properties"),
                QStringLiteral("flow_graph"), m_rollupInspectorDock);
    addDockTool(QStringLiteral("scene.asset_browser"), QStringLiteral("Asset Browser"),
                QStringLiteral("project_file"), m_assetBrowserDock);
    addToolAction(QStringLiteral("asset.create_import"), QStringLiteral("Create / Import Asset…"),
                  QStringLiteral("sprite_atlas"), [this]() { showAssetCreator(); }, true);
    addToolAction(QStringLiteral("asset.import_workbench"), QStringLiteral("Asset Import / Properties Workbench…"),
                  QStringLiteral("cmake_build"), [this]() { showAssetWorkbench(); }, true);
#if IRCRY_EDITOR_HAS_AUTHORING
    addDockTool(QStringLiteral("authoring.advanced_suite"), QStringLiteral("Advanced Authoring Suite (Designer / AI / Character / ACE)"),
                QStringLiteral("material_graph"), m_authoringSuiteDock);
#endif
    addToolAction(QStringLiteral("plugins.manager"), QStringLiteral("Editor Plugin & Asset Database Manager…"),
                  QStringLiteral("refresh"), [this]() { showPluginManager(); }, true);
    toolsMenu->addSeparator();
    toolsMenu->addAction(QStringLiteral("Customize Quick Access Bar…"), this, &MainWindow::customizeQuickAccessBar);
    toolsMenu->addAction(QStringLiteral("Customize Keyboard Shortcuts…"), this, &MainWindow::customizeKeyboard);
    toolsMenu->addAction(QStringLiteral("Import Shortcut Profile…"), this, &MainWindow::importShortcutProfile);
    toolsMenu->addAction(QStringLiteral("Export Shortcut Profile…"), this, &MainWindow::exportShortcutProfile);
    toolsMenu->addAction(QStringLiteral("Configure Toolbox Macros…"), this, &MainWindow::configureToolboxMacros);

    toolsMenu->addSection(QStringLiteral("Viewport & Transform"));
    auto registerExisting = [&registerToolAction](const QString& id, QAction* action, bool inWindow = false) {
        if (action == nullptr) return;
        action->setToolTip(action->toolTip().isEmpty() ? action->text() : action->toolTip());
        registerToolAction(id, action, inWindow);
    };
    registerExisting(QStringLiteral("viewport.grid"), m_gridAction);
    registerExisting(QStringLiteral("viewport.physics_debug_draw"), m_physicsDebugDrawAction);
    registerExisting(QStringLiteral("viewport.quad_view"), m_multiViewAction);
    registerExisting(QStringLiteral("viewport.demo_spin"), m_demoSpinAction);
    registerExisting(QStringLiteral("viewport.grid_snap"), m_gridSnapAction);
    registerExisting(QStringLiteral("viewport.angle_snap"), m_angleSnapAction);
    registerExisting(QStringLiteral("viewport.focus_selected"), focusAction);
    registerExisting(QStringLiteral("viewport.reset_camera"), resetCamAction);

    toolsMenu->addSection(QStringLiteral("2D Scene & Tilemap Tools"));
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    addDockTool(QStringLiteral("scene2d.editor"), QStringLiteral("2D Scene Editor / Node Inspector"),
                QStringLiteral("sprite_atlas"), m_scene2DDock);
    struct Tool2DAction { const char* id; const char* label; Viewport2DTool mode; const char* icon; };
    static constexpr Tool2DAction tools2D[] = {
        {"scene2d.select_drag", "2D Select / Drag", Viewport2DTool::SelectAndDrag, "viewport_2d3d"},
        {"scene2d.paint_grass", "Tile Paint: Grass Auto-Tile", Viewport2DTool::PaintGrassAutoTile, "sprite_atlas"},
        {"scene2d.paint_one_way", "Tile Paint: One-Way Platform", Viewport2DTool::PaintOneWayPlatform, "box2d_box"},
        {"scene2d.paint_solid", "Tile Paint: Solid Stone", Viewport2DTool::PaintSolidStone, "terrain_sculpt"},
        {"scene2d.paint_hazard", "Tile Paint: Hazard Lava", Viewport2DTool::PaintHazardLava, "decal"},
        {"scene2d.erase_tile", "Tile Eraser", Viewport2DTool::EraseTile, "delta_journal"},
        {"scene2d.nav_path_test", "Navigation 2D A* Path Test", Viewport2DTool::TestNavPath, "navmesh"}
    };
    auto* scene2DToolGroup = new QActionGroup(this);
    scene2DToolGroup->setExclusive(true);
    for (const auto& entry : tools2D) {
        auto* action = addToolAction(QString::fromLatin1(entry.id), QString::fromLatin1(entry.label),
                                     QString::fromLatin1(entry.icon), [this, mode = entry.mode]() {
            if (m_scene2DDock != nullptr) { m_scene2DDock->show(); m_scene2DDock->raise(); }
            if (m_scene2DWidget != nullptr) m_scene2DWidget->setActiveTool(mode);
        });
        if (action != nullptr) {
            action->setCheckable(true);
            scene2DToolGroup->addAction(action);
            if (entry.mode == Viewport2DTool::SelectAndDrag) action->setChecked(true);
        }
    }
#endif

    toolsMenu->addSection(QStringLiteral("Terrain & World Authoring"));
    addDockTool(QStringLiteral("terrain.heightfield_sculpt"), QStringLiteral("Terrain Sculpt / Heightfield"),
                QStringLiteral("terrain"), m_terrainEnvDock, [this]() {
        if (m_terrainEnvWidget) m_terrainEnvWidget->activateToolPage(QStringLiteral("Terrain"));
    });
    addDockTool(QStringLiteral("terrain.environment_time_of_day"), QStringLiteral("Environment / Time of Day / Fog / Wind"),
                QStringLiteral("terrain"), m_terrainEnvDock, [this]() {
        if (m_terrainEnvWidget) m_terrainEnvWidget->activateToolPage(QStringLiteral("Environment"));
    });
    addDockTool(QStringLiteral("terrain.performance_cvars"), QStringLiteral("Terrain Performance / Engine CVars"),
                QStringLiteral("fps_profiler"), m_terrainEnvDock, [this]() {
        if (m_terrainEnvWidget) m_terrainEnvWidget->activateToolPage(QStringLiteral("Profiler / CVars"));
    });
#if IRCRY_EDITOR_HAS_WORLD_TOOLS
    addDockTool(QStringLiteral("world.foliage_scatter"), QStringLiteral("Foliage Scatter Tool"),
                QStringLiteral("sprite_atlas"), m_worldToolsDock, [this]() {
        if (m_worldToolsWidget) m_worldToolsWidget->focusTool(QStringLiteral("world.scatterFoliage"));
    });
    addDockTool(QStringLiteral("world.prop_scatter"), QStringLiteral("Prop Scatter Tool"),
                QStringLiteral("wireframe_mesh"), m_worldToolsDock, [this]() {
        if (m_worldToolsWidget) m_worldToolsWidget->focusTool(QStringLiteral("world.scatterProps"));
    });
    addDockTool(QStringLiteral("world.terrain_brush"), QStringLiteral("World Terrain / Splat Brush"),
                QStringLiteral("terrain"), m_worldToolsDock, [this]() {
        if (m_worldToolsWidget) m_worldToolsWidget->focusTool(QStringLiteral("world.applyTerrain"));
    });
    addDockTool(QStringLiteral("world.spline_placement"), QStringLiteral("Spline / Road / River / Fence Placement"),
                QStringLiteral("rotate_gizmo"), m_worldToolsDock, [this]() {
        if (m_worldToolsWidget) m_worldToolsWidget->focusTool(QStringLiteral("world.placeSpline"));
    });
    addDockTool(QStringLiteral("world.surface_decal"), QStringLiteral("Surface Decal Placement"),
                QStringLiteral("decal"), m_worldToolsDock, [this]() {
        if (m_worldToolsWidget) m_worldToolsWidget->focusTool(QStringLiteral("world.placeDecal"));
    });
#endif

    toolsMenu->addSection(QStringLiteral("Physics & Prefabs"));
    addDockTool(QStringLiteral("physics.rigid_body"), QStringLiteral("Rigid Body / Collider Inspector"),
                QStringLiteral("collision_volume"), m_physicsInspectorDock, [this]() {
        if (m_physicsInspectorWidget) m_physicsInspectorWidget->focusTool(QStringLiteral("physics.rigidBody"));
    });
    addDockTool(QStringLiteral("physics.debug_queries"), QStringLiteral("Physics Debug Draw / Raycast Queries"),
                QStringLiteral("box2d_box"), m_physicsInspectorDock, [this]() {
        if (m_physicsInspectorWidget) m_physicsInspectorWidget->focusTool(QStringLiteral("physics.debugQueries"));
    });
    addDockTool(QStringLiteral("physics.solver_telemetry"), QStringLiteral("Physics Solver Telemetry / Benchmarks"),
                QStringLiteral("fps_profiler"), m_physicsInspectorDock, [this]() {
        if (m_physicsInspectorWidget) m_physicsInspectorWidget->focusTool(QStringLiteral("physics.telemetry"));
    });
#if IRCRY_EDITOR_HAS_PREFABS
    addDockTool(QStringLiteral("prefab.asset_editor"), QStringLiteral("Prefab Asset Editor"),
                QStringLiteral("prefab_asset"), m_prefabEditorDock, [this]() {
        if (m_prefabEditorWidget) m_prefabEditorWidget->focusTool(QStringLiteral("prefab.asset"));
    });
    addDockTool(QStringLiteral("prefab.hierarchy"), QStringLiteral("Prefab Hierarchy Editor"),
                QStringLiteral("mesh_cube"), m_prefabEditorDock, [this]() {
        if (m_prefabEditorWidget) m_prefabEditorWidget->focusTool(QStringLiteral("prefab.hierarchy"));
    });
    addDockTool(QStringLiteral("prefab.property_overrides"), QStringLiteral("Prefab Property Overrides"),
                QStringLiteral("flow_graph"), m_prefabEditorDock, [this]() {
        if (m_prefabEditorWidget) m_prefabEditorWidget->focusTool(QStringLiteral("prefab.override"));
    });
    addDockTool(QStringLiteral("prefab.nested_instances"), QStringLiteral("Nested Prefab Instances"),
                QStringLiteral("prefab_asset"), m_prefabEditorDock, [this]() {
        if (m_prefabEditorWidget) m_prefabEditorWidget->focusTool(QStringLiteral("prefab.nested"));
    });
    addDockTool(QStringLiteral("prefab.validation"), QStringLiteral("Prefab Inheritance Validator"),
                QStringLiteral("crash_reporter"), m_prefabEditorDock, [this]() {
        if (m_prefabEditorWidget) m_prefabEditorWidget->focusTool(QStringLiteral("prefab.validate"));
    });
#endif

    toolsMenu->addSection(QStringLiteral("Graph, Events, Scripting & Animation"));
    addDockTool(QStringLiteral("events.level_event_editor"), QStringLiteral("Level Event Editor"),
                QStringLiteral("event_trigger"), m_eventDock);
    addDockTool(QStringLiteral("graph.flow_editor"), QStringLiteral("Flow Graph / Node Editor"),
                QStringLiteral("flow_graph"), m_flowGraphDock);
    addDockTool(QStringLiteral("script.node2d_editor"), QStringLiteral("2D Script Editor"),
                QStringLiteral("script_code"), m_scriptEditorDock, [this]() {
        if (m_scriptEditorWidget) m_scriptEditorWidget->focusTool(QStringLiteral("script.node2dEditor"));
    });
    addDockTool(QStringLiteral("script.eclass_codegen"), QStringLiteral(".eclass Class Graph / Lua & C++ Code Generation"),
                QStringLiteral("flow_graph"), m_scriptEditorDock, [this]() {
        if (m_scriptEditorWidget) m_scriptEditorWidget->focusTool(QStringLiteral("script.eclass"));
    });
    addDockTool(QStringLiteral("animation.track_view"), QStringLiteral("Animation TrackView / Sequencer"),
                QStringLiteral("time_ruler"), m_trackViewDock);
    addDockTool(QStringLiteral("console.log_console"), QStringLiteral("Log / Command Console"),
                QStringLiteral("job_threads"), m_consoleDock);

    toolsMenu->addSection(QStringLiteral("Shaders, Materials, Input & Runtime UI"));
    addDockTool(QStringLiteral("shader.language_editor"), QStringLiteral("Shader Language Editor / Compiler"),
                QStringLiteral("material_graph"), m_rev6ToolsDock, [this]() {
        if (m_rev6ToolsWidget) m_rev6ToolsWidget->activateToolPage(QStringLiteral("Shader Language"));
    });
    addDockTool(QStringLiteral("material.graph_editor"), QStringLiteral("Material Graph Editor / Compiler"),
                QStringLiteral("material_graph"), m_rev6ToolsDock, [this]() {
        if (m_rev6ToolsWidget) m_rev6ToolsWidget->activateToolPage(QStringLiteral("Material Graph"));
    });
    addDockTool(QStringLiteral("input.action_map_editor"), QStringLiteral("Input Action Map Editor"),
                QStringLiteral("job_threads"), m_rev6ToolsDock, [this]() {
        if (m_rev6ToolsWidget) m_rev6ToolsWidget->activateToolPage(QStringLiteral("Input Actions"));
    });
    addDockTool(QStringLiteral("ui.runtime_designer"), QStringLiteral("Runtime UI Designer"),
                QStringLiteral("sprite_2d"), m_rev6ToolsDock, [this]() {
        if (m_rev6ToolsWidget) m_rev6ToolsWidget->activateToolPage(QStringLiteral("Runtime UI Designer"));
    });
    addDockTool(QStringLiteral("project.manager_recovery"), QStringLiteral("Project Manager / Autosave / Recovery"),
                QStringLiteral("project_file"), m_rev6ToolsDock, [this]() {
        if (m_rev6ToolsWidget) m_rev6ToolsWidget->activateToolPage(QStringLiteral("Project / Recovery"));
    });

    toolsMenu->addSection(QStringLiteral("Workflow / Build Tools"));
    addDockTool(QStringLiteral("workflow.package_manager"), QStringLiteral("Package Manager / Addressables"),
                QStringLiteral("refresh"), m_unityToolsDock, [this]() {
        if (m_unityToolsWidget) m_unityToolsWidget->activateToolPage(QStringLiteral("UPM & Addressables"));
    });
    addDockTool(QStringLiteral("workflow.scriptable_objects"), QStringLiteral("ScriptableObject Data Assets"),
                QStringLiteral("project_file"), m_unityToolsDock, [this]() {
        if (m_unityToolsWidget) m_unityToolsWidget->focusTool(QStringLiteral("unity.scriptableObjects"));
    });
    addDockTool(QStringLiteral("workflow.prefab_variants"), QStringLiteral("Prefab Variants / Overrides"),
                QStringLiteral("prefab_asset"), m_unityToolsDock, [this]() {
        if (m_unityToolsWidget) m_unityToolsWidget->focusTool(QStringLiteral("unity.prefabVariants"));
    });
    addDockTool(QStringLiteral("workflow.animator_controller"), QStringLiteral("Animator Controller / State Machine"),
                QStringLiteral("ik_animation"), m_unityToolsDock, [this]() {
        if (m_unityToolsWidget) m_unityToolsWidget->focusTool(QStringLiteral("unity.animator"));
    });
    addDockTool(QStringLiteral("workflow.coroutine_scheduler"), QStringLiteral("Coroutine Scheduler"),
                QStringLiteral("job_threads"), m_unityToolsDock, [this]() {
        if (m_unityToolsWidget) m_unityToolsWidget->focusTool(QStringLiteral("unity.coroutines"));
    });
    addDockTool(QStringLiteral("workflow.play_mode"), QStringLiteral("Fast Play Mode Settings"),
                QStringLiteral("play"), m_unityToolsDock, [this]() {
        if (m_unityToolsWidget) m_unityToolsWidget->focusTool(QStringLiteral("unity.playMode"));
    });
    addDockTool(QStringLiteral("workflow.build_profiles"), QStringLiteral("Build Profiles / Target Platform"),
                QStringLiteral("cmake_build"), m_unityToolsDock, [this]() {
        if (m_unityToolsWidget) m_unityToolsWidget->focusTool(QStringLiteral("unity.buildProfile"));
    });

#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    toolsMenu->addSection(QStringLiteral("Diagnostics & Performance"));
    addDockTool(QStringLiteral("diagnostics.profiler"), QStringLiteral("Live Profiler / Frame Pacing"),
                QStringLiteral("fps_profiler"), m_diagnosticsDock, [this]() {
        if (m_diagnosticsWidget) m_diagnosticsWidget->activateToolPage(QStringLiteral("Profiler"));
    });
    addDockTool(QStringLiteral("diagnostics.frame_debugger"), QStringLiteral("Pass-by-Pass Frame Debugger"),
                QStringLiteral("frame_debugger"), m_diagnosticsDock, [this]() {
        if (m_diagnosticsWidget) m_diagnosticsWidget->activateToolPage(QStringLiteral("Frame Debugger"));
    });
    addDockTool(QStringLiteral("diagnostics.crash_reports"), QStringLiteral("Crash Reports / Recovery Logs"),
                QStringLiteral("crash_reporter"), m_diagnosticsDock, [this]() {
        if (m_diagnosticsWidget) m_diagnosticsWidget->activateToolPage(QStringLiteral("Crash Reports"));
    });
#endif

    // One distinct QAction for every individual requirement in the attached
    // CRYENGINE Sandbox function plan. These catalog actions are grouped in
    // submenus to keep the everyday Tools menu navigable. A catalog action
    // always opens and selects its exact requirement; when a concrete editor
    // action already exists, that canonical action is invoked as well.
    if (m_sandboxFeaturesWidget != nullptr && m_sandboxFeaturesWidget->isCatalogValid()) {
        auto* sandboxCompatibilityMenu = toolsMenu->addMenu(QStringLiteral("CRYENGINE Sandbox Function Coverage"));
        QHash<QString, QMenu*> categoryMenus;
        for (const auto& feature : m_sandboxFeaturesWidget->features()) {
            QMenu* categoryMenu = categoryMenus.value(feature.groupId, nullptr);
            if (categoryMenu == nullptr) {
                categoryMenu = sandboxCompatibilityMenu->addMenu(feature.groupTitle);
                categoryMenus.insert(feature.groupId, categoryMenu);
            }
            const QString actionId = QStringLiteral("sandbox.feature.%1").arg(feature.id);
            auto* action = new QAction(feature.label, this);
            action->setObjectName(QStringLiteral("tool.%1").arg(actionId));
            action->setData(actionId);
            action->setToolTip(QStringLiteral("Open feature coverage entry: %1 (%2)")
                .arg(feature.label, feature.status));
            if (m_toolActions.contains(actionId)) {
                core::Logger::instance().error(QStringLiteral("Duplicate Sandbox feature QAction ID: %1")
                    .arg(actionId).toStdString());
                action->deleteLater();
                continue;
            }
            m_toolActions.insert(actionId, action);
            categoryMenu->addAction(action);
            connect(action, &QAction::triggered, this, [this, feature, action]() {
                if (m_sandboxFeaturesDock != nullptr) {
                    m_sandboxFeaturesDock->show();
                    m_sandboxFeaturesDock->raise();
                    m_sandboxFeaturesDock->activateWindow();
                }
                if (m_sandboxFeaturesWidget != nullptr) {
                    (void)m_sandboxFeaturesWidget->focusFeature(feature.id);
                }
                if (!feature.targetAction.isEmpty()) {
                    QAction* target = m_toolActions.value(feature.targetAction, nullptr);
                    if (target != nullptr && target != action) target->trigger();
                }
            });
        }
        connect(m_sandboxFeaturesWidget, &SandboxFeatureCatalogDock::openTargetRequested,
            this, [this](const QString& targetId) {
                QAction* target = m_toolActions.value(targetId, nullptr);
                if (target != nullptr) target->trigger();
                else if (statusBar()) statusBar()->showMessage(
                    QStringLiteral("No editor action is currently linked to '%1'. See the coverage entry for status.").arg(targetId), 5000);
            });
    } else {
        core::Logger::instance().error("CRYENGINE Sandbox feature catalog could not be loaded; feature actions were not registered.");
    }

    // Expose existing viewport tool actions in the Tools menu without creating
    // copies; menu, toolbar and shortcut all operate on the same QAction object.

    // The Window menu intentionally reuses the same individual QAction objects.
    // A dock with several modes has separate entries above rather than one composite label.

    // --- Help Menu ---
    auto* helpMenu = bar->addMenu(QStringLiteral("&Help"));
    helpMenu->addAction(QStringLiteral("View Latest Crash Log..."), this, &MainWindow::showLatestCrashLog);
    helpMenu->addSeparator();
    helpMenu->addAction(QStringLiteral("About IrrCry Editor"), this, &MainWindow::showAboutDialog);

    // --- Main Toolbar (CE Sandbox Style) ---
    m_mainToolBar = addToolBar(QStringLiteral("Main Toolbar"));
    m_mainToolBar->setObjectName(QStringLiteral("MainToolBar"));
    m_mainToolBar->setMovable(true);
    m_mainToolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_mainToolBar->setIconSize(QSize(24, 24));

    // Reuse the canonical QActions created by the menus. The toolbar must not
    // create duplicate commands with independent shortcuts or state.
    icons::apply(newAction, QStringLiteral("project_file"), QStringLiteral("New Scene"));
    icons::apply(openProjectAction, QStringLiteral("open_folder"), QStringLiteral("Open Project"));
    icons::apply(openAction, QStringLiteral("level_scene"), QStringLiteral("Open Level"));
    icons::apply(saveAction, QStringLiteral("save"), QStringLiteral("Save Level"));
    icons::apply(exportGameAction, QStringLiteral("build"), QStringLiteral("Export Game"));
    icons::apply(buildSettingsAction, QStringLiteral("project_settings"), QStringLiteral("Build Settings"));
    m_mainToolBar->addAction(newAction);
    m_mainToolBar->addAction(openProjectAction);
    m_mainToolBar->addAction(openAction);
    m_mainToolBar->addAction(saveAction);
    m_mainToolBar->addAction(buildSettingsAction);
    m_mainToolBar->addAction(exportGameAction);
    m_mainToolBar->addSeparator();

    if (undoAction != nullptr) {
        undoAction->setIcon(icons::get(QStringLiteral("undo")));
        undoAction->setToolTip(QStringLiteral("Undo"));
        m_mainToolBar->addAction(undoAction);
    }
    if (redoAction != nullptr) {
        redoAction->setIcon(icons::get(QStringLiteral("redo")));
        redoAction->setToolTip(QStringLiteral("Redo"));
        m_mainToolBar->addAction(redoAction);
    }
    m_mainToolBar->addSeparator();

    auto* gizmoGroup = new QActionGroup(this);
    gizmoGroup->setExclusive(true);

    auto makeGizmoBtn = [&](const QString& label, const QString& iconName, engine::GizmoMode mode) {
        QAction* act = m_mainToolBar->addAction(icons::get(iconName), label);
        act->setToolTip(label);
        act->setCheckable(true);
        gizmoGroup->addAction(act);
        connect(act, &QAction::triggered, this, [this, mode]() {
            onGizmoModeSelected(mode);
        });
        return act;
    };

    m_gizmoSelectAction = makeGizmoBtn(QStringLiteral("Select (1)"), QStringLiteral("select_cursor"), engine::GizmoMode::Select);
    m_gizmoMoveAction   = makeGizmoBtn(QStringLiteral("Move (2)"), QStringLiteral("translate_gizmo"), engine::GizmoMode::Move);
    m_gizmoRotateAction = makeGizmoBtn(QStringLiteral("Rotate (3)"), QStringLiteral("rotate_gizmo"), engine::GizmoMode::Rotate);
    m_gizmoScaleAction  = makeGizmoBtn(QStringLiteral("Scale (4)"), QStringLiteral("scale_gizmo"), engine::GizmoMode::Scale);
    m_gizmoSelectAction->setChecked(true);
    registerExisting(QStringLiteral("viewport.gizmo_select"), m_gizmoSelectAction);
    registerExisting(QStringLiteral("viewport.gizmo_move"), m_gizmoMoveAction);
    registerExisting(QStringLiteral("viewport.gizmo_rotate"), m_gizmoRotateAction);
    registerExisting(QStringLiteral("viewport.gizmo_scale"), m_gizmoScaleAction);

    m_mainToolBar->addSeparator();
    icons::apply(m_gridSnapAction, QStringLiteral("layout_grid"), QStringLiteral("Grid Snap"));
    icons::apply(m_angleSnapAction, QStringLiteral("rotate_gizmo"), QStringLiteral("Angle Snap"));
    icons::apply(m_multiViewAction, QStringLiteral("camera"), QStringLiteral("Quad Multi-View"));
    icons::apply(m_gridAction, QStringLiteral("layout_grid"), QStringLiteral("Show Editor Grid"));
    icons::apply(m_physicsDebugDrawAction, QStringLiteral("collision_volume"), QStringLiteral("Physics Debug-Draw"));
    icons::apply(focusAction, QStringLiteral("frame_selection"), QStringLiteral("Focus Selected"));
    icons::apply(resetCamAction, QStringLiteral("camera"), QStringLiteral("Reset Camera"));
    m_mainToolBar->addAction(m_gridSnapAction);
    m_mainToolBar->addAction(m_angleSnapAction);
    m_mainToolBar->addAction(m_multiViewAction);
    m_mainToolBar->addAction(m_gridAction);
    m_mainToolBar->addAction(m_physicsDebugDrawAction);
    m_mainToolBar->addAction(focusAction);
    m_mainToolBar->addAction(resetCamAction);

    m_mainToolBar->addSeparator();
    m_playSimulateAction = m_mainToolBar->addAction(icons::get(QStringLiteral("play")), QStringLiteral("Play / Simulate (Ctrl+G)"));
    m_playSimulateAction->setToolTip(QStringLiteral("Play / Simulate (Ctrl+G)"));
    m_playSimulateAction->setCheckable(true);
    m_playSimulateAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+G")));
    connect(m_playSimulateAction, &QAction::toggled, this, &MainWindow::onPlaySimulateToggled);
    playMenu->addAction(m_playSimulateAction);
    auto* stopSimulationAction = playMenu->addAction(icons::get(QStringLiteral("stop")), QStringLiteral("Stop Simulation"));
    stopSimulationAction->setToolTip(QStringLiteral("Stop the current editor simulation"));
    connect(stopSimulationAction, &QAction::triggered, this, [this]() {
        if (m_playSimulateAction && m_playSimulateAction->isChecked()) m_playSimulateAction->setChecked(false);
    });
    if (!m_toolActions.contains(QStringLiteral("viewport.play_simulate"))) {
        registerToolAction(QStringLiteral("viewport.play_simulate"), m_playSimulateAction, false);
    }
    viewportMenu->addSeparator();
    viewportMenu->addAction(m_playSimulateAction);

    m_mainToolBar->addSeparator();
    if (m_flowGraphDock != nullptr) {
        auto* flowGraphBtnAction = m_flowGraphDock->toggleViewAction();
        flowGraphBtnAction->setText(QStringLiteral("Flow Graph"));
        flowGraphBtnAction->setIcon(icons::get(QStringLiteral("flow_graph")));
        flowGraphBtnAction->setToolTip(QStringLiteral("Open Flow Graph Editor"));
        m_mainToolBar->addAction(flowGraphBtnAction);
    }

    m_quickAccessToolBar = new QToolBar(QStringLiteral("Quick Access"), this);
    addToolBar(Qt::TopToolBarArea, m_quickAccessToolBar);
    m_quickAccessToolBar->setObjectName(QStringLiteral("QuickAccessToolBar"));
    m_quickAccessToolBar->setMovable(true);
    m_quickAccessToolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_quickAccessToolBar->setIconSize(QSize(20, 20));
    viewMenu->addAction(m_quickAccessToolBar->toggleViewAction());
    reloadQuickAccessBar();

    m_macroToolBar = new QToolBar(QStringLiteral("Toolbox Macros"), this);
    addToolBar(Qt::TopToolBarArea, m_macroToolBar);
    m_macroToolBar->setObjectName(QStringLiteral("ToolboxMacrosToolBar"));
    m_macroToolBar->setMovable(true);
    reloadToolboxMacros();
    viewMenu->addAction(m_macroToolBar->toggleViewAction());
    applySavedShortcutProfile();
}

void MainWindow::reloadQuickAccessBar() {
    if (!m_quickAccessToolBar) return;
    m_quickAccessToolBar->clear();
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    const bool hasConfiguredQuickAccess = settings.contains(QStringLiteral("quickAccessActions"));
    QStringList ids = settings.value(QStringLiteral("quickAccessActions")).toStringList();
    settings.endGroup();
    if (!hasConfiguredQuickAccess) {
        ids = {QStringLiteral("scene.create_objects"), QStringLiteral("scene.outliner"),
               QStringLiteral("scene.inspector"), QStringLiteral("scene.asset_browser"),
               QStringLiteral("asset.create_import"), QStringLiteral("terrain.environment_time_of_day")};
    }
    QSet<QString> added;
    for (const QString& id : ids) {
        if (added.contains(id)) continue;
        QAction* action = m_toolActions.value(id, nullptr);
        if (!action || !action->isEnabled()) continue;
        m_quickAccessToolBar->addAction(action);
        added.insert(id);
    }
    m_quickAccessToolBar->setVisible(!added.isEmpty());
}

void MainWindow::customizeQuickAccessBar() {
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Customize Quick Access Bar"));
    dialog.resize(760, 500);
    auto* layout = new QVBoxLayout(&dialog);
    auto* columns = new QHBoxLayout();
    auto* available = new QListWidget(&dialog);
    auto* selected = new QListWidget(&dialog);
    available->setSelectionMode(QAbstractItemView::SingleSelection);
    selected->setSelectionMode(QAbstractItemView::SingleSelection);
    available->setSortingEnabled(true);
    auto* left = new QVBoxLayout();
    left->addWidget(new QLabel(QStringLiteral("Available actions"), &dialog));
    left->addWidget(available, 1);
    auto* right = new QVBoxLayout();
    right->addWidget(new QLabel(QStringLiteral("Quick Access order"), &dialog));
    right->addWidget(selected, 1);
    auto* center = new QVBoxLayout();
    center->addStretch(1);
    auto* add = new QPushButton(QStringLiteral("Add →"), &dialog);
    auto* remove = new QPushButton(QStringLiteral("← Remove"), &dialog);
    auto* up = new QPushButton(QStringLiteral("Move Up"), &dialog);
    auto* down = new QPushButton(QStringLiteral("Move Down"), &dialog);
    center->addWidget(add); center->addWidget(remove);
    center->addSpacing(12); center->addWidget(up); center->addWidget(down);
    center->addStretch(1);
    columns->addLayout(left, 1); columns->addLayout(center); columns->addLayout(right, 1);
    layout->addLayout(columns, 1);

    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    const bool hasConfiguredQuickAccess = settings.contains(QStringLiteral("quickAccessActions"));
    QStringList selectedIds = settings.value(QStringLiteral("quickAccessActions")).toStringList();
    settings.endGroup();
    if (!hasConfiguredQuickAccess) selectedIds = {QStringLiteral("scene.create_objects"), QStringLiteral("scene.outliner"),
        QStringLiteral("scene.inspector"), QStringLiteral("scene.asset_browser"), QStringLiteral("asset.create_import"),
        QStringLiteral("terrain.environment_time_of_day")};
    QSet<QString> selectedSet;
    for (const QString& id : selectedIds) selectedSet.insert(id);
    QStringList ids = m_toolActions.keys();
    ids.sort(Qt::CaseInsensitive);
    for (const QString& id : ids) {
        QAction* action = m_toolActions.value(id, nullptr);
        if (!action) continue;
        auto* item = new QListWidgetItem(QStringLiteral("%1  [%2]").arg(action->text(), id));
        item->setData(Qt::UserRole, id);
        if (selectedSet.contains(id)) selected->addItem(item); else available->addItem(item);
    }
    auto moveSelected = [](QListWidget* from, QListWidget* to) {
        if (!from->currentItem()) return;
        const int row = from->row(from->currentItem());
        QListWidgetItem* item = from->takeItem(row);
        to->addItem(item);
        to->setCurrentItem(item);
    };
    connect(add, &QPushButton::clicked, &dialog, [=]() { moveSelected(available, selected); });
    connect(remove, &QPushButton::clicked, &dialog, [=]() { moveSelected(selected, available); });
    connect(up, &QPushButton::clicked, &dialog, [=]() {
        const int row = selected->currentRow(); if (row <= 0) return;
        auto* item = selected->takeItem(row); selected->insertItem(row - 1, item); selected->setCurrentItem(item);
    });
    connect(down, &QPushButton::clicked, &dialog, [=]() {
        const int row = selected->currentRow(); if (row < 0 || row >= selected->count() - 1) return;
        auto* item = selected->takeItem(row); selected->insertItem(row + 1, item); selected->setCurrentItem(item);
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    QStringList result;
    for (int i = 0; i < selected->count(); ++i) result.push_back(selected->item(i)->data(Qt::UserRole).toString());
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.setValue(QStringLiteral("quickAccessActions"), result);
    settings.endGroup();
    settings.sync();
    reloadQuickAccessBar();
}

void MainWindow::applySavedShortcutProfile() {
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.beginGroup(QStringLiteral("ShortcutOverrides"));
    const QStringList keys = settings.childKeys();
    for (const QString& id : keys) {
        QAction* action = m_toolActions.value(id, nullptr);
        if (action) action->setShortcut(QKeySequence::fromString(settings.value(id).toString(), QKeySequence::PortableText));
    }
    settings.endGroup();
    settings.endGroup();
}

void MainWindow::customizeKeyboard() {
    QStringList ids = m_toolActions.keys();
    ids.sort(Qt::CaseInsensitive);
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Customize Keyboard Shortcuts"));
    dialog.resize(760, 600);
    auto* layout = new QVBoxLayout(&dialog);
    auto* table = new QTableWidget(static_cast<int>(ids.size()), 3, &dialog);
    table->setHorizontalHeaderLabels({QStringLiteral("Action"), QStringLiteral("Shortcut"), QStringLiteral("ID")});
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->setVisible(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    for (int row = 0; row < ids.size(); ++row) {
        const QString& id = ids.at(row);
        QAction* action = m_toolActions.value(id, nullptr);
        if (!action) continue;
        auto* label = new QTableWidgetItem(action->text());
        auto* idItem = new QTableWidgetItem(id);
        idItem->setFlags(idItem->flags() & ~Qt::ItemIsEditable);
        table->setItem(row, 0, label);
        auto* editor = new QKeySequenceEdit(action->shortcut(), table);
        table->setCellWidget(row, 1, editor);
        table->setItem(row, 2, idItem);
    }
    layout->addWidget(table, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;

    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.beginGroup(QStringLiteral("ShortcutOverrides"));
    settings.remove(QString{});
    for (int row = 0; row < table->rowCount(); ++row) {
        auto* idItem = table->item(row, 2);
        auto* editor = qobject_cast<QKeySequenceEdit*>(table->cellWidget(row, 1));
        if (!idItem || !editor) continue;
        const QString id = idItem->text();
        const QString shortcut = editor->keySequence().toString(QKeySequence::PortableText);
        QAction* action = m_toolActions.value(id, nullptr);
        if (action) action->setShortcut(editor->keySequence());
        settings.setValue(id, shortcut);
    }
    settings.endGroup(); settings.endGroup(); settings.sync();
}

void MainWindow::exportShortcutProfile() {
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export Shortcut Profile"),
        QStringLiteral("IrrCryShortcuts.json"), QStringLiteral("Shortcut Profile (*.json)"));
    if (path.isEmpty()) return;
    QJsonObject shortcuts;
    for (auto it = m_toolActions.cbegin(); it != m_toolActions.cend(); ++it) {
        if (it.value()) shortcuts.insert(it.key(), it.value()->shortcut().toString(QKeySequence::PortableText));
    }
    QJsonObject root{{QStringLiteral("schemaVersion"), 1}, {QStringLiteral("shortcuts"), shortcuts}};
    QFile file(path);
    const QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::critical(this, QStringLiteral("Shortcut Profile"), QStringLiteral("Could not open shortcut profile for writing."));
        return;
    }
    const qint64 written = file.write(json);
    file.flush();
    file.close();
    if (written != json.size()) {
        QMessageBox::critical(this, QStringLiteral("Shortcut Profile"), QStringLiteral("Shortcut profile write was incomplete."));
        return;
    }
    if (statusBar()) statusBar()->showMessage(QStringLiteral("Shortcut profile exported"), 2500);
}

void MainWindow::importShortcutProfile() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Import Shortcut Profile"),
        {}, QStringLiteral("Shortcut Profile (*.json)"));
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::critical(this, QStringLiteral("Shortcut Profile"), QStringLiteral("Could not open shortcut profile."));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();
    if (parseError.error != QJsonParseError::NoError || !document.isObject() ||
        document.object().value(QStringLiteral("schemaVersion")).toInt(-1) != 1 ||
        !document.object().value(QStringLiteral("shortcuts")).isObject()) {
        QMessageBox::critical(this, QStringLiteral("Shortcut Profile"), QStringLiteral("Invalid or unsupported shortcut profile."));
        return;
    }
    const QJsonObject shortcuts = document.object().value(QStringLiteral("shortcuts")).toObject();
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.beginGroup(QStringLiteral("ShortcutOverrides"));
    int applied = 0, unknown = 0;
    for (auto it = shortcuts.begin(); it != shortcuts.end(); ++it) {
        if (!it.value().isString()) continue;
        QAction* action = m_toolActions.value(it.key(), nullptr);
        if (!action) { ++unknown; continue; }
        const auto sequence = QKeySequence::fromString(it.value().toString(), QKeySequence::PortableText);
        action->setShortcut(sequence);
        settings.setValue(it.key(), sequence.toString(QKeySequence::PortableText));
        ++applied;
    }
    settings.endGroup(); settings.endGroup(); settings.sync();
    if (statusBar()) statusBar()->showMessage(QStringLiteral("Applied %1 shortcuts (%2 unknown IDs skipped)").arg(applied).arg(unknown), 5000);
}

void MainWindow::configureToolboxMacros() {
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Configure Toolbox Macros"));
    dialog.resize(720, 440);
    auto* layout = new QVBoxLayout(&dialog);
    auto* table = new QTableWidget(0, 2, &dialog);
    table->setHorizontalHeaderLabels({QStringLiteral("Macro Name"), QStringLiteral("Console Command" )});
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->setVisible(false);
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    const QVariantList stored = settings.value(QStringLiteral("toolboxMacros")).toList();
    settings.endGroup();
    for (const QVariant& value : stored) {
        const QVariantMap macro = value.toMap();
        const int row = table->rowCount(); table->insertRow(row);
        table->setItem(row, 0, new QTableWidgetItem(macro.value(QStringLiteral("name")).toString()));
        table->setItem(row, 1, new QTableWidgetItem(macro.value(QStringLiteral("command")).toString()));
    }
    auto* rowButtons = new QHBoxLayout();
    auto* add = new QPushButton(QStringLiteral("Add Macro"), &dialog);
    auto* remove = new QPushButton(QStringLiteral("Remove Selected"), &dialog);
    rowButtons->addWidget(add); rowButtons->addWidget(remove); rowButtons->addStretch(1);
    layout->addWidget(table, 1); layout->addLayout(rowButtons);
    connect(add, &QPushButton::clicked, &dialog, [table]() {
        const int row = table->rowCount(); table->insertRow(row);
        table->setItem(row, 0, new QTableWidgetItem(QStringLiteral("New Macro")));
        table->setItem(row, 1, new QTableWidgetItem());
        table->setCurrentCell(row, 0);
    });
    connect(remove, &QPushButton::clicked, &dialog, [table]() { if (table->currentRow() >= 0) table->removeRow(table->currentRow()); });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;

    QVariantList macros;
    QSet<QString> uniqueNames;
    for (int row = 0; row < table->rowCount(); ++row) {
        const QString name = table->item(row, 0) ? table->item(row, 0)->text().trimmed() : QString{};
        const QString command = table->item(row, 1) ? table->item(row, 1)->text().trimmed() : QString{};
        if (name.isEmpty() || name.size() > 64 || command.isEmpty() || command.size() > 4096 || uniqueNames.contains(name.toCaseFolded())) {
            QMessageBox::warning(this, QStringLiteral("Toolbox Macros"),
                QStringLiteral("Each macro needs a unique name (1–64 chars) and a command (1–4096 chars)."));
            return;
        }
        uniqueNames.insert(name.toCaseFolded());
        macros.push_back(QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("command"), command}});
    }
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.setValue(QStringLiteral("toolboxMacros"), macros);
    settings.endGroup(); settings.sync();
    reloadToolboxMacros();
}

void MainWindow::reloadToolboxMacros() {
    if (!m_macroToolBar) return;
    m_macroToolBar->clear();
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    const QVariantList macros = settings.value(QStringLiteral("toolboxMacros")).toList();
    settings.endGroup();
    for (const QVariant& value : macros) {
        const QVariantMap macro = value.toMap();
        const QString name = macro.value(QStringLiteral("name")).toString();
        const QString command = macro.value(QStringLiteral("command")).toString();
        if (name.isEmpty() || command.isEmpty()) continue;
        QAction* action = m_macroToolBar->addAction(name);
        action->setToolTip(command);
        connect(action, &QAction::triggered, this, [this, command]() { onConsoleCommandSubmitted(command); });
    }
    m_macroToolBar->setVisible(!macros.isEmpty());
}

QAction* MainWindow::toolAction(const QString& id) const {
    return m_toolActions.value(id, nullptr);
}

QStringList MainWindow::toolActionIds() const {
    QStringList ids = m_toolActions.keys();
    ids.sort(Qt::CaseSensitive);
    return ids;
}

void MainWindow::setupStatusBar() {
    m_statusModeLabel = new QLabel(QStringLiteral("Mode: Edit (Select)"), this);
    m_statusCameraLabel = new QLabel(QStringLiteral("Cam: (6.0, 5.0, -8.0)"), this);
    m_statusFpsLabel = new QLabel(QStringLiteral("FPS: -- | Viewport: --"), this);

    if (auto* sb = statusBar()) {
        sb->addWidget(m_statusModeLabel);
        sb->addPermanentWidget(m_statusCameraLabel);
        sb->addPermanentWidget(m_statusFpsLabel);
    }
}

void MainWindow::onSceneInitialized() {
    if (m_outlinerWidget != nullptr) m_outlinerWidget->rebuildTree();
    if (m_inspectorWidget != nullptr) m_inspectorWidget->refreshLayersTab();
    if (m_terrainEnvWidget != nullptr) m_terrainEnvWidget->refreshFromService();
    if (m_trackViewWidget != nullptr) m_trackViewWidget->refreshFromService();

    const auto entities = m_sceneService.entities();
    if (!entities.empty()) {
        onEntitySelected(entities.front().id);
        if (m_graphEditorWidget != nullptr) {
            m_graphEditorWidget->populateDemoGraph(entities.front().id);
        }
    } else {
        onEntitySelected({});
    }
}

void MainWindow::onEntitySelected(core::EntityId entityId) {
    m_selectedEntity = entityId;
#if IRCRY_EDITOR_HAS_AUTHORING
    if (m_authoringSuiteWidget != nullptr) m_authoringSuiteWidget->setSelectedEntity(entityId);
#endif
    if (m_viewport != nullptr) m_viewport->setSelectedEntity(entityId);
    if (m_outlinerWidget != nullptr) m_outlinerWidget->setSelectedEntity(entityId);
    if (m_inspectorWidget != nullptr) {
        if (m_outlinerWidget != nullptr) {
            m_inspectorWidget->setActiveLayerForCreation(m_outlinerWidget->activeLayer());
        }
        m_inspectorWidget->setSelectedEntity(entityId);
    }
    if (m_physicsInspectorWidget != nullptr) {
        m_physicsInspectorWidget->setSelectedEntity(entityId);
    }
    if (m_graphEditorWidget != nullptr) m_graphEditorWidget->setSelectedSceneEntity(entityId);
    if (m_trackViewWidget != nullptr) m_trackViewWidget->setSelectedEntity(entityId);
}

void MainWindow::onSceneStructureChanged() {
    if (m_outlinerWidget != nullptr) m_outlinerWidget->rebuildTree();
    if (m_inspectorWidget != nullptr) {
        m_inspectorWidget->refreshLayersTab();
        m_inspectorWidget->refreshFromService();
    }
    if (m_physicsInspectorWidget != nullptr) {
        m_physicsInspectorWidget->refreshFromService();
    }
    if (m_terrainEnvWidget != nullptr) m_terrainEnvWidget->refreshFromService();
    if (m_trackViewWidget != nullptr) m_trackViewWidget->refreshFromService();
}

void MainWindow::onEntityMutated(core::EntityId entityId) {
    if (m_outlinerWidget != nullptr) m_outlinerWidget->rebuildTree();
    if (entityId == m_selectedEntity) {
        if (m_inspectorWidget != nullptr) m_inspectorWidget->refreshFromService();
        if (m_physicsInspectorWidget != nullptr) {
            m_physicsInspectorWidget->refreshFromService();
        }
    }
}

void MainWindow::onDeleteSelectedRequested() {
    if (m_undoStack == nullptr) return;
    std::vector<core::EntityId> selectedIds = m_outlinerWidget != nullptr
        ? m_outlinerWidget->selectedEntities() : std::vector<core::EntityId>{};
    if (selectedIds.empty() && m_selectedEntity.isValid()) selectedIds.push_back(m_selectedEntity);
    std::erase_if(selectedIds, [this](core::EntityId id) { return !m_sceneService.getEntity(id); });
    if (selectedIds.empty()) return;

    const QString targetDescription = selectedIds.size() == 1
        ? QStringLiteral("the selected entity and all of its descendants")
        : QStringLiteral("%1 selected entities and all descendants").arg(static_cast<qulonglong>(selectedIds.size()));
    if (QMessageBox::question(this, QStringLiteral("Confirm Delete"),
            QStringLiteral("Delete %1? This operation can be undone.").arg(targetDescription),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;

    const QPointer<MainWindow> self(this);
    const auto alive = m_alive;
    m_undoStack->push(new DeleteEntityCommand(
        &m_sceneService,
        std::move(selectedIds),
        [self, alive]() {
            if (alive->load(std::memory_order_acquire) && self) self->onSceneStructureChanged();
        },
        [self, alive](core::EntityId restoredId) {
            if (alive->load(std::memory_order_acquire) && self) self->onEntitySelected(restoredId);
        },
        m_projectDeltaSink
    ));
}

void MainWindow::onGizmoModeSelected(engine::GizmoMode mode) {
    if (m_viewport != nullptr) m_viewport->setGizmoMode(mode);

    const char* modeLabel = "Select";
    switch (mode) {
        case engine::GizmoMode::Select:
            if (m_gizmoSelectAction != nullptr) m_gizmoSelectAction->setChecked(true);
            modeLabel = "Select";
            break;
        case engine::GizmoMode::Move:
            if (m_gizmoMoveAction != nullptr) m_gizmoMoveAction->setChecked(true);
            modeLabel = "Move";
            break;
        case engine::GizmoMode::Rotate:
            if (m_gizmoRotateAction != nullptr) m_gizmoRotateAction->setChecked(true);
            modeLabel = "Rotate";
            break;
        case engine::GizmoMode::Scale:
            if (m_gizmoScaleAction != nullptr) m_gizmoScaleAction->setChecked(true);
            modeLabel = "Scale";
            break;
    }

    if (m_statusModeLabel != nullptr &&
        (m_graphEditorWidget == nullptr || !m_graphEditorWidget->isSimulationRunning())) {
        m_statusModeLabel->setText(QStringLiteral("Mode: Edit (%1)").arg(QString::fromUtf8(modeLabel)));
    }
}

void MainWindow::onSnapToggled() {
    if (m_viewport != nullptr) {
        m_viewport->setSnapSettings(
            m_gridSnapAction && m_gridSnapAction->isChecked(),
            m_angleSnapAction && m_angleSnapAction->isChecked()
        );
    }
}

void MainWindow::onOpenProjectClicked() {
    const QPointer<MainWindow> self(this);
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Open IrrCry Project"), QDir::currentPath(),
        QStringLiteral("IrrCry Project (*.eproj);;All files (*.*)")
    );
    if (!self || path.isEmpty()) return;
    if (m_rev6ToolsWidget == nullptr || !m_rev6ToolsWidget->openProjectFile(path)) {
        if (self) QMessageBox::warning(this, QStringLiteral("Open Project Failed"),
            QStringLiteral("The project could not be opened. Check the project file and its lock/recovery status."));
        return;
    }
    if (m_rev6ToolsDock != nullptr) m_rev6ToolsDock->raise();
}

void MainWindow::showLatestCrashLog() {
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QString crashPath = QDir(appData).filePath(QStringLiteral("crash-reports/latest-crash.txt"));
    const QString editorLogPath = QDir(appData).filePath(QStringLiteral("logs/irrcry-editor.log"));
    QString selectedPath;
    QString heading;
    if (QFileInfo::exists(crashPath)) {
        selectedPath = crashPath;
        heading = QStringLiteral("Latest crash report");
    } else if (QFileInfo::exists(editorLogPath)) {
        selectedPath = editorLogPath;
        heading = QStringLiteral("No crash report has been written yet. Showing the current editor log instead.");
    } else {
        QMessageBox::information(this, QStringLiteral("Crash Log"),
            QStringLiteral("No crash report or editor log was found in the IrrCry Editor application data directory:\n%1")
                .arg(appData));
        return;
    }

    QFile file(selectedPath);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("Cannot Read Crash Log"),
            QStringLiteral("Could not read %1:\n%2").arg(selectedPath, file.errorString()));
        return;
    }
    constexpr qint64 kMaxLogBytes = 8 * 1024 * 1024;
    const qint64 fileSize = file.size();
    if (fileSize > kMaxLogBytes) file.seek(fileSize - kMaxLogBytes);
    QString contents = QString::fromUtf8(file.readAll());
    if (fileSize > kMaxLogBytes) contents.prepend(QStringLiteral("[Showing the last 8 MiB of this log file]\n\n"));

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("IrrCry Editor — Crash Log"));
    dialog.resize(920, 640);
    auto* layout = new QVBoxLayout(&dialog);
    auto* title = new QLabel(heading + QStringLiteral("\n") + selectedPath, &dialog);
    title->setWordWrap(true);
    layout->addWidget(title);
    auto* editor = new QPlainTextEdit(&dialog);
    editor->setReadOnly(true);
    editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    editor->setPlainText(contents);
    editor->moveCursor(QTextCursor::End);
    layout->addWidget(editor, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto* copyButton = buttons->addButton(QStringLiteral("Copy Log"), QDialogButtonBox::ActionRole);
    auto* folderButton = buttons->addButton(QStringLiteral("Open Folder"), QDialogButtonBox::ActionRole);
    connect(copyButton, &QPushButton::clicked, &dialog, [contents]() { QGuiApplication::clipboard()->setText(contents); });
    connect(folderButton, &QPushButton::clicked, &dialog, [selectedPath]() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(selectedPath).absolutePath()));
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

void MainWindow::addEClassToFlowGraph(const QString& filePath) {
    if (m_graphEditorWidget == nullptr || filePath.isEmpty()) return;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        core::Logger::instance().warn("Could not read .eclass for FlowGraph registration: " + filePath.toUtf8().toStdString());
        return;
    }
    const QByteArray bytes = file.readAll();
    try {
        const auto root = core::json::Parser(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size()))).parse();
        std::string format, classGuid, className;
        if (!core::json::asString(root.get("format"), format) || format != "irrcry.eclass" ||
            !core::json::asString(root.get("classGuid"), classGuid) ||
            !core::json::asString(root.get("name"), className)) {
            core::Logger::instance().warn("Invalid .eclass header; FlowGraph class node was not created: " + filePath.toUtf8().toStdString());
            return;
        }
        std::vector<std::pair<std::string, core::PortDataType>> fields;
        if (const auto* fieldArray = root.get("fields"); fieldArray != nullptr && fieldArray->isArray()) {
            fields.reserve(fieldArray->array().size());
            for (const auto& field : fieldArray->array()) {
                std::string fieldName, fieldType;
                if (!core::json::asString(field.get("name"), fieldName) ||
                    !core::json::asString(field.get("type"), fieldType)) continue;
                core::PortDataType portType = core::PortDataType::String;
                if (fieldType == "float") portType = core::PortDataType::Float;
                else if (fieldType == "int") portType = core::PortDataType::Int;
                else if (fieldType == "bool") portType = core::PortDataType::Bool;
                else if (fieldType == "vec2" || fieldType == "vec3") portType = core::PortDataType::Vec3;
                else if (fieldType == "EntityGuid") portType = core::PortDataType::EntityReference;
                fields.emplace_back(std::move(fieldName), portType);
            }
        }
        const core::NodeId nodeId = m_graphEditorWidget->addScriptClassNode(classGuid, className, fields);
        if (nodeId.isValid() && m_flowGraphDock != nullptr) m_flowGraphDock->raise();
    } catch (const std::exception& error) {
        core::Logger::instance().warn("Could not parse .eclass for FlowGraph registration: " + std::string(error.what()));
    }
}

void MainWindow::onOpenLevelClicked() {
    const QPointer<MainWindow> self(this);
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Open IrrCry Level"), QString(), QStringLiteral("IrrCry Level (*.elevel *.elbin);;Legacy Level (*.crylevel *.xml *.scene)")
    );
    if (!self || path.isEmpty()) return;

    if (m_graphEditorWidget != nullptr) m_graphEditorWidget->stopSimulation();
    std::string err;
    if (m_sceneService.loadLevelFromFile(path.toUtf8().toStdString(), &err)) {
        if (m_undoStack != nullptr) m_undoStack->clear();
        onSceneInitialized();
        if (m_eventWidget) m_eventWidget->setEvents(m_sceneService.levelEvents());
        if (m_levelEventRuntime) { m_levelEventRuntime->setEvents(m_sceneService.levelEvents()); (void)m_levelEventRuntime->trigger("Auto",0,"level-open"); (void)m_levelEventRuntime->trigger("Parallel",0,"level-open"); }
        core::Logger::instance().info("Loaded level: " + path.toUtf8().toStdString());
    } else {
        QMessageBox::warning(this, QStringLiteral("Open Level Failed"), QString::fromStdString(err));
    }
}

void MainWindow::onExportGameClicked() {
    if (m_rev6ToolsWidget == nullptr) {
        QMessageBox::information(this, QStringLiteral("Export Game"),
            QStringLiteral("Open a project (.eproj) before exporting a game."));
        return;
    }
    const QString projectPath = m_rev6ToolsWidget->projectFilePath();
    if (projectPath.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Export Game"),
            QStringLiteral("Open a project (.eproj) before exporting a game."));
        return;
    }
    if (m_exportProcess != nullptr && m_exportProcess->state() != QProcess::NotRunning) {
        QMessageBox::information(this, QStringLiteral("Export Game"),
            QStringLiteral("An export is already running."));
        return;
    }

    // ---- Export dialog: everything is pre-set for a one-click automated run.
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Export Game"));
    auto* form = new QFormLayout(&dialog);
    auto* modeBox = new QComboBox(&dialog);
    modeBox->addItem(QStringLiteral("Shipping (optimized package)"), QStringLiteral("shipping"));
    modeBox->addItem(QStringLiteral("Development"), QStringLiteral("development"));
    modeBox->addItem(QStringLiteral("Editable Visual Studio Build"), QStringLiteral("editable-vs"));
    auto* profileBox = new QComboBox(&dialog);
    profileBox->addItem(QStringLiteral("Legacy (OpenGL 2.1 baseline)"), QStringLiteral("legacy"));
    profileBox->addItem(QStringLiteral("Kepler (OpenGL 3.3)"), QStringLiteral("kepler"));
    profileBox->addItem(QStringLiteral("AVX"), QStringLiteral("avx"));
    auto* targetBox = new QComboBox(&dialog);
    targetBox->addItem(QStringLiteral("legacy_gl21"), QStringLiteral("legacy_gl21"));
    targetBox->addItem(QStringLiteral("kepler_gl33"), QStringLiteral("kepler_gl33"));
    targetBox->addItem(QStringLiteral("nvidia_kepler_gl33 (GLSL 330 + async program cache)"), QStringLiteral("nvidia_kepler_gl33"));
    targetBox->setCurrentIndex(2);
    auto* outputEdit = new QLineEdit(&dialog);
    const QDir projectDir = QFileInfo(projectPath).absoluteDir();
    outputEdit->setText(projectDir.filePath(QStringLiteral("export")));
    auto* browseButton = new QPushButton(QStringLiteral("..."), &dialog);
    auto* outputRow = new QWidget(&dialog);
    auto* outputLayout = new QHBoxLayout(outputRow);
    outputLayout->setContentsMargins(0, 0, 0, 0);
    outputLayout->addWidget(outputEdit, 1);
    outputLayout->addWidget(browseButton);
    auto* smokeCheck = new QCheckBox(QStringLiteral("Run runtime smoke test"), &dialog);
    smokeCheck->setChecked(true);
    form->addRow(QStringLiteral("Mode:"), modeBox);
    form->addRow(QStringLiteral("Optimization profile:"), profileBox);
    form->addRow(QStringLiteral("Shader target:"), targetBox);
    form->addRow(QStringLiteral("Output directory:"), outputRow);
    form->addRow(QString(), smokeCheck);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Export"));
    connect(browseButton, &QPushButton::clicked, this, [this, &dialog, outputEdit]() {
        const QString dir = QFileDialog::getExistingDirectory(&dialog, QStringLiteral("Export Directory"),
                                                               outputEdit->text());
        if (!dir.isEmpty()) outputEdit->setText(dir);
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted) return;

    const QString outputDir = outputEdit->text().trimmed();
    if (outputDir.isEmpty() || QFileInfo(projectPath).absoluteDir() == QFileInfo(outputDir).absoluteFilePath()) {
        QMessageBox::warning(this, QStringLiteral("Export Game"),
            QStringLiteral("The output directory must not be empty or inside the project root."));
        return;
    }

    // ---- Resolve the staged exporter beside the editor executable.
    QString toolPath = QCoreApplication::applicationDirPath() + QStringLiteral("/irrcry-game-exporter");
#ifdef _WIN32
    toolPath += QStringLiteral(".exe");
#endif
    if (!QFileInfo::exists(toolPath)) {
        QMessageBox::warning(this, QStringLiteral("Export Game"),
            QStringLiteral("irrcry-game-exporter was not found beside the editor executable:\n%1\n"
                           "Rebuild with IRRCRY_ENABLE_GAME_EXPORTER=ON.").arg(toolPath));
        return;
    }

    // ---- Automated pipeline run.
    QStringList arguments;
    arguments << QStringLiteral("--project") << projectPath
              << QStringLiteral("--output") << outputDir
              << QStringLiteral("--mode") << modeBox->currentData().toString()
              << QStringLiteral("--profile") << profileBox->currentData().toString()
              << QStringLiteral("--target") << targetBox->currentData().toString();
    if (!smokeCheck->isChecked()) arguments << QStringLiteral("--no-smoke-test");

    core::Logger::instance().info("Export started: irrcry-game-exporter " + arguments.join(' ').toStdString());
    delete m_exportProcess;
    m_exportProcess = new QProcess(this);
    m_exportProcess->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_exportProcess, &QProcess::readyReadStandardOutput, this, [this]() {
        if (m_exportProcess == nullptr) return;
        const auto chunk = QString::fromUtf8(m_exportProcess->readAllStandardOutput());
        const auto lines = chunk.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const auto& line : lines)
            core::Logger::instance().info("[export] " + line.toStdString());
    });
    connect(m_exportProcess, &QProcess::errorOccurred, this, [this, toolPath](QProcess::ProcessError error) {
        core::Logger::instance().error("Export process error (" + std::to_string(static_cast<int>(error)) +
                                       "): " + toolPath.toStdString());
    });

    auto* progress = new QProgressDialog(QStringLiteral("Exporting game..."), QStringLiteral("Cancel"), 0, 0, this);
    progress->setWindowTitle(QStringLiteral("Export Game"));
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(250);
    const QPointer<MainWindow> self(this);
    const auto alive = m_alive;
    connect(progress, &QProgressDialog::canceled, m_exportProcess, [this]() {
        if (m_exportProcess != nullptr) m_exportProcess->kill();
    });
    connect(m_exportProcess, &QProcess::finished, this,
            [this, self, alive, progress, outputDir](int exitCode, QProcess::ExitStatus status) {
        progress->cancel();
        if (!alive->load(std::memory_order_acquire) || !self) return;
        if (status == QProcess::NormalExit && exitCode == 0) {
            core::Logger::instance().info("Export finished successfully: " + outputDir.toStdString());
            QMessageBox::information(self, QStringLiteral("Export Game"),
                QStringLiteral("The game export finished successfully.\n\nPackage: %1/game.zip")
                    .arg(outputDir));
        } else {
            core::Logger::instance().error("Export failed with exit code " + std::to_string(exitCode) +
                                           " - see the console output for details.");
            QMessageBox::warning(self, QStringLiteral("Export Game"),
                QStringLiteral("The export failed (exit code %1).\nSee the console output for details.")
                    .arg(exitCode));
        }
    });
    m_exportProcess->start(toolPath, arguments);
}

void MainWindow::onSaveLevelClicked() {
    const QPointer<MainWindow> self(this);
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save IrrCry Level"), QStringLiteral("level.elevel"), QStringLiteral("IrrCry Editable Level (*.elevel);;Legacy CryLevel XML (*.crylevel *.xml *.scene)")
    );
    if (!self || path.isEmpty()) return;
    QString outputPath = path;
    if (QFileInfo(outputPath).suffix().isEmpty()) outputPath += QStringLiteral(".elevel");

    std::string err;
    if (m_sceneService.saveLevelToFile(outputPath.toUtf8().toStdString(), &err)) {
        core::Logger::instance().info("Saved level: " + outputPath.toUtf8().toStdString());
        if (auto* sb = statusBar()) sb->showMessage(QStringLiteral("Level saved"), 2500);
    } else {
        QMessageBox::warning(this, QStringLiteral("Save Level Failed"), QString::fromStdString(err));
    }
}

void MainWindow::onPlaySimulateToggled(bool active) {
    if (m_graphEditorWidget == nullptr) return;
    if (active) {
        m_graphEditorWidget->startSimulation();
    } else {
        m_graphEditorWidget->stopSimulation();
    }
}

void MainWindow::onViewportStatsUpdated(double fps, int physicalWidth, int physicalHeight) {
    if (!m_alive || !m_alive->load(std::memory_order_acquire)) return;
    if (m_statusFpsLabel != nullptr) {
        m_statusFpsLabel->setText(
            QStringLiteral("FPS: %1 | %2x%3 px")
                .arg(fps, 0, 'f', 1)
                .arg(physicalWidth)
                .arg(physicalHeight)
        );
    }
    if (m_terrainEnvWidget != nullptr) {
        m_terrainEnvWidget->updateProfilerStats(m_sceneService.collectStats());
    }
}

void MainWindow::onViewportFrameTimeUpdated(double frameIntervalMs, double renderCpuMs, quint64 triangles) {
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    if (!m_alive || !m_alive->load(std::memory_order_acquire)) return;
    m_liveProfiler.recordFrameTime(frameIntervalMs);
    m_liveProfiler.record("Viewport render", renderCpuMs);
    if (m_diagnosticsWidget != nullptr) {
        m_diagnosticsWidget->updateFrameTiming(m_liveProfiler.frameStats());
        m_diagnosticsWidget->updateSubsystemTimings(m_liveProfiler);
    }
    m_frameDebugger.beginFrame(++m_diagnosticsFrameId);
    if (m_frameDebugger.beginPass("Irrlicht viewport")) (void)m_frameDebugger.endPass(renderCpuMs);
    m_frameDebugger.setTriangleCount(static_cast<std::uint64_t>(triangles));
    const auto snapshot = m_frameDebugger.finishFrame(frameIntervalMs);
    if (m_diagnosticsWidget != nullptr) {
        m_diagnosticsWidget->updateFrameSnapshot(snapshot, m_frameDebugger.performanceHints());
    }
    const auto latestAutosave = m_rev6ToolsWidget != nullptr
        ? m_rev6ToolsWidget->lastAutosavePath() : std::filesystem::path{};
    if (!latestAutosave.empty() && latestAutosave != m_lastCrashAutosavePath) {
        m_lastCrashAutosavePath = latestAutosave;
        m_crashReporter.setLastAutosavePath(latestAutosave);
    }
    m_crashReporter.addBreadcrumb("Viewport frame sampled; render CPU ms=" + std::to_string(renderCpuMs));
#else
    (void)frameIntervalMs; (void)renderCpuMs; (void)triangles;
#endif
}

void MainWindow::onViewportGpuTimingUpdated(quint64 frameId, double gpuMs) {
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    const auto id = static_cast<std::uint64_t>(frameId);
    if (!m_frameDebugger.updateGpuTimingForFrame(id, gpuMs) || m_diagnosticsWidget == nullptr) return;
    diagnostics::FrameSnapshot snapshot;
    if (m_frameDebugger.snapshotForFrame(id, snapshot)) {
        m_diagnosticsWidget->updateFrameSnapshot(snapshot, m_frameDebugger.performanceHints());
    }
#else
    (void)frameId; (void)gpuMs;
#endif
}

void MainWindow::onCameraMoved(float x, float y, float z) {
#if IRRCRY_ENABLE_CSSP_SCHEDULER
    // Keep the Rev. 10 CSSP stride classification camera-accurate; a no-op unless an
    // open-world scheduler has been bound to the scene service.
    m_sceneService.setCsspCameraPosition({x, y, z});
#endif
    if (m_statusCameraLabel != nullptr) {
        m_statusCameraLabel->setText(
            QStringLiteral("Cam: (%1, %2, %3)")
                .arg(x, 0, 'f', 1)
                .arg(y, 0, 'f', 1)
                .arg(z, 0, 'f', 1)
        );
    }
}

void MainWindow::onConsoleCommandSubmitted(const QString& command) {
    const QString trimmed = command.trimmed();
    if (trimmed.compare(QStringLiteral("clear"), Qt::CaseInsensitive) == 0) {
        if (m_consoleWidget != nullptr) m_consoleWidget->clear();
        return;
    }
    if (trimmed.compare(QStringLiteral("help"), Qt::CaseInsensitive) == 0) {
        core::Logger::instance().info("Commands: help, clear, cam.reset, cvar.list, <cvar> [val], scene.stats");
        return;
    }
    if (trimmed.compare(QStringLiteral("cam.reset"), Qt::CaseInsensitive) == 0) {
        if (m_viewport != nullptr) m_viewport->resetCamera();
        core::Logger::instance().info("Camera reset to default viewpoint.");
        return;
    }
    if (trimmed.compare(QStringLiteral("cvar.list"), Qt::CaseInsensitive) == 0) {
        for (const auto& c : core::CVarSystem::instance().allCVars()) {
            core::Logger::instance().info("  " + c.name + " = " + core::CVarSystem::instance().formatValue(c.name) + " (" + c.description + ")");
        }
        return;
    }
    if (trimmed.compare(QStringLiteral("scene.stats"), Qt::CaseInsensitive) == 0) {
        const auto st = m_sceneService.collectStats();
        core::Logger::instance().info(
            "Scene stats: " + std::to_string(m_sceneService.layers().size()) + " layers, " +
            std::to_string(st.entityCount) + " entities, FPS=" + std::to_string(st.fps) +
            ", Prims=" + std::to_string(st.primitiveCount)
        );
        return;
    }

    // Legacy aliases + CVar resolution
    const QStringList parts = trimmed.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (!parts.isEmpty()) {
        std::string cvarName = parts[0].toStdString();
        if (cvarName == "r.grid") cvarName = "r_grid";
        if (parts.size() >= 2) {
            if (core::CVarSystem::instance().setFromString(cvarName, parts[1].toStdString())) {
                if (cvarName == "r_grid" && m_gridAction) {
                    m_gridAction->setChecked(core::CVarSystem::instance().getBool("r_grid", true));
                }
                if (cvarName == "r_physicsDebugDraw") {
                    const bool dd = core::CVarSystem::instance().getBool("r_physicsDebugDraw", false);
                    if (m_physicsDebugDrawAction) m_physicsDebugDrawAction->setChecked(dd);
                    if (m_physicsInspectorWidget) m_physicsInspectorWidget->syncDebugDrawCheckbox();
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
                    if (m_viewport2D) m_viewport2D->update();
#endif
                }
                if (cvarName == "e_timeOfDay") {
                    m_sceneService.setEnvironmentTimeOfDay(core::CVarSystem::instance().getFloat("e_timeOfDay", 13.5f));
                }
                if (m_terrainEnvWidget != nullptr) m_terrainEnvWidget->refreshFromService();
                core::Logger::instance().info(cvarName + " = " + core::CVarSystem::instance().formatValue(cvarName));
                return;
            }
        } else if (core::CVarSystem::instance().find(cvarName).has_value()) {
            core::Logger::instance().info(cvarName + " = " + core::CVarSystem::instance().formatValue(cvarName));
            return;
        }
    }

    if (trimmed == QStringLiteral("r.spin 0") || trimmed == QStringLiteral("r.spin 1")) {
        if (m_demoSpinAction != nullptr) {
            m_demoSpinAction->setChecked(trimmed.endsWith(QLatin1Char('1')));
        }
        return;
    }

    core::Logger::instance().warn(("Unknown command or CVar: '" + trimmed + "'").toStdString());
}

void MainWindow::saveWorkspaceLayout() {
    bool accepted = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Save Workspace Layout"),
        QStringLiteral("Layout name:"), QLineEdit::Normal, QString{}, &accepted).trimmed();
    if (!accepted) return;
    if (name.isEmpty() || name.size() > 64 || name == QStringLiteral(".") ||
        name == QStringLiteral("..") || name.contains(QLatin1Char('/')) ||
        name.contains(QLatin1Char('\\')) || name.contains(QChar::Null)) {
        QMessageBox::warning(this, QStringLiteral("Workspace Layout"),
            QStringLiteral("Use a non-empty name of at most 64 characters. Slashes are not allowed."));
        return;
    }

    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.beginGroup(QStringLiteral("NamedLayouts"));
    if (settings.childGroups().contains(name) &&
        QMessageBox::question(this, QStringLiteral("Overwrite Layout"),
            QStringLiteral("A layout named '%1' already exists. Replace it?").arg(name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        settings.endGroup();
        settings.endGroup();
        return;
    }
    settings.beginGroup(name);
    settings.setValue(QLatin1String(kSettingsKeyGeometry), saveGeometry());
    settings.setValue(QLatin1String(kSettingsKeyState), saveState());
    settings.setValue(QStringLiteral("savedAtUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    settings.endGroup();
    settings.endGroup();
    settings.endGroup();
    settings.sync();

    core::Logger::instance().info(("Workspace layout saved: " + name).toStdString());
    if (auto* sb = statusBar()) sb->showMessage(QStringLiteral("Workspace '%1' saved").arg(name), 2500);
}

void MainWindow::loadWorkspaceLayout() {
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.beginGroup(QStringLiteral("NamedLayouts"));
    QStringList names = settings.childGroups();
    settings.endGroup();
    settings.endGroup();
    names.sort(Qt::CaseInsensitive);
    if (names.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Workspace Layout"),
            QStringLiteral("No saved workspace layouts were found."));
        return;
    }
    bool accepted = false;
    const QString name = QInputDialog::getItem(this, QStringLiteral("Load Workspace Layout"),
        QStringLiteral("Choose layout:"), names, 0, false, &accepted);
    if (!accepted || name.isEmpty()) return;

    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.beginGroup(QStringLiteral("NamedLayouts"));
    settings.beginGroup(name);
    const QByteArray geometry = settings.value(QLatin1String(kSettingsKeyGeometry)).toByteArray();
    const QByteArray state = settings.value(QLatin1String(kSettingsKeyState)).toByteArray();
    settings.endGroup();
    settings.endGroup();
    settings.endGroup();
    if (geometry.isEmpty() || state.isEmpty() || !restoreGeometry(geometry) || !restoreState(state)) {
        QMessageBox::warning(this, QStringLiteral("Workspace Layout"),
            QStringLiteral("The selected layout is incomplete or incompatible with this editor version."));
        return;
    }
    if (auto* sb = statusBar()) sb->showMessage(QStringLiteral("Workspace '%1' loaded").arg(name), 2500);
}

void MainWindow::renameWorkspaceLayout() {
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.beginGroup(QStringLiteral("NamedLayouts"));
    QStringList names = settings.childGroups();
    settings.endGroup();
    settings.endGroup();
    names.sort(Qt::CaseInsensitive);
    if (names.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Workspace Layout"), QStringLiteral("No saved layouts to rename."));
        return;
    }
    bool accepted = false;
    const QString oldName = QInputDialog::getItem(this, QStringLiteral("Rename Workspace Layout"),
        QStringLiteral("Layout to rename:"), names, 0, false, &accepted);
    if (!accepted || oldName.isEmpty()) return;
    const QString newName = QInputDialog::getText(this, QStringLiteral("Rename Workspace Layout"),
        QStringLiteral("New name:"), QLineEdit::Normal, oldName, &accepted).trimmed();
    if (!accepted || newName.isEmpty() || newName == oldName) return;
    if (newName.size() > 64 || newName == QStringLiteral(".") || newName == QStringLiteral("..") ||
        newName.contains(QLatin1Char('/')) || newName.contains(QLatin1Char('\\')) || newName.contains(QChar::Null)) {
        QMessageBox::warning(this, QStringLiteral("Workspace Layout"), QStringLiteral("Invalid layout name."));
        return;
    }

    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.beginGroup(QStringLiteral("NamedLayouts"));
    if (settings.childGroups().contains(newName)) {
        settings.endGroup(); settings.endGroup();
        QMessageBox::warning(this, QStringLiteral("Workspace Layout"), QStringLiteral("That layout name already exists."));
        return;
    }
    settings.beginGroup(oldName);
    const QStringList keys = settings.childKeys();
    QVariantMap values;
    for (const QString& key : keys) values.insert(key, settings.value(key));
    settings.endGroup();
    settings.remove(oldName);
    settings.beginGroup(newName);
    for (auto it = values.cbegin(); it != values.cend(); ++it) settings.setValue(it.key(), it.value());
    settings.endGroup();
    settings.endGroup();
    settings.endGroup();
    settings.sync();
    if (auto* sb = statusBar()) sb->showMessage(QStringLiteral("Workspace renamed to '%1'").arg(newName), 2500);
}

void MainWindow::deleteWorkspaceLayout() {
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.beginGroup(QStringLiteral("NamedLayouts"));
    QStringList names = settings.childGroups();
    settings.endGroup();
    settings.endGroup();
    names.sort(Qt::CaseInsensitive);
    if (names.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Workspace Layout"), QStringLiteral("No saved layouts to delete."));
        return;
    }
    bool accepted = false;
    const QString name = QInputDialog::getItem(this, QStringLiteral("Delete Workspace Layout"),
        QStringLiteral("Layout to delete:"), names, 0, false, &accepted);
    if (!accepted || name.isEmpty()) return;
    if (QMessageBox::question(this, QStringLiteral("Delete Workspace Layout"),
        QStringLiteral("Delete workspace '%1'? This cannot be undone.").arg(name),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.beginGroup(QStringLiteral("NamedLayouts"));
    settings.remove(name);
    settings.endGroup();
    settings.endGroup();
    settings.sync();
    if (auto* sb = statusBar()) sb->showMessage(QStringLiteral("Workspace '%1' deleted").arg(name), 2500);
}

void MainWindow::restoreWorkspaceLayout() {
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    const QByteArray geometry = settings.value(QLatin1String(kSettingsKeyGeometry)).toByteArray();
    const QByteArray state = settings.value(QLatin1String(kSettingsKeyState)).toByteArray();
    settings.endGroup();

    if (!geometry.isEmpty()) restoreGeometry(geometry);
    if (!state.isEmpty()) restoreState(state);
}

void MainWindow::applyEditorSkin(const QString& skinName) {
    const QString normalized = skinName.trimmed().toLower();
    QPalette palette = QApplication::style()->standardPalette();
    if (normalized == QStringLiteral("dark")) {
        palette.setColor(QPalette::Window, QColor(37, 39, 43));
        palette.setColor(QPalette::WindowText, QColor(230, 232, 236));
        palette.setColor(QPalette::Base, QColor(26, 28, 32));
        palette.setColor(QPalette::AlternateBase, QColor(43, 46, 51));
        palette.setColor(QPalette::ToolTipBase, QColor(45, 48, 54));
        palette.setColor(QPalette::ToolTipText, QColor(240, 240, 240));
        palette.setColor(QPalette::Text, QColor(230, 232, 236));
        palette.setColor(QPalette::Button, QColor(48, 51, 57));
        palette.setColor(QPalette::ButtonText, QColor(230, 232, 236));
        palette.setColor(QPalette::BrightText, QColor(255, 96, 96));
        palette.setColor(QPalette::Link, QColor(104, 170, 235));
        palette.setColor(QPalette::Highlight, QColor(54, 112, 175));
        palette.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
        palette.setColor(QPalette::Disabled, QPalette::Text, QColor(125, 128, 134));
        palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(125, 128, 134));
    } else if (normalized == QStringLiteral("light")) {
        palette.setColor(QPalette::Window, QColor(238, 240, 243));
        palette.setColor(QPalette::WindowText, QColor(32, 35, 40));
        palette.setColor(QPalette::Base, QColor(255, 255, 255));
        palette.setColor(QPalette::AlternateBase, QColor(245, 246, 248));
        palette.setColor(QPalette::Text, QColor(32, 35, 40));
        palette.setColor(QPalette::Button, QColor(232, 235, 239));
        palette.setColor(QPalette::ButtonText, QColor(32, 35, 40));
        palette.setColor(QPalette::Highlight, QColor(55, 125, 195));
        palette.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
    }
    // Unknown skin values intentionally fall back to the platform's standard palette.
    QApplication::setPalette(palette);
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    const QString canonical = normalized == QStringLiteral("dark") ? QStringLiteral("Dark")
        : normalized == QStringLiteral("light") ? QStringLiteral("Light") : QStringLiteral("System");
    settings.setValue(QStringLiteral("skin"), canonical);
    settings.endGroup();
    settings.sync();
    if (statusBar()) statusBar()->showMessage(QStringLiteral("Editor skin: %1").arg(canonical), 2000);
}

void MainWindow::resetDefaultLayout() {
    restoreGeometry(m_defaultGeometry);
    restoreState(m_defaultState);
    if (m_assetBrowserDock != nullptr) { m_assetBrowserDock->show(); m_assetBrowserDock->raise(); }
    if (m_trackViewDock != nullptr) { m_trackViewDock->show(); m_trackViewDock->raise(); }
    if (m_flowGraphDock != nullptr) m_flowGraphDock->show();
    if (m_consoleDock != nullptr) m_consoleDock->show();
    core::Logger::instance().info("Workspace layout reset to the CryEngine-inspired IrrCry Editor arrangement.");
}

void MainWindow::showPluginManager() {
    if (m_pluginManagerWindow == nullptr) {
        m_pluginManagerWindow = new PluginManagerWindow(this, this);
        connect(m_pluginManagerWindow, &PluginManagerWindow::assetDatabaseActivated, this, [this](const QString& path) {
            if (m_assetBrowserWidget != nullptr) {
                m_assetBrowserWidget->setRootPath(path);
                if (m_assetBrowserDock != nullptr) {
                    m_assetBrowserDock->show();
                    m_assetBrowserDock->raise();
                }
            }
        });
        connect(m_pluginManagerWindow, &PluginManagerWindow::builtInFeatureChanged, this,
            [this](const QString& featureId, bool enabled) {
                core::Logger::instance().info(QStringLiteral("Built-in extension %1 %2")
                    .arg(featureId, enabled ? QStringLiteral("enabled") : QStringLiteral("disabled")).toStdString());
                if (auto* sb = statusBar()) sb->showMessage(QStringLiteral("Extension %1 %2")
                    .arg(featureId, enabled ? QStringLiteral("enabled") : QStringLiteral("disabled")), 4000);
            });
    }
    m_pluginManagerWindow->show();
    m_pluginManagerWindow->raise();
    m_pluginManagerWindow->activateWindow();
}

void MainWindow::showAssetCreator() {
    if (m_assetBrowserDock != nullptr) {
        m_assetBrowserDock->show();
        m_assetBrowserDock->raise();
    }
    if (m_assetBrowserWidget != nullptr) m_assetBrowserWidget->requestCreateAsset();
}

void MainWindow::showAssetWorkbench() {
    if (m_assetWorkbenchWindow == nullptr) {
        m_assetWorkbenchWindow = new AssetWorkbenchWindow(this);
        m_assetWorkbenchWindow->setAttribute(Qt::WA_DeleteOnClose, false);
    }
    if (!m_selectedAssetPath.isEmpty()) m_assetWorkbenchWindow->setAssetPath(m_selectedAssetPath);
    m_assetWorkbenchWindow->show();
    m_assetWorkbenchWindow->raise();
    m_assetWorkbenchWindow->activateWindow();
}

void MainWindow::showAboutDialog() {
    QMessageBox::about(
        this,
        QStringLiteral("About IrrCry Editor"),
        QStringLiteral(
            "<b>IrrCry Editor</b><br>"
            "C++20 / Qt6 Widgets / Irrlicht 1.8.5 (x64)<br>"
            "3D Workspace (Graph, Terrain, Physics, Navigation, Timeline, Audio, Materials) + "
            "Native Pixel 2D Scene Editor (.tscn, Node2D, TileMaps, Sorting Layers, Animated Sprites, 2D Lights) + "
            "Prefab Variants, Animation State Machines, Material Graphs and Open-World tools."
        )
    );
}

void MainWindow::closeEvent(QCloseEvent* event) {
    saveWorkspaceLayout();
    QMainWindow::closeEvent(event);
}

// -----------------------------------------------------------------------------
// Rev. 10 project delta journaling / recovery
// -----------------------------------------------------------------------------
bool MainWindow::appendProjectDelta(project::journal::DeltaRecord record) {
    if (m_rev6ToolsWidget == nullptr) return false;
    project::ProjectStore* store = m_rev6ToolsWidget->projectStore();
    if (store == nullptr) return false; // No .eproj session: editor edits stay unjournaled.
    std::string error;
    if (!store->appendDelta(std::move(record), nullptr, &error)) {
        core::Logger::instance().warn("Project delta journal append failed: " + error);
        return false;
    }
    return true;
}

void MainWindow::setupProjectJournal() {
    const QPointer<MainWindow> self(this);
    const auto alive = m_alive;
    m_projectDeltaSink = [self, alive](project::journal::DeltaRecord record) {
        if (!alive->load(std::memory_order_acquire) || !self) {
            return false;
        }
        return self->appendProjectDelta(std::move(record));
    };
    if (m_outlinerWidget != nullptr) m_outlinerWidget->setProjectDeltaSink(m_projectDeltaSink);
    if (m_inspectorWidget != nullptr) m_inspectorWidget->setProjectDeltaSink(m_projectDeltaSink);
}

bool MainWindow::copySelectedEntitiesToClipboard(QString* outError) {
    if (m_outlinerWidget == nullptr) {
        if (outError) *outError = QStringLiteral("The scene outliner is not available.");
        return false;
    }

    std::vector<core::EntityId> selection = m_outlinerWidget->selectedEntities();
    if (selection.empty() && m_selectedEntity.isValid()) selection.push_back(m_selectedEntity);
    std::unordered_set<std::uint64_t> selectedIds;
    selectedIds.reserve(selection.size());
    for (const core::EntityId id : selection) {
        if (id.isValid() && m_sceneService.getEntity(id)) selectedIds.insert(id.value);
    }
    if (selectedIds.empty()) {
        if (outError) *outError = QStringLiteral("Select one or more scene entities first.");
        return false;
    }

    // Selecting a parent copies its whole hierarchy once. A selected child whose
    // parent is not selected becomes a detached root in the serialized clipboard.
    std::vector<core::EntityId> roots;
    roots.reserve(selectedIds.size());
    for (const std::uint64_t rawId : selectedIds) {
        const core::EntityId id{rawId};
        bool hasSelectedAncestor = false;
        auto parent = m_sceneService.getEntityParent(id);
        std::unordered_set<std::uint64_t> visitedAncestors;
        while (parent && parent->isValid() && visitedAncestors.insert(parent->value).second) {
            if (selectedIds.contains(parent->value)) {
                hasSelectedAncestor = true;
                break;
            }
            parent = m_sceneService.getEntityParent(*parent);
        }
        if (!hasSelectedAncestor) roots.push_back(id);
    }
    std::sort(roots.begin(), roots.end(), [](core::EntityId a, core::EntityId b) {
        return a.value < b.value;
    });

    std::vector<core::EntityId> subtreeIds;
    std::unordered_set<std::uint64_t> visited;
    std::function<void(core::EntityId)> appendSubtree = [&](core::EntityId id) {
        if (!id.isValid() || !visited.insert(id.value).second || !m_sceneService.getEntity(id)) return;
        subtreeIds.push_back(id);
        for (const core::EntityId child : m_sceneService.getEntityChildren(id)) appendSubtree(child);
    };
    for (const core::EntityId root : roots) appendSubtree(root);
    if (subtreeIds.empty()) {
        if (outError) *outError = QStringLiteral("The selected entities no longer exist.");
        return false;
    }

    auto* clipboard = new QTemporaryFile(
        QDir::tempPath() + QStringLiteral("/irrcry_entity_clipboard_XXXXXX.prefab"), this);
    clipboard->setAutoRemove(true);
    if (!clipboard->open()) {
        if (outError) *outError = QStringLiteral("Could not create entity clipboard: %1").arg(clipboard->errorString());
        delete clipboard;
        return false;
    }
    const QString clipboardPath = clipboard->fileName();
    clipboard->close();

    std::string error;
    if (!m_sceneService.savePrefabToFile(subtreeIds, clipboardPath.toUtf8().toStdString(), &error, true)) {
        if (outError) *outError = QString::fromStdString(error);
        delete clipboard;
        return false;
    }

    if (m_entityClipboardFile != nullptr) delete m_entityClipboardFile;
    m_entityClipboardFile = clipboard;
    m_entityClipboardEntityCount = subtreeIds.size();
    if (outError) outError->clear();
    return true;
}

void MainWindow::pasteEntitiesFromClipboard(const core::Vec3& worldOffset) {
    if (m_entityClipboardFile == nullptr ||
        !QFileInfo::exists(m_entityClipboardFile->fileName())) {
        QMessageBox::information(this, QStringLiteral("Paste Entities"),
            QStringLiteral("The scene entity clipboard is empty. Copy or cut entities first."));
        return;
    }

    // Each undo command must own an immutable prefab source. The user may copy
    // another selection later; that must not invalidate an older command's redo.
    QFile clipboardSource(m_entityClipboardFile->fileName());
    if (!clipboardSource.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("Paste Entities"), clipboardSource.errorString());
        return;
    }
    const QByteArray prefabBytes = clipboardSource.readAll();
    clipboardSource.close();
    auto* commandSource = new QTemporaryFile(
        QDir::tempPath() + QStringLiteral("/irrcry_prefab_command_XXXXXX.prefab"), this);
    commandSource->setAutoRemove(true);
    if (!commandSource->open() || commandSource->write(prefabBytes) != prefabBytes.size() ||
        !commandSource->flush()) {
        const QString error = commandSource->errorString();
        delete commandSource;
        QMessageBox::warning(this, QStringLiteral("Paste Entities"), error);
        return;
    }
    const QString immutablePath = commandSource->fileName();
    commandSource->close();
    // commandSource is parented to MainWindow and intentionally remains alive
    // until the undo stack and all its factories are destroyed.
    instantiatePrefabUndoable(immutablePath, worldOffset);
}

void MainWindow::duplicateSelectedEntities(const core::Vec3& worldOffset) {
    QString error;
    if (!copySelectedEntitiesToClipboard(&error)) {
        QMessageBox::warning(this, QStringLiteral("Duplicate Entities"), error);
        return;
    }
    pasteEntitiesFromClipboard(worldOffset);
}

void MainWindow::instantiatePrefabUndoable(const QString& filePath, const core::Vec3& worldOffset) {
    if (!m_undoStack || filePath.isEmpty()) return;
    const QString suffix = QFileInfo(filePath).suffix().toLower();
    const auto factory = [this, filePath, worldOffset, suffix](std::string* error) -> std::vector<core::EntityId> {
        if (suffix == QStringLiteral("eprefab")) {
#if IRCRY_EDITOR_HAS_PREFABS
            prefab::Diagnostic diagnostic;
            std::vector<core::EntityId> ids;
            const bool success = instantiatePrefabAsset(
                core::pathFromUtf8(filePath.toUtf8().toStdString()), m_sceneService,
                worldOffset, &ids, &diagnostic);
            if (!success && error) *error = diagnostic.message.empty() ? "Prefab instantiation failed" : diagnostic.message;
            return success ? ids : std::vector<core::EntityId>{};
#else
            if (error) *error = "This editor build has no .eprefab runtime support";
            return {};
#endif
        }
        return m_sceneService.instantiatePrefabFromFile(filePath.toUtf8().toStdString(), worldOffset, error);
    };
    m_undoStack->push(new InstantiatePrefabCommand(
        &m_sceneService, QFileInfo(filePath).fileName().toStdString(), factory,
        [this]() { onSceneStructureChanged(); },
        [this](core::EntityId id) { if (id.isValid()) onEntitySelected(id); },
        m_projectDeltaSink,
        [](const std::string& error) { core::Logger::instance().error(error); }));
}

void MainWindow::onProjectOpened(const QString& path) {
    if (path.isEmpty()) { m_sceneSequence.reset(); m_activeBuildSceneIndex=0; return; }
    project::Project loaded;
    project::Diagnostic diagnostic;
    if (!project::load(core::pathFromUtf8(path.toUtf8().toStdString()), loaded, &diagnostic)) {
        QMessageBox::warning(this, QStringLiteral("Project Manifest"),
            QStringLiteral("The project opened, but its manifest could not be re-read:\n%1 (line %2, column %3)")
                .arg(QString::fromStdString(diagnostic.message))
                .arg(static_cast<qulonglong>(diagnostic.line))
                .arg(static_cast<qulonglong>(diagnostic.column)));
        offerProjectDeltaRecovery();
        return;
    }
    std::string sequenceError;
    if(!m_sceneSequence.configure(loaded,&sequenceError)) {
        QMessageBox::warning(this,QStringLiteral("Build Settings"),QString::fromStdString(sequenceError));
        return;
    }
    m_activeBuildSceneIndex=0;
    const QString projectRoot = QFileInfo(path).absolutePath();
    QDir::setCurrent(projectRoot);
    if (m_assetBrowserWidget != nullptr) m_assetBrowserWidget->setRootPath(projectRoot);
    setWindowTitle(QStringLiteral("IrrCry Editor — %1").arg(QString::fromStdString(loaded.name)));
    std::string loadError;
    if(!loadBuildSceneIndex(0,project::SceneLoadMode::Replace,&loadError))
        QMessageBox::warning(this,QStringLiteral("Start Scene Failed"),QString::fromStdString(loadError));
}

bool MainWindow::loadBuildSceneIndex(std::size_t buildIndex, project::SceneLoadMode mode, std::string* error) {
    if(!m_rev6ToolsWidget) { if(error)*error="no project session is active"; return false; }
    const bool transitioned=m_sceneSequence.transitionTo(buildIndex,mode,
        [this](const project::BuildScene& scene,project::SceneLoadMode loadMode,std::string* why) {
            if(loadMode!=project::SceneLoadMode::Replace) { if(why)*why="the current Irrlicht scene service supports replace transitions; additive scene composition is not yet implemented"; return false; }
            const QString projectFile=m_rev6ToolsWidget?m_rev6ToolsWidget->projectFilePath():QString{};
            const QString projectRoot=QFileInfo(projectFile).absolutePath();
            const QString absolute=QDir(projectRoot).filePath(QString::fromUtf8(scene.path.data(),static_cast<qsizetype>(scene.path.size())));
            const QString suffix=QFileInfo(absolute).suffix().toLower();
            if(suffix==QStringLiteral("tscn")) {
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
                m_sceneService.scene2D().clear();
                std::string sceneError;
                const auto rootNode=m_sceneService.scene2D().instantiateTscnFromFile(absolute.toUtf8().toStdString(),{},{},&sceneError);
                if(!rootNode.isValid()) { if(why)*why=sceneError; return false; }
                if(m_scene2DWidget) { m_scene2DWidget->rebuildTree(); m_scene2DWidget->setSelectedNode2D(rootNode); }
                if(m_viewportModeTabs&&m_viewport2D) { m_viewportModeTabs->setCurrentWidget(m_viewport2D); m_viewport2D->update(); }
#else
                if(why)*why=".tscn scene requested but the 2D editor is disabled in this build";
                return false;
#endif
            } else {
                if(m_graphEditorWidget)m_graphEditorWidget->stopSimulation();
                std::string sceneError;
                if(!m_sceneService.loadLevelFromFile(absolute.toUtf8().toStdString(),&sceneError)) { if(why)*why=sceneError; return false; }
                if(m_undoStack)m_undoStack->clear();
                onSceneInitialized();
                if(m_viewportModeTabs&&m_viewport)m_viewportModeTabs->setCurrentWidget(m_viewport);
            }
            if(m_eventWidget)m_eventWidget->setEvents(m_sceneService.levelEvents());
            QTimer::singleShot(0,this,[this]{if(m_levelEventRuntime){m_levelEventRuntime->setEvents(m_sceneService.levelEvents());(void)m_levelEventRuntime->trigger("Auto",0,"level-change");(void)m_levelEventRuntime->trigger("Parallel",0,"level-change");}});
            return true;
        },
        [](const project::BuildScene&,std::string*) { return true; },
        error);
    if(transitioned) m_activeBuildSceneIndex=buildIndex;
    return transitioned;
}

void MainWindow::onBuildSceneRequested(const QString& projectRelativePath, int buildIndex) {
    if(buildIndex<0) return;
    const auto resolved=m_rev6ToolsWidget?m_rev6ToolsWidget->buildScenePath(static_cast<std::size_t>(buildIndex),true):QString{};
    if(resolved.isEmpty() || resolved!=projectRelativePath) return;
    std::string error;
    if(!loadBuildSceneIndex(static_cast<std::size_t>(buildIndex),project::SceneLoadMode::Replace,&error))
        QMessageBox::warning(this,QStringLiteral("Open Build Scene Failed"),QString::fromStdString(error));
    else m_activeBuildSceneIndex=static_cast<std::size_t>(buildIndex);
}


void MainWindow::offerProjectDeltaRecovery() {
    if (m_rev6ToolsWidget == nullptr) return;
    project::ProjectStore* store = m_rev6ToolsWidget->projectStore();
    if (store == nullptr) return;

    const QPointer<MainWindow> self(this);
    project::journal::Snapshot snapshot;
    std::string error;
    if (!store->recoverDeltas(snapshot, &error)) {
        QMessageBox::warning(this, QStringLiteral("Project journal"),
            QStringLiteral("The project delta journal could not be read:\n%1").arg(QString::fromStdString(error)));
        return;
    }
    if (!self || snapshot.records.empty()) return;

    std::size_t transforms = 0, properties = 0, layers = 0, createsDeletes = 0;
    std::vector<std::uint64_t> touchedEntities;
    touchedEntities.reserve(snapshot.records.size());
    for (const auto& record : snapshot.records) {
        switch (record.kind) {
            case project::journal::DeltaKind::Transform: ++transforms; break;
            case project::journal::DeltaKind::Property: ++properties; break;
            case project::journal::DeltaKind::Layer: ++layers; break;
            case project::journal::DeltaKind::GraphNode: break; // journaled generically, not replayed by the 3D scene
            case project::journal::DeltaKind::DeleteEntity:
            case project::journal::DeltaKind::Custom: ++createsDeletes; break;
        }
        if (record.entityId != 0) touchedEntities.push_back(record.entityId);
    }
    std::sort(touchedEntities.begin(), touchedEntities.end());
    touchedEntities.erase(std::unique(touchedEntities.begin(), touchedEntities.end()), touchedEntities.end());
    const auto entities = touchedEntities.size();

    const auto answer = QMessageBox::question(
        this,
        QStringLiteral("Recover unsaved editor changes"),
        QStringLiteral(
            "The project delta journal holds %1 unsaved editor change(s) for %2 entitie(s):\n\n"
            "— Transforms: %3\n— Properties: %4\n— Layer moves: %5\n— Create/Delete/Graph: %6\n\n"
            "Apply them to the open scene?")
            .arg(static_cast<int>(snapshot.records.size()))
            .arg(static_cast<int>(entities))
            .arg(static_cast<int>(transforms))
            .arg(static_cast<int>(properties))
            .arg(static_cast<int>(layers))
            .arg(static_cast<int>(createsDeletes)),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
    if (self && answer == QMessageBox::Yes) {
        applyRecoveredDeltas(snapshot.records);
    }
}

void MainWindow::applyRecoveredDeltas(const std::vector<project::journal::DeltaRecord>& records) {
    std::size_t applied = 0, skipped = 0, unsupported = 0;
    for (const auto& record : records) {
        const core::EntityId entityId{record.entityId};
        bool ok = false;
        bool handled = true;
        switch (record.kind) {
            case project::journal::DeltaKind::Transform: {
                if (auto tf = project::journal::parseTransform(record.payload))
                    ok = m_sceneService.setEntityTransform(entityId, *tf);
                break;
            }
            case project::journal::DeltaKind::Property:
                if (record.key == project::journal::kKeyName) {
                    if (auto name = project::journal::parseEntityName(record.payload))
                        ok = m_sceneService.setEntityName(entityId, *name);
                } else if (record.key == project::journal::kKeyVisible) {
                    if (auto visible = project::journal::parseEntityVisible(record.payload))
                        ok = m_sceneService.setEntityVisible(entityId, *visible);
                } else if (record.key == project::journal::kKeyMaterial) {
                    if (auto material = project::journal::parseMaterialChange(record.payload))
                        ok = m_sceneService.setEntityMaterial(entityId, fromJournalMaterial(*material));
                } else {
                    handled = false;
                }
                break;
            case project::journal::DeltaKind::Custom:
                if (record.key == project::journal::kKeyEntityCreate) {
                    if (auto snapshot = project::journal::parseEntitySnapshot(record.payload)) {
                        const core::EntityId created = m_sceneService.createEntity(
                            static_cast<engine::EntityKind>(snapshot->kind),
                            snapshot->name,
                            core::LayerId{snapshot->layerId},
                            snapshot->transform,
                            snapshot->visible,
                            core::EntityId{snapshot->entityId},
                            snapshot->assetPath,
                            snapshot->groupName);
                        if (created.isValid() && snapshot->parentId != 0)
                            (void)m_sceneService.setEntityParent(created, core::EntityId{snapshot->parentId});
                        if (created.isValid() && snapshot->material)
                            (void)m_sceneService.setEntityMaterial(created, fromJournalMaterial(*snapshot->material));
                        ok = created.isValid();
                    }
                } else {
                    handled = false;
                }
                break;
            case project::journal::DeltaKind::DeleteEntity:
                ok = m_sceneService.destroyEntity(entityId);
                break;
            case project::journal::DeltaKind::GraphNode:
                handled = false;
                break;
        }
        if (!handled) {
            ++unsupported; // Graph/2D-specific payloads are journaled generically but not replayed yet.
        } else if (ok) {
            ++applied;
        } else {
            ++skipped; // Entity absent or payload invalid: stale delta.
        }
    }
    onSceneStructureChanged();
    if (m_inspectorWidget != nullptr) {
        m_inspectorWidget->refreshFromService();
    }
    QMessageBox::information(this, QStringLiteral("Recovery applied"),
        QStringLiteral("Applied %1 delta(s); skipped %2 stale delta(s); %3 unsupported delta type(s).")
            .arg(static_cast<int>(applied))
            .arg(static_cast<int>(skipped))
            .arg(static_cast<int>(unsupported)));
    core::Logger::instance().info("Journal recovery applied " + std::to_string(applied) + " delta(s), skipped "
        + std::to_string(skipped) + ", unsupported " + std::to_string(unsupported) + ".");
}

} // namespace irrcry::editor
