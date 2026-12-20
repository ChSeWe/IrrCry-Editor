#pragma once

#include <QString>
#include <QIcon>

class QAbstractButton;
class QAction;

namespace irrcry::editor::icons {

// The glyphs are cropped from the supplied Gemini-generated EVALON icon atlas.
// UI labels remain available as tooltips/accessibility names where icons replace text.
void initialize();
QIcon get(const QString& name);
void applyIconOnly(QAbstractButton* button, const QString& name,
                   const QString& accessibleLabel, int iconSize = 32);
void apply(QAction* action, const QString& name,
           const QString& accessibleLabel);
QString assetTypeIcon(const QString& assetType);

} // namespace irrcry::editor::icons
