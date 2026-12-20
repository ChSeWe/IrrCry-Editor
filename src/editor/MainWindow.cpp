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
#include <QSettings>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QUndoStack>
#include <QApplication>
#include <QLineEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QProcess>
#include <QProgressDialog>
#include <QVBoxLayout>
#include <QDir>
#include <QSysInfo>
#include <QStandardPaths>
#include <cmath>
#include <filesystem>
#include <limits>
#include <algorithm>
#include <sstream>

namespace irrcry::editor {

namespace {
constexpr const char* kSettingsGroupWindow = "Workspace/IrrCryEditor_3_CryStyle";
constexpr const char* kSettingsKeyGeometry = "geometry";
constexpr const char* kSettingsKeyState    = "windowState";
} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , m_undoStack(new QUndoStack(this)) {
    icons::initialize();
    setObjectName(QStringLiteral("MainWindow"));
    setWindowTitle(QStringLiteral("IrrCry Editor — 2D/3D Workspace"));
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
    resize(1680, 980);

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
    m_viewportModeTabs->addTab(m_viewport, icons::get(QStringLiteral("irrlicht_3d_cube")), QStringLiteral("Perspective"));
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
                prefab::Diagnostic diagnostic;
                const bool created = instantiatePrefabAsset(core::pathFromUtf8(assetPath.toUtf8().toStdString()), self->m_sceneService, &diagnostic);
                if (!created) {
                    QMessageBox::warning(self, QStringLiteral("Prefab instantiation failed"),
                        QString::fromStdString(diagnostic.message));
                    return;
                }
                self->onSceneStructureChanged();
                core::Logger::instance().info("Instantiated prefab: " + assetPath.toUtf8().toStdString());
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
            std::string err;
            const auto ids = m_sceneService.instantiatePrefabFromFile(filePath.toUtf8().toStdString(), {0.0f, 0.0f, 0.0f}, &err);
            if (!ids.empty()) {
                onSceneStructureChanged();
                onEntitySelected(ids.front());
            } else if (!err.empty()) {
                core::Logger::instance().error(err);
            }
        });
        connect(m_assetBrowserWidget, &AssetBrowserDock::openMaterialRequested, this, [this](const QString& filePath) {
            if (m_rev6ToolsWidget != nullptr) m_rev6ToolsWidget->openMaterialFile(filePath);
            if (m_rev6ToolsDock != nullptr) { m_rev6ToolsDock->show(); m_rev6ToolsDock->raise(); m_rev6ToolsDock->activateWindow(); }
        });
        connect(m_assetBrowserWidget, &AssetBrowserDock::openShaderRequested, this, [this](const QString& filePath) {
            if (m_rev6ToolsWidget != nullptr) m_rev6ToolsWidget->openShaderFile(filePath);
            if (m_rev6ToolsDock != nullptr) { m_rev6ToolsDock->show(); m_rev6ToolsDock->raise(); m_rev6ToolsDock->activateWindow(); }
        });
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
    m_createObjectsDock = new QDockWidget(QStringLiteral("Create Objects"), this);
    m_createObjectsDock->setObjectName(QStringLiteral("CreateObjectsDock"));
    m_createObjectsDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_createObjectsWidget = new CreateObjectsDock(m_createObjectsDock);
    m_createObjectsDock->setWidget(m_createObjectsWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_createObjectsDock);

    // Left Dock: Layer & Group Scene Explorer
    m_outlinerDock = new QDockWidget(QStringLiteral("Scene Explorer"), this);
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
    m_rev6ToolsDock = new QDockWidget(QStringLiteral("Material / Shader / UI Editors"), this);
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

    m_rollupInspectorDock->raise();

    // Use the provided icon atlas consistently on dock-window actions and title chrome.
    const auto setDockIcon = [](QDockWidget* dock, const QString& iconName) {
        if (dock != nullptr) dock->setWindowIcon(icons::get(iconName));
    };
    setDockIcon(m_createObjectsDock, QStringLiteral("viewport_2d3d"));
    setDockIcon(m_outlinerDock, QStringLiteral("ecs_entity"));
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    setDockIcon(m_scene2DDock, QStringLiteral("sprite_atlas"));
#endif
    setDockIcon(m_rollupInspectorDock, QStringLiteral("graph_class"));
    setDockIcon(m_terrainEnvDock, QStringLiteral("terrain_sculpt"));
    setDockIcon(m_unityToolsDock, QStringLiteral("ik_animation"));
    setDockIcon(m_physicsInspectorDock, QStringLiteral("jolt_rigidbody"));
    setDockIcon(m_rev6ToolsDock, QStringLiteral("shader_node"));
