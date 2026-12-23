#pragma once

#include <QString>
#include <QIcon>

class QAbstractButton;
class QAction;

namespace irrcry::editor::icons {

// Loads the supplied IrrCry Editor Icon/UI concept set plus project-authored
// semantic icons. Legacy IDs resolve through aliases to the canonical assets.
// UI labels remain available as tooltips/accessibility names where icons replace text.
void initialize();
QIcon get(const QString& name);
void applyIconOnly(QAbstractButton* button, const QString& name,
                   const QString& accessibleLabel, int iconSize = 32);
void applyButtonIcon(QAbstractButton* button, const QString& name,
                     const QString& accessibleLabel, int iconSize = 18);
void apply(QAction* action, const QString& name,
           const QString& accessibleLabel);
QString assetTypeIcon(const QString& assetType);

} // namespace irrcry::editor::icons
