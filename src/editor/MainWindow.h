#pragma once

#include "core/Types.h"
#include "core/Logger.h"
#include "engine/IrrlichtSceneService.h"
#include "events/LevelEventRuntime.h"
#include "project/journal/DeltaPayload.h"
#include "project/SceneSequence.h"
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
#include "diagnostics/CrashReporter.h"
#include "runtime/Profiler.h"
#include "diagnostics/FrameDebugger.h"
#endif
#if IRCRY_EDITOR_HAS_WORLD_TOOLS
#include "world_tools/WorldAuthoring.h"
#endif

#include <QByteArray>
#include <QHash>
#include <QStringList>
#include <QMainWindow>
#include <QString>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>
#include <unordered_map>

class QAction;
class QCloseEvent;
class QDockWidget;
class QLabel;
class QTabWidget;
class QToolBar;
class QTemporaryFile;
class QUndoStack;
class QTimer;
class QProcess;

namespace irrcry::editor {

class AssetBrowserDock;
class EventDock;
class ConsoleDock;
class CreateObjectsDock;
class AssetWorkbenchWindow;
class PluginManagerWindow;
class GraphEditorWidget;
class InspectorDock;
class IrrViewportWidget;
class OutlinerDock;
class PhysicsInspectorPanel;
class Rev6ToolsDock;
class ScriptEditorDock;
class TerrainEnvDock;
class TrackViewDock;
class UnityToolsDock;
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
class Viewport2DWidget;
class Scene2DDock;
#endif
class WorldToolsDock;
class DiagnosticsDock;
class PrefabEditorDock;
class SandboxFeatureCatalogDock;
class AuthoringSuiteDock;

/**
 * @brief Main Sandbox window modeled after CRYENGINE 3.5.8 / 5.7.1 docking layout,
 *        extended with native Godot 2D pixel space and Unity workflow tooling.
 */
class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    /** Returns the one canonical QAction registered for a stable editor tool id. */
    [[nodiscard]] QAction* toolAction(const QString& id) const;
    /** Stable ids of all individually exposed editor tools. */
    [[nodiscard]] QStringList toolActionIds() const;

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void onSceneInitialized();
    void onEntitySelected(irrcry::core::EntityId entityId);
    void onSceneStructureChanged();
    void onEntityMutated(irrcry::core::EntityId entityId);
    void onDeleteSelectedRequested();
    void onGizmoModeSelected(irrcry::engine::GizmoMode mode);
    void onPlaySimulateToggled(bool active);
    void onSnapToggled();
    void onOpenLevelClicked();
    void onSaveLevelClicked();
    void onExportGameClicked();
    void onOpenProjectClicked();
    void onBuildSceneRequested(const QString& projectRelativePath, int buildIndex);
    void showLatestCrashLog();

    void onViewportStatsUpdated(double fps, int physicalWidth, int physicalHeight);
    void onViewportFrameTimeUpdated(double frameIntervalMs, double renderCpuMs, quint64 triangles);
    void onViewportGpuTimingUpdated(quint64 frameId, double gpuMs);
    void onCameraMoved(float x, float y, float z);
    void onConsoleCommandSubmitted(const QString& command);
    void saveWorkspaceLayout();
    void loadWorkspaceLayout();
    void renameWorkspaceLayout();
    void deleteWorkspaceLayout();
    void resetDefaultLayout();
    void applyEditorSkin(const QString& skinName);
    void customizeQuickAccessBar();
    void reloadQuickAccessBar();
    void customizeKeyboard();
    void importShortcutProfile();
    void exportShortcutProfile();
    void applySavedShortcutProfile();
    void configureToolboxMacros();
    void reloadToolboxMacros();
    void showAboutDialog();
    void showPluginManager();
    void showAssetWorkbench();
    void showAssetCreator();

private:
    void setupMenusAndToolbar();
    void setupDockWidgets();
    void setupStatusBar();

    void restoreWorkspaceLayout();

    // --- Rev. 10 project delta journaling / recovery ---
    /** Appends a serialized editor mutation to the open project's delta journal. */
    bool appendProjectDelta(project::journal::DeltaRecord record);
    void setupProjectJournal();
    void onProjectOpened(const QString& path);
    bool loadBuildSceneIndex(std::size_t buildIndex, project::SceneLoadMode mode=project::SceneLoadMode::Replace, std::string* error=nullptr);
    void offerProjectDeltaRecovery();
    void applyRecoveredDeltas(const std::vector<project::journal::DeltaRecord>& records);
    void addEClassToFlowGraph(const QString& filePath);
    void instantiatePrefabUndoable(const QString& filePath, const core::Vec3& worldOffset);
    bool copySelectedEntitiesToClipboard(QString* outError = nullptr);
    void pasteEntitiesFromClipboard(const core::Vec3& worldOffset = {2.0f, 0.0f, 2.0f});
    void duplicateSelectedEntities(const core::Vec3& worldOffset = {1.5f, 0.0f, 1.5f});

