#pragma once

#include <QWidget>
#include <QString>
#include <QVector>

class QLineEdit;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace irrcry::editor {

struct SandboxFeatureInfo {
    QString id;
    QString label;
    QString status;
    QString targetAction;
    QString details;
    QString groupId;
    QString groupTitle;
    QString buildGate;
    QString plannedCMakeOption;
    QString hardwareProfile;
};

/**
 * Searchable, source-driven inventory of every CRYENGINE Sandbox function in
 * the supplied feature plan. The catalog deliberately distinguishes a real
 * implementation from a partial implementation or an unavailable adapter.
 */
class SandboxFeatureCatalogDock final : public QWidget {
    Q_OBJECT
public:
    explicit SandboxFeatureCatalogDock(QWidget* parent = nullptr);

    [[nodiscard]] const QVector<SandboxFeatureInfo>& features() const noexcept { return features_; }
    [[nodiscard]] bool isCatalogValid() const noexcept { return catalogValid_; }
    [[nodiscard]] QString catalogError() const { return catalogError_; }
    [[nodiscard]] bool focusFeature(const QString& featureId);
    [[nodiscard]] QString currentFeatureId() const;

signals:
    void openTargetRequested(const QString& actionId);
    void featureSelected(const QString& featureId);

private slots:
    void updateDetails(QTreeWidgetItem* current, QTreeWidgetItem* previous);
    void applyFilter(const QString& text);
    void openTarget();

private:
    bool loadCatalog();
    void updateOpenButton();

    QLineEdit* search_{nullptr};
    QLabel* summary_{nullptr};
    QTreeWidget* tree_{nullptr};
    QPlainTextEdit* details_{nullptr};
    QPushButton* openButton_{nullptr};
    QVector<SandboxFeatureInfo> features_;
    bool catalogValid_{false};
    QString catalogError_;
    QString selectedTargetAction_;
};

} // namespace irrcry::editor