#if IRCRY_EDITOR_HAS_WORLD_TOOLS
    setDockIcon(m_worldToolsDock, QStringLiteral("spline"));
#endif
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    setDockIcon(m_diagnosticsDock, QStringLiteral("fps_profiler"));
#endif
#if IRCRY_EDITOR_HAS_PREFABS
    setDockIcon(m_prefabEditorDock, QStringLiteral("prefab_override"));
#endif

    // Bottom Docks: Console, Flow Graph, Script Editor 2D, TrackView, Asset Browser
    m_consoleDock = new QDockWidget(QStringLiteral("Console"), this);
    m_consoleDock->setObjectName(QStringLiteral("ConsoleDock"));
    m_consoleDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_consoleWidget = new ConsoleDock(m_consoleDock);
    m_consoleDock->setWidget(m_consoleWidget);
    m_consoleDock->setWindowIcon(icons::get(QStringLiteral("job_threads")));
    addDockWidget(Qt::BottomDockWidgetArea, m_consoleDock);
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    if (m_diagnosticsDock != nullptr) tabifyDockWidget(m_consoleDock, m_diagnosticsDock);
#endif

    m_flowGraphDock = new QDockWidget(QStringLiteral("Flow Graph — Separate Tool Window"), this);
    m_flowGraphDock->setObjectName(QStringLiteral("FlowGraphDock"));
    m_flowGraphDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_graphEditorWidget = new GraphEditorWidget(&m_sceneService, m_flowGraphDock);
    m_flowGraphDock->setWidget(m_graphEditorWidget);
    m_flowGraphDock->setWindowIcon(icons::get(QStringLiteral("graph_class")));
    addDockWidget(Qt::BottomDockWidgetArea, m_flowGraphDock);
    tabifyDockWidget(m_consoleDock, m_flowGraphDock);

    m_scriptEditorDock = new QDockWidget(QStringLiteral("2D Script Editor"), this);
    m_scriptEditorDock->setObjectName(QStringLiteral("ScriptEditorDock"));
    m_scriptEditorDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_scriptEditorWidget = new ScriptEditorDock(&m_sceneService, m_scriptEditorDock);
    m_scriptEditorDock->setWidget(m_scriptEditorWidget);
    m_scriptEditorDock->setWindowIcon(icons::get(QStringLiteral("lua")));
    addDockWidget(Qt::BottomDockWidgetArea, m_scriptEditorDock);
    tabifyDockWidget(m_consoleDock, m_scriptEditorDock);

    m_trackViewDock = new QDockWidget(QStringLiteral("TrackView / Animation Timeline"), this);
    m_trackViewDock->setObjectName(QStringLiteral("TrackViewDock"));
    m_trackViewDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_trackViewWidget = new TrackViewDock(&m_sceneService, m_trackViewDock);
    m_trackViewDock->setWidget(m_trackViewWidget);
    m_trackViewDock->setWindowIcon(icons::get(QStringLiteral("timeline")));
    addDockWidget(Qt::BottomDockWidgetArea, m_trackViewDock);
    tabifyDockWidget(m_consoleDock, m_trackViewDock);

    m_assetBrowserDock = new QDockWidget(QStringLiteral("Asset Browser"), this);
    m_assetBrowserDock->setObjectName(QStringLiteral("AssetBrowserDock"));
    m_assetBrowserDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_assetBrowserWidget = new AssetBrowserDock(m_assetBrowserDock);
    m_assetBrowserDock->setWidget(m_assetBrowserWidget);
    m_assetBrowserDock->setWindowIcon(icons::get(QStringLiteral("project_eproj")));
    addDockWidget(Qt::BottomDockWidgetArea, m_assetBrowserDock);
    tabifyDockWidget(m_consoleDock, m_assetBrowserDock);

    // Keep the content browser as the permanent lower work area (similar to UE's
    // Content Drawer); the console remains one click away as a sibling tab.
    tabifyDockWidget(m_assetBrowserDock, m_consoleDock);
    m_assetBrowserDock->raise();

    m_eventDock = new QDockWidget(QStringLiteral("Level Events"), this);
    m_eventDock->setObjectName(QStringLiteral("LevelEventDock"));
    m_eventDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    m_eventWidget = new EventDock(m_eventDock);
    m_eventDock->setWidget(m_eventWidget);
    m_eventDock->setWindowIcon(icons::get(QStringLiteral("event_bus")));
    addDockWidget(Qt::RightDockWidgetArea, m_eventDock);
    tabifyDockWidget(m_rollupInspectorDock, m_eventDock);
    connect(m_eventWidget, &EventDock::eventsChanged, this, [this]() {
        if (m_eventWidget) { m_sceneService.setLevelEvents(m_eventWidget->events()); if(m_levelEventRuntime)m_levelEventRuntime->setEvents(m_eventWidget->events()); }
        if (statusBar()) statusBar()->showMessage(QStringLiteral("Level events updated — save the level to persist changes"), 2500);
    });
    m_eventWidget->setEvents(m_sceneService.levelEvents());

    events::EventHost eventHost;
    eventHost.getNumber = [this](std::string_view key) { const auto it=m_eventNumbers.find(std::string(key)); return it==m_eventNumbers.end()?0.0:it->second; };
    eventHost.getBoolean = [this](std::string_view key) { const auto it=m_eventBooleans.find(std::string(key)); return it!=m_eventBooleans.end()&&it->second; };
    eventHost.setNumber = [this](std::string_view key,double value) { m_eventNumbers[std::string(key)]=value; };
    eventHost.setBoolean = [this](std::string_view key,bool value) { m_eventBooleans[std::string(key)]=value; };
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
        case events::EventCommand::ChangeLevel: { std::string err; const bool ok=m_sceneService.loadLevelFromFile(cmd.target,&err); if(ok){onSceneInitialized();if(m_eventWidget)m_eventWidget->setEvents(m_sceneService.levelEvents());QTimer::singleShot(0,this,[this]{if(m_levelEventRuntime){m_levelEventRuntime->setEvents(m_sceneService.levelEvents());(void)m_levelEventRuntime->trigger("Auto",0,"level-change");(void)m_levelEventRuntime->trigger("Parallel",0,"level-change");}});} else if(!err.empty())core::Logger::instance().error(err); return ok; }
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
    connect(m_viewport,&IrrViewportWidget::assetDropped,this,[this](const QString& path,const QString& tag,const QString& name,float worldX,float worldY,float worldZ){
        if(tag==QStringLiteral("Mesh")) {
            core::Transform tf; tf.position={worldX,worldY,worldZ};
            const auto id=m_sceneService.createEntity(engine::EntityKind::MeshAsset,name.toStdString(),m_sceneService.defaultLayerId(),tf,true,{},path.toUtf8().toStdString());
            if(id.isValid()){onSceneStructureChanged();onEntitySelected(id);}
        } else if(tag==QStringLiteral("Legacy Prefab") || tag==QStringLiteral("Prefab Asset")) {
            std::string err; const auto ids=m_sceneService.instantiatePrefabFromFile(path.toUtf8().toStdString(),{worldX,worldY,worldZ},&err);
            if(!ids.empty()){onSceneStructureChanged();onEntitySelected(ids.front());} else if(!err.empty())core::Logger::instance().error(err);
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

    // Tool windows are true top-level floating QDockWidgets on first launch. They
    // can still be docked manually by users, but are never forced into the bottom tab strip.
    auto makeFloatingTool = [](QDockWidget* dock, const QRect& geometry) {
        if (!dock) return;
        dock->setFloating(true);
        dock->setGeometry(geometry);
        dock->hide();
    };
    makeFloatingTool(m_flowGraphDock, QRect(220, 110, 1080, 690));
    makeFloatingTool(m_trackViewDock, QRect(180, 160, 1220, 560));
    makeFloatingTool(m_scriptEditorDock, QRect(260, 180, 1000, 650));
    makeFloatingTool(m_rev6ToolsDock, QRect(300, 120, 1100, 720));
    // Keep the default screenshot-like workspace clean. Specialist panels remain
    // available from View/Window and can be re-docked at any time.
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    makeFloatingTool(m_scene2DDock, QRect(120, 150, 360, 620));
#endif
    makeFloatingTool(m_unityToolsDock, QRect(280, 150, 520, 720));
    makeFloatingTool(m_physicsInspectorDock, QRect(320, 170, 520, 700));
#if IRCRY_EDITOR_HAS_WORLD_TOOLS
    makeFloatingTool(m_worldToolsDock, QRect(360, 190, 560, 720));
#endif
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    makeFloatingTool(m_diagnosticsDock, QRect(400, 210, 900, 520));
#endif
#if IRCRY_EDITOR_HAS_PREFABS
    makeFloatingTool(m_prefabEditorDock, QRect(440, 230, 680, 700));
#endif

    // Match the narrow left creation/explorer column and compact right inspector column.
    // Avoid cross-area resizeDocks calls: Qt may otherwise produce inconsistent splitter ratios.
    resizeDocks({m_createObjectsDock, m_outlinerDock}, {190, 500}, Qt::Vertical);
    resizeDocks({m_createObjectsDock, m_outlinerDock}, {250, 250}, Qt::Horizontal);
    resizeDocks({m_rollupInspectorDock, m_terrainEnvDock}, {300, 300}, Qt::Horizontal);
    resizeDocks({m_assetBrowserDock}, {250}, Qt::Vertical);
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

    auto* openAction = fileMenu->addAction(QStringLiteral("&Open Level (.crylevel)..."), this, &MainWindow::onOpenLevelClicked);
    openAction->setShortcut(QKeySequence::Open);

    auto* saveAction = fileMenu->addAction(QStringLiteral("&Save Level (.crylevel)..."), this, &MainWindow::onSaveLevelClicked);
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
    editMenu->addSeparator();
    auto* deleteAction = editMenu->addAction(
        QStringLiteral("&Delete Selected"),
        this,
        &MainWindow::onDeleteSelectedRequested
    );
    deleteAction->setShortcut(QKeySequence::Delete);

    // --- View & Workspaces Menu ---
    auto* viewMenu = bar->addMenu(QStringLiteral("&View"));
    auto addDockToggle = [viewMenu](QDockWidget* dock) {
        if (dock == nullptr) return;
        QAction* action = dock->toggleViewAction();
        const QString objectName = dock->objectName();
        const QHash<QString, QString> dockIcons{
            {QStringLiteral("CreateObjectsDock"), QStringLiteral("viewport_2d3d")},
            {QStringLiteral("SceneOutlinerDock"), QStringLiteral("ecs_entity")},
            {QStringLiteral("Scene2DDock"), QStringLiteral("sprite_atlas")},
            {QStringLiteral("RollupInspectorDock"), QStringLiteral("graph_class")},
            {QStringLiteral("TerrainEnvDock"), QStringLiteral("terrain_sculpt")},
            {QStringLiteral("UnityToolsDock"), QStringLiteral("ik_animation")},
            {QStringLiteral("PhysicsInspectorDock"), QStringLiteral("jolt_rigidbody")},
            {QStringLiteral("Rev6ToolsDock"), QStringLiteral("shader_node")},
            {QStringLiteral("WorldToolsDock"), QStringLiteral("spline")},
            {QStringLiteral("DiagnosticsDock"), QStringLiteral("fps_profiler")},
            {QStringLiteral("PrefabEditorDock"), QStringLiteral("prefab_override")},
            {QStringLiteral("ConsoleDock"), QStringLiteral("job_threads")},
            {QStringLiteral("FlowGraphDock"), QStringLiteral("graph_class")},
            {QStringLiteral("ScriptEditorDock"), QStringLiteral("lua")},
            {QStringLiteral("TrackViewDock"), QStringLiteral("timeline")},
            {QStringLiteral("AssetBrowserDock"), QStringLiteral("project_eproj")}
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
    viewMenu->addSeparator();

    auto* workspaceMenu = viewMenu->addMenu(QStringLiteral("&Workspaces"));
    workspaceMenu->addAction(QStringLiteral("Save Current Layout"), this, &MainWindow::saveWorkspaceLayout);
    workspaceMenu->addAction(QStringLiteral("Reset Default Workspace"), this, &MainWindow::resetDefaultLayout);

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

    // --- Tools / Extension Manager ---
    auto* toolsMenu = bar->addMenu(QStringLiteral("&Tools"));
    auto* createAssetAction = toolsMenu->addAction(QStringLiteral("Create / Import Asset…"));
    createAssetAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+A")));
    connect(createAssetAction, &QAction::triggered, this, &MainWindow::showAssetCreator);
    toolsMenu->addAction(QStringLiteral("Asset Import / Properties Studio…"), this, &MainWindow::showAssetWorkbench);
    toolsMenu->addSeparator();
    auto* pluginManagerAction = toolsMenu->addAction(QStringLiteral("Editor Extensions & Asset Databases…"), this, &MainWindow::showPluginManager);
    pluginManagerAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+P")));

    // Independent tool-window launcher. These windows open separately from the dock layout.
    auto* windowMenu = bar->addMenu(QStringLiteral("&Window"));
    auto addToolWindowAction = [windowMenu](const QString& label, QDockWidget* dock) {
        if (!dock) return;
        QAction* action = windowMenu->addAction(dock->windowIcon(), label);
        action->setToolTip(label);
        QObject::connect(action, &QAction::triggered, dock, [dock]() {
            dock->show(); dock->raise(); dock->activateWindow();
        });
    };
    addToolWindowAction(QStringLiteral("Level Events"), m_eventDock);
    addToolWindowAction(QStringLiteral("Flow Graph Editor"), m_flowGraphDock);
    addToolWindowAction(QStringLiteral("Material / Shader / Runtime UI"), m_rev6ToolsDock);
    addToolWindowAction(QStringLiteral("TrackView / Animation Timeline"), m_trackViewDock);
    addToolWindowAction(QStringLiteral("Script Editor"), m_scriptEditorDock);
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    addToolWindowAction(QStringLiteral("2D Scene / TileMap"), m_scene2DDock);
#endif
    addToolWindowAction(QStringLiteral("Unity Workflow / Animator"), m_unityToolsDock);
    addToolWindowAction(QStringLiteral("Physics Inspector"), m_physicsInspectorDock);
#if IRCRY_EDITOR_HAS_WORLD_TOOLS
    addToolWindowAction(QStringLiteral("World Authoring / Terrain / Foliage"), m_worldToolsDock);
#endif
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    addToolWindowAction(QStringLiteral("Profiler / Frame Debugger / Diagnostics"), m_diagnosticsDock);
#endif
    windowMenu->addAction(QStringLiteral("Create / Import Asset…"), this, &MainWindow::showAssetCreator);
    windowMenu->addAction(QStringLiteral("Asset Import / Properties Studio"), this, &MainWindow::showAssetWorkbench);
#if IRCRY_EDITOR_HAS_PREFABS
    addToolWindowAction(QStringLiteral("Prefab Editor"), m_prefabEditorDock);
#endif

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

    if (undoAction != nullptr) {
        undoAction->setIcon(icons::get(QStringLiteral("delta_journal")));
        undoAction->setToolTip(QStringLiteral("Undo"));
        m_mainToolBar->addAction(undoAction);
    }
    if (redoAction != nullptr) {
        redoAction->setIcon(icons::get(QStringLiteral("hot_reload")));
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

    m_gizmoSelectAction = makeGizmoBtn(QStringLiteral("Select (1)"), QStringLiteral("viewport_2d3d"), engine::GizmoMode::Select);
    m_gizmoMoveAction   = makeGizmoBtn(QStringLiteral("Move (2)"), QStringLiteral("snap_grid"), engine::GizmoMode::Move);
    m_gizmoRotateAction = makeGizmoBtn(QStringLiteral("Rotate (3)"), QStringLiteral("spline"), engine::GizmoMode::Rotate);
    m_gizmoScaleAction  = makeGizmoBtn(QStringLiteral("Scale (4)"), QStringLiteral("upscaling"), engine::GizmoMode::Scale);
    m_gizmoSelectAction->setChecked(true);

    m_mainToolBar->addSeparator();
    icons::apply(m_gridSnapAction, QStringLiteral("snap_grid"), QStringLiteral("Grid Snap"));
    icons::apply(m_angleSnapAction, QStringLiteral("box2d_box"), QStringLiteral("Angle Snap"));
    icons::apply(m_multiViewAction, QStringLiteral("viewport_2d3d"), QStringLiteral("Quad Multi-View"));
    icons::apply(m_gridAction, QStringLiteral("snap_grid"), QStringLiteral("Show Editor Grid"));
    icons::apply(m_physicsDebugDrawAction, QStringLiteral("jolt_rigidbody"), QStringLiteral("Physics Debug-Draw"));
    icons::apply(focusAction, QStringLiteral("prefab_override"), QStringLiteral("Focus Selected"));
    icons::apply(resetCamAction, QStringLiteral("irrlicht_3d_cube"), QStringLiteral("Reset Camera"));
    m_mainToolBar->addAction(m_gridSnapAction);
    m_mainToolBar->addAction(m_angleSnapAction);
    m_mainToolBar->addAction(m_multiViewAction);
    m_mainToolBar->addAction(m_gridAction);
    m_mainToolBar->addAction(m_physicsDebugDrawAction);
    m_mainToolBar->addAction(focusAction);
    m_mainToolBar->addAction(resetCamAction);

    m_mainToolBar->addSeparator();
    m_playSimulateAction = m_mainToolBar->addAction(icons::get(QStringLiteral("animated_sprite")), QStringLiteral("Play / Simulate (Ctrl+G)"));
    m_playSimulateAction->setToolTip(QStringLiteral("Play / Simulate (Ctrl+G)"));
    m_playSimulateAction->setCheckable(true);
    m_playSimulateAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+G")));
    connect(m_playSimulateAction, &QAction::toggled, this, &MainWindow::onPlaySimulateToggled);
    viewportMenu->addSeparator();
    viewportMenu->addAction(m_playSimulateAction);

    m_mainToolBar->addSeparator();
    if (m_flowGraphDock != nullptr) {
        auto* flowGraphBtnAction = m_flowGraphDock->toggleViewAction();
        flowGraphBtnAction->setText(QStringLiteral("Flow Graph"));
        flowGraphBtnAction->setIcon(icons::get(QStringLiteral("graph_class")));
        flowGraphBtnAction->setToolTip(QStringLiteral("Open Flow Graph Editor"));
        m_mainToolBar->addAction(flowGraphBtnAction);
    }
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
    if (!m_selectedEntity.isValid() || m_undoStack == nullptr) return;
    const auto rec = m_sceneService.getEntity(m_selectedEntity);
    if (!rec) return;

    const QPointer<MainWindow> self(this);
    const auto alive = m_alive;
    m_undoStack->push(new DeleteEntityCommand(
        &m_sceneService,
        *rec,
        [self, alive]() {
            if (alive->load(std::memory_order_acquire) && self) {
                self->onSceneStructureChanged();
            }
        },
        [self, alive](core::EntityId restoredId) {
            if (alive->load(std::memory_order_acquire) && self) {
                self->onEntitySelected(restoredId);
            }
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
                else if (fieldType == "EntityGuid") portType = core::PortDataType::EntityId;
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
        this, QStringLiteral("Open IrrCry Level"), QString(), QStringLiteral("IrrCry Level (*.crylevel *.xml)")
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
        this, QStringLiteral("Save IrrCry Level"), QStringLiteral("level.crylevel"), QStringLiteral("CryLevel (*.crylevel)")
    );
    if (!self || path.isEmpty()) return;

    std::string err;
    if (m_sceneService.saveLevelToFile(path.toUtf8().toStdString(), &err)) {
        core::Logger::instance().info("Saved level: " + path.toUtf8().toStdString());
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
    QSettings settings;
    settings.beginGroup(QLatin1String(kSettingsGroupWindow));
    settings.setValue(QLatin1String(kSettingsKeyGeometry), saveGeometry());
    settings.setValue(QLatin1String(kSettingsKeyState), saveState());
    settings.endGroup();

    core::Logger::instance().info("Workspace layout saved.");
    if (auto* sb = statusBar()) sb->showMessage(QStringLiteral("Workspace layout saved"), 2500);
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

void MainWindow::resetDefaultLayout() {
    restoreGeometry(m_defaultGeometry);
    restoreState(m_defaultState);
    if (m_assetBrowserDock != nullptr) m_assetBrowserDock->raise();
    if (m_flowGraphDock != nullptr) m_flowGraphDock->hide();
    if (m_trackViewDock != nullptr) m_trackViewDock->hide();
    if (m_scriptEditorDock != nullptr) m_scriptEditorDock->hide();
    if (m_rev6ToolsDock != nullptr) m_rev6ToolsDock->hide();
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

void MainWindow::onProjectOpened(const QString& path) {
    if (path.isEmpty()) {
        // The journal sink reads the store lazily, so closing/failed opens need no rewire.
        return;
    }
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

    const QString projectRoot = QFileInfo(path).absolutePath();
    QDir::setCurrent(projectRoot); // Relative source/texture references resolve from the project root.
    if (m_assetBrowserWidget != nullptr) m_assetBrowserWidget->setRootPath(projectRoot);
    setWindowTitle(QStringLiteral("IrrCry Editor — %1").arg(QString::fromStdString(loaded.name)));
    if (!loaded.startScene.empty()) {
        const QString scenePath = QDir(projectRoot).filePath(QString::fromStdString(loaded.startScene));
        if (QFileInfo::exists(scenePath)) {
            const QString suffix = QFileInfo(scenePath).suffix().toLower();
            if (suffix == QStringLiteral("tscn")) {
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
                m_sceneService.scene2D().clear();
                std::string sceneError;
                const auto rootNode = m_sceneService.scene2D().instantiateTscnFromFile(scenePath.toUtf8().toStdString(), {}, {}, &sceneError);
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
                    QMessageBox::warning(this, QStringLiteral("Start Scene Failed"), QString::fromStdString(sceneError));
                }
#else
                core::Logger::instance().warn("Project start scene is .tscn but the 2D Scene Editor is disabled in this build.");
#endif
            } else {
                if (m_graphEditorWidget != nullptr) m_graphEditorWidget->stopSimulation();
                std::string sceneError;
                if (m_sceneService.loadLevelFromFile(scenePath.toUtf8().toStdString(), &sceneError)) {
                    if (m_undoStack != nullptr) m_undoStack->clear();
                    onSceneInitialized();
                    if (m_viewportModeTabs != nullptr && m_viewport != nullptr) m_viewportModeTabs->setCurrentWidget(m_viewport);
                } else {
                    QMessageBox::warning(this, QStringLiteral("Start Scene Failed"), QString::fromStdString(sceneError));
                }
            }
        } else {
            QMessageBox::warning(this, QStringLiteral("Start Scene Missing"),
                QStringLiteral("The project start scene does not exist:\n%1").arg(scenePath));
        }
    }
    if (m_statusModeLabel != nullptr) m_statusModeLabel->setText(QStringLiteral("Project: %1").arg(QString::fromStdString(loaded.name)));
    offerProjectDeltaRecovery();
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
