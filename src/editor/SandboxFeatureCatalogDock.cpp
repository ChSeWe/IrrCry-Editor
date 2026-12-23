#include "editor/SandboxFeatureCatalogDock.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QSet>

#include <algorithm>

namespace irrcry::editor {
namespace {
constexpr auto kCatalogResource = ":/irrcry/editor/cryengine_sandbox_features.json";
constexpr auto kRoleFeatureId = Qt::UserRole + 1;
constexpr auto kRoleSearchText = Qt::UserRole + 2;
constexpr auto kRoleTargetAction = Qt::UserRole + 3;

QString statusLabel(const QString& status) {
    if (status == QStringLiteral("implemented")) return QStringLiteral("Implemented");
    if (status == QStringLiteral("partial")) return QStringLiteral("Partial");
    if (status == QStringLiteral("adapter_required")) return QStringLiteral("Adapter required");
    if (status == QStringLiteral("legacy_partial")) return QStringLiteral("Legacy / partial");
    return QStringLiteral("Not implemented");
}

QString statusMeaning(const QString& status) {
    if (status == QStringLiteral("implemented"))
        return QStringLiteral("A concrete implementation exists in this source snapshot. It still requires the corresponding build/runtime verification for the target platform.");
    if (status == QStringLiteral("partial"))
        return QStringLiteral("A related module or base workflow exists, but one or more details from the source plan are still missing.");
    if (status == QStringLiteral("adapter_required"))
        return QStringLiteral("This function depends on an external middleware or proprietary SDK. The baseline must provide an adapter contract and must not pretend the provider is available when it is not installed.");
    if (status == QStringLiteral("legacy_partial"))
        return QStringLiteral("The legacy function is inventoried for compatibility, but a complete legacy authoring/import workflow is not present yet.");
    return QStringLiteral("No complete implementation was found in the inspected source snapshot. This entry is intentionally visible so the requirement is not silently omitted.");
}
} // namespace

SandboxFeatureCatalogDock::SandboxFeatureCatalogDock(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->setSpacing(6);

    auto* top = new QHBoxLayout();
    search_ = new QLineEdit(this);
    search_->setObjectName(QStringLiteral("sandboxFeatureSearch"));
    search_->setPlaceholderText(QStringLiteral("Search all Sandbox functions…"));
    search_->setClearButtonEnabled(true);
    summary_ = new QLabel(QStringLiteral("Loading CRYENGINE function catalog…"), this);
    top->addWidget(search_, 1);
    top->addWidget(summary_);
    root->addLayout(top);

    tree_ = new QTreeWidget(this);
    tree_->setObjectName(QStringLiteral("sandboxFeatureTree"));
    tree_->setColumnCount(2);
    tree_->setHeaderLabels({QStringLiteral("Function / Tool"), QStringLiteral("Coverage")});
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree_->setAlternatingRowColors(true);
    tree_->setUniformRowHeights(true);
    root->addWidget(tree_, 3);

    details_ = new QPlainTextEdit(this);
    details_->setObjectName(QStringLiteral("sandboxFeatureDetails"));
    details_->setReadOnly(true);
    details_->setMaximumBlockCount(100);
    details_->setMinimumHeight(130);
    root->addWidget(details_, 1);

    auto* bottom = new QHBoxLayout();
    openButton_ = new QPushButton(QStringLiteral("Open associated editor"), this);
    openButton_->setObjectName(QStringLiteral("sandboxFeatureOpenTarget"));
    openButton_->setEnabled(false);
    bottom->addStretch(1);
    bottom->addWidget(openButton_);
    root->addLayout(bottom);

    connect(search_, &QLineEdit::textChanged, this, &SandboxFeatureCatalogDock::applyFilter);
    connect(tree_, &QTreeWidget::currentItemChanged, this, &SandboxFeatureCatalogDock::updateDetails);
    connect(openButton_, &QPushButton::clicked, this, &SandboxFeatureCatalogDock::openTarget);

    catalogValid_ = loadCatalog();
    if (!catalogValid_) {
        summary_->setText(QStringLiteral("Catalog error"));
        details_->setPlainText(catalogError_);
        return;
    }

    int implemented = 0;
    int partial = 0;
    int missing = 0;
    int adapters = 0;
    int legacy = 0;
    for (const auto& feature : features_) {
        if (feature.status == QStringLiteral("implemented")) ++implemented;
        else if (feature.status == QStringLiteral("partial")) ++partial;
        else if (feature.status == QStringLiteral("adapter_required")) ++adapters;
        else if (feature.status == QStringLiteral("legacy_partial")) ++legacy;
        else ++missing;
    }
    summary_->setText(QStringLiteral("%1 functions | %2 implemented | %3 partial | %4 missing | %5 adapters | %6 legacy")
        .arg(features_.size()).arg(implemented).arg(partial).arg(missing).arg(adapters).arg(legacy));
    tree_->expandToDepth(0);
}

bool SandboxFeatureCatalogDock::loadCatalog() {
    QFile file(QString::fromLatin1(kCatalogResource));
    if (!file.open(QIODevice::ReadOnly)) {
        catalogError_ = QStringLiteral("Cannot open embedded Sandbox feature catalog: %1").arg(file.errorString());
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        catalogError_ = QStringLiteral("Invalid Sandbox feature catalog JSON: %1").arg(parseError.errorString());
        return false;
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schemaVersion")).toInt() != 1 ||
        !root.value(QStringLiteral("groups")).isArray()) {
        catalogError_ = QStringLiteral("Unsupported Sandbox feature catalog schema.");
        return false;
    }

    QSet<QString> seen;
    const QJsonArray groups = root.value(QStringLiteral("groups")).toArray();
    for (const QJsonValue& groupValue : groups) {
        if (!groupValue.isObject()) continue;
        const QJsonObject group = groupValue.toObject();
        const QString groupId = group.value(QStringLiteral("id")).toString();
        const QString groupTitle = group.value(QStringLiteral("title")).toString();
        const QJsonArray entries = group.value(QStringLiteral("features")).toArray();
        auto* groupItem = new QTreeWidgetItem(tree_);
        groupItem->setText(0, groupTitle);
        groupItem->setText(1, QStringLiteral("%1 functions").arg(entries.size()));
        groupItem->setFlags(groupItem->flags() & ~Qt::ItemIsSelectable);
        groupItem->setData(0, kRoleSearchText, groupTitle.toLower());
        for (const QJsonValue& featureValue : entries) {
            if (!featureValue.isObject()) continue;
            const QJsonObject object = featureValue.toObject();
            SandboxFeatureInfo feature;
            feature.id = object.value(QStringLiteral("id")).toString();
            feature.label = object.value(QStringLiteral("label")).toString();
            feature.status = object.value(QStringLiteral("status")).toString();
            feature.targetAction = object.value(QStringLiteral("targetAction")).toString();
            feature.details = object.value(QStringLiteral("details")).toString();
            feature.groupId = groupId;
            feature.groupTitle = groupTitle;
            feature.buildGate = group.value(QStringLiteral("buildGate")).toString();
            feature.plannedCMakeOption = group.value(QStringLiteral("plannedCMakeOption")).toString();
            feature.hardwareProfile = group.value(QStringLiteral("hardwareProfile")).toString();
            if (feature.id.isEmpty() || feature.label.isEmpty() || seen.contains(feature.id)) {
                catalogError_ = QStringLiteral("Catalog contains an empty or duplicate feature ID: %1").arg(feature.id);
                return false;
            }
            seen.insert(feature.id);
            features_.push_back(feature);

            auto* item = new QTreeWidgetItem(groupItem);
            item->setText(0, feature.label);
            item->setText(1, statusLabel(feature.status));
            item->setData(0, kRoleFeatureId, feature.id);
            item->setData(0, kRoleSearchText,
                (feature.label + QLatin1Char(' ') + feature.details + QLatin1Char(' ') + groupTitle + QLatin1Char(' ') + feature.id).toLower());
            item->setData(0, kRoleTargetAction, feature.targetAction);
            item->setToolTip(0, feature.details);
            item->setToolTip(1, statusMeaning(feature.status));
        }
    }
    if (features_.isEmpty()) {
        catalogError_ = QStringLiteral("Sandbox feature catalog is empty.");
        return false;
    }
    return true;
}

bool SandboxFeatureCatalogDock::focusFeature(const QString& featureId) {
    if (featureId.isEmpty() || tree_ == nullptr) return false;
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
        auto* group = tree_->topLevelItem(i);
        for (int j = 0; j < group->childCount(); ++j) {
            auto* item = group->child(j);
            if (item->data(0, kRoleFeatureId).toString() == featureId) {
                tree_->setCurrentItem(item);
                tree_->scrollToItem(item);
                return true;
            }
        }
    }
    return false;
}

