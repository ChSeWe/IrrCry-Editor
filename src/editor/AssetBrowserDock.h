#pragma once

#include <QWidget>
#include <QString>

#include <memory>
#include <vector>

class QComboBox;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QLabel;

namespace irrcry::assets { class AssetDatabase; }

namespace irrcry::shader::tiers {
class ShaderWarmupService;
struct DriverFingerprint;
}

namespace irrcry::editor {

/**
 * @brief CRYENGINE 5.7.1 Asset Browser with live search, category filtering,
 *        material/shader, scene/prefab activation and internal asset cooking.
 *        Refreshing the asset root also drives the Rev. 10 shader warmup: discovered
 *        .eshader assets are compiled into tier variants and cached against the
 *        active GL driver fingerprint.
 */
class AssetBrowserDock final : public QWidget {
    Q_OBJECT

public:
    explicit AssetBrowserDock(QWidget* parent = nullptr);
    ~AssetBrowserDock() override;

    void setRootPath(const QString& path);
    /** Selects the shader backend used by automatic .eshader warmup. */
    void setShaderTargetId(const QString& targetId);
    void refreshAssets();
    void requestCreateAsset();
    [[nodiscard]] QString rootPath() const { return m_rootPath; }
#if IRRCRY_ENABLE_SHADER_HOT_TIERING
    /** Names the GL driver the viewport initialized; re-warms the cache when it changes. */
    void setDriverFingerprint(const QString& renderer, const QString& version);
#endif

signals:
    void spawnMeshAssetRequested(const QString& filePath, const QString& assetName);
    void openFlowGraphRequested(const QString& filePath);
    void openLevelRequested(const QString& filePath);
    void open2DSceneRequested(const QString& filePath);
    void instantiatePrefabRequested(const QString& filePath);
    void openPrefabAssetRequested(const QString& filePath);
    void openMaterialRequested(const QString& filePath);
    void openShaderRequested(const QString& filePath);
    void openAuthoringDocumentRequested(const QString& filePath);
    // Rev. 11: .eclass opens in the script editor's class panel; .lua in its text editor.
    void openScriptClassRequested(const QString& filePath);
    void openLuaScriptRequested(const QString& filePath);
    // Emitted after an asset-root refresh ran the Rev. 10 shader warmup pass.
    void shaderWarmupCompleted(int compiled, int reused, int failed);
    /** Current asset selection, shared with scene/graph/inspector tools. */
    void assetSelected(const QString& filePath, const QString& assetTag);
    /** Emitted after a new native asset or imported source has been written. */
    void assetCreated(const QString& filePath, const QString& assetTag);

private slots:
    void onBrowseRootClicked();
    void onCreateAssetClicked();
    void onCurrentAssetChanged(QListWidgetItem* current, QListWidgetItem* previous);
    void onFilterChanged();
    void onItemDoubleClicked(QListWidgetItem* item);
    void onRunResourceCompilerClicked();

private:
#if IRRCRY_ENABLE_SHADER_HOT_TIERING
    void runShaderWarmup();
#endif

    QString     m_rootPath;
    QLabel*     m_rootLabel{nullptr};
    QLineEdit*  m_searchEdit{nullptr};
    QComboBox*  m_typeFilter{nullptr};
    QPushButton* m_browseButton{nullptr};
    QPushButton* m_newAssetButton{nullptr};
    QPushButton* m_rcButton{nullptr};
    QListWidget* m_assetList{nullptr};
    std::shared_ptr<bool> m_alive{std::make_shared<bool>(true)};
    std::unique_ptr<assets::AssetDatabase> m_assetDatabase;
#if IRRCRY_ENABLE_SHADER_HOT_TIERING
    QString m_driverRenderer;
    QString m_driverVersion;
    QString m_lastWarmupKey;
    std::vector<QString> m_warmupShaderFiles;
    QString m_shaderTargetId{QStringLiteral("nvidia_kepler_gl33")};
    std::unique_ptr<shader::tiers::ShaderWarmupService> m_warmupService;
#endif
};

} // namespace irrcry::editor