    std::shared_ptr<std::atomic_bool> m_alive{std::make_shared<std::atomic_bool>(true)};
    engine::IrrlichtSceneService m_sceneService;
    std::unique_ptr<events::LevelEventRuntime> m_levelEventRuntime;
    project::SceneSequenceRuntime m_sceneSequence;
    std::size_t m_activeBuildSceneIndex{0};
    QTimer* m_levelEventTimer{nullptr};
    std::unordered_map<std::string, double> m_eventNumbers;
    std::unordered_map<std::string, bool> m_eventBooleans;
    std::unordered_map<std::string, std::string> m_eventStrings;
    std::unordered_map<std::string, core::Vec3> m_eventVectors;
    QUndoStack* m_undoStack{nullptr};
    QProcess* m_exportProcess{nullptr};
    QTemporaryFile* m_holdSnapshotFile{nullptr};
    bool m_holdSnapshotIs2D{false};
    QTemporaryFile* m_entityClipboardFile{nullptr};
    std::size_t m_entityClipboardEntityCount{0};
    std::function<bool(project::journal::DeltaRecord)> m_projectDeltaSink;

    QTabWidget*        m_viewportModeTabs{nullptr};
    IrrViewportWidget* m_viewport{nullptr};
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    Viewport2DWidget*  m_viewport2D{nullptr};
#endif
    CreateObjectsDock* m_createObjectsWidget{nullptr};
    AssetWorkbenchWindow* m_assetWorkbenchWindow{nullptr};
    QString m_selectedAssetPath;
    OutlinerDock*      m_outlinerWidget{nullptr};
    InspectorDock*     m_inspectorWidget{nullptr};
    ConsoleDock*       m_consoleWidget{nullptr};
    GraphEditorWidget* m_graphEditorWidget{nullptr};
    AssetBrowserDock*  m_assetBrowserWidget{nullptr};
    EventDock* m_eventWidget{nullptr};
    QDockWidget* m_eventDock{nullptr};
    TerrainEnvDock*    m_terrainEnvWidget{nullptr};
    TrackViewDock*     m_trackViewWidget{nullptr};
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    Scene2DDock*           m_scene2DWidget{nullptr};
#endif
    ScriptEditorDock*      m_scriptEditorWidget{nullptr};
    UnityToolsDock*        m_unityToolsWidget{nullptr};
    PhysicsInspectorPanel* m_physicsInspectorWidget{nullptr};
    Rev6ToolsDock* m_rev6ToolsWidget{nullptr};
    WorldToolsDock* m_worldToolsWidget{nullptr};
    DiagnosticsDock* m_diagnosticsWidget{nullptr};
    PrefabEditorDock* m_prefabEditorWidget{nullptr};
    SandboxFeatureCatalogDock* m_sandboxFeaturesWidget{nullptr};
    AuthoringSuiteDock* m_authoringSuiteWidget{nullptr};

    QDockWidget* m_createObjectsDock{nullptr};
    QDockWidget* m_outlinerDock{nullptr};
    QDockWidget* m_rollupInspectorDock{nullptr};
    QDockWidget* m_physicsInspectorDock{nullptr};
    QDockWidget* m_terrainEnvDock{nullptr};
    QDockWidget* m_consoleDock{nullptr};
    QDockWidget* m_flowGraphDock{nullptr};
    QDockWidget* m_assetBrowserDock{nullptr};
    QDockWidget* m_trackViewDock{nullptr};
#if IRCRY_EDITOR_ENABLE_2D_SCENE_EDITOR
    QDockWidget* m_scene2DDock{nullptr};
#endif
    QDockWidget* m_scriptEditorDock{nullptr};
    QDockWidget* m_unityToolsDock{nullptr};
    QDockWidget* m_rev6ToolsDock{nullptr};
    QDockWidget* m_worldToolsDock{nullptr};
    QDockWidget* m_diagnosticsDock{nullptr};
    QDockWidget* m_prefabEditorDock{nullptr};
    QDockWidget* m_sandboxFeaturesDock{nullptr};
    QDockWidget* m_authoringSuiteDock{nullptr};

    QToolBar* m_mainToolBar{nullptr};
    QToolBar* m_quickAccessToolBar{nullptr};
    QToolBar* m_macroToolBar{nullptr};
    QHash<QString, QAction*> m_toolActions;
    PluginManagerWindow* m_pluginManagerWindow{nullptr};

    QLabel* m_statusModeLabel{nullptr};
    QLabel* m_statusCameraLabel{nullptr};
    QLabel* m_statusFpsLabel{nullptr};

    QAction* m_gridAction{nullptr};
    QAction* m_physicsDebugDrawAction{nullptr};
    QAction* m_demoSpinAction{nullptr};
    QAction* m_multiViewAction{nullptr};
    QAction* m_gridSnapAction{nullptr};
    QAction* m_angleSnapAction{nullptr};
    QAction* m_playSimulateAction{nullptr};
    QAction* m_gizmoSelectAction{nullptr};
    QAction* m_gizmoMoveAction{nullptr};
    QAction* m_gizmoRotateAction{nullptr};
    QAction* m_gizmoScaleAction{nullptr};

    QByteArray m_defaultGeometry;
    QByteArray m_defaultState;
    core::EntityId m_selectedEntity;
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    runtime::Profiler& m_liveProfiler{runtime::Profiler::global()};
    diagnostics::CrashReporter m_crashReporter;
    diagnostics::FrameDebugger m_frameDebugger;
    core::Logger::SinkId m_fileLogSinkId{0};
    std::shared_ptr<std::ofstream> m_editorLogStream;
    std::shared_ptr<std::mutex> m_editorLogMutex;
    std::filesystem::path m_lastCrashAutosavePath;
    std::uint64_t m_diagnosticsFrameId{0};
#endif
#if IRCRY_EDITOR_HAS_WORLD_TOOLS
    worldtools::WorldRebuildQueue m_worldRebuildQueue{4096};
#endif
};

} // namespace irrcry::editor