QString SandboxFeatureCatalogDock::currentFeatureId() const {
    if (tree_ == nullptr || tree_->currentItem() == nullptr) return {};
    return tree_->currentItem()->data(0, kRoleFeatureId).toString();
}

void SandboxFeatureCatalogDock::updateDetails(QTreeWidgetItem* current, QTreeWidgetItem*) {
    selectedTargetAction_.clear();
    if (current == nullptr || !current->data(0, kRoleFeatureId).isValid()) {
        details_->clear();
        updateOpenButton();
        return;
    }
    const QString id = current->data(0, kRoleFeatureId).toString();
    const auto it = std::find_if(features_.cbegin(), features_.cend(), [&id](const SandboxFeatureInfo& f) { return f.id == id; });
    if (it == features_.cend()) return;
    selectedTargetAction_ = it->targetAction;
    details_->setPlainText(QStringLiteral("%1\n\nCategory: %2\nFeature ID: %3\nCoverage: %4\nCurrent build gate: %5\nPlanned module option: %6\nHardware profile: %7\n\nSource-plan requirement:\n%8\n\nAssessment:\n%9")
        .arg(it->label, it->groupTitle, it->id, statusLabel(it->status),
             it->buildGate.isEmpty() ? QStringLiteral("n/a") : it->buildGate,
             it->plannedCMakeOption.isEmpty() ? QStringLiteral("n/a") : it->plannedCMakeOption,
             it->hardwareProfile, it->details, statusMeaning(it->status)));
    emit featureSelected(id);
    updateOpenButton();
}

void SandboxFeatureCatalogDock::applyFilter(const QString& text) {
    const QString needle = text.trimmed().toLower();
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
        auto* group = tree_->topLevelItem(i);
        bool any = false;
        for (int j = 0; j < group->childCount(); ++j) {
            auto* item = group->child(j);
            const bool show = needle.isEmpty() || item->data(0, kRoleSearchText).toString().contains(needle);
            item->setHidden(!show);
            any = any || show;
        }
        const bool groupMatch = needle.isEmpty() || group->data(0, kRoleSearchText).toString().contains(needle);
        group->setHidden(!groupMatch && !any);
        if (any && !needle.isEmpty()) group->setExpanded(true);
    }
}

void SandboxFeatureCatalogDock::updateOpenButton() {
    openButton_->setEnabled(!selectedTargetAction_.isEmpty());
    openButton_->setToolTip(selectedTargetAction_.isEmpty()
        ? QStringLiteral("No direct editor implementation is linked to this feature yet.")
        : QStringLiteral("Open the linked editor tool: %1").arg(selectedTargetAction_));
}

void SandboxFeatureCatalogDock::openTarget() {
    if (!selectedTargetAction_.isEmpty()) emit openTargetRequested(selectedTargetAction_);
}

} // namespace irrcry::editor
