#include "editor/EditorIconCatalog.h"

#include <QAbstractButton>
#include <QAction>
#include <QSize>
#include <QResource>

static void initializeIrrCryEditorIconResources() {
    Q_INIT_RESOURCE(irrcry_editor_icons);
}

namespace irrcry::editor::icons {

void initialize() {
    static const bool initialized = []() {
        initializeIrrCryEditorIconResources();
        return true;
    }();
    Q_UNUSED(initialized);
}

QIcon get(const QString& name) {
    initialize();
    return QIcon(QStringLiteral(":/irrcry/icons/%1.png").arg(name));
}

void applyIconOnly(QAbstractButton* button, const QString& name,
                   const QString& accessibleLabel, int iconSize) {
    if (button == nullptr) return;
    button->setIcon(get(name));
    button->setIconSize(QSize(iconSize, iconSize));
    button->setText(QString{});
    button->setToolTip(accessibleLabel);
    button->setAccessibleName(accessibleLabel);
    button->setProperty("editorIconName", name);
    button->setProperty("editorIconOnly", true);
}

void apply(QAction* action, const QString& name,
           const QString& accessibleLabel) {
    if (action == nullptr) return;
    action->setIcon(get(name));
    action->setToolTip(accessibleLabel);
    action->setStatusTip(accessibleLabel);
    action->setProperty("editorIconName", name);
}

QString assetTypeIcon(const QString& assetType) {
    const QString type = assetType.trimmed().toLower();
    if (type.contains(QStringLiteral("mesh"))) return QStringLiteral("meshlet");
    if (type.contains(QStringLiteral("graph class"))) return QStringLiteral("graph_class");
    if (type.contains(QStringLiteral("graph"))) return QStringLiteral("shader_node");
    if (type.contains(QStringLiteral("material"))) return QStringLiteral("shader_node");
    if (type.contains(QStringLiteral("shader"))) return QStringLiteral("shader_eshader");
    if (type.contains(QStringLiteral("prefab"))) return QStringLiteral("prefab_override");
    if (type.contains(QStringLiteral("level"))) return QStringLiteral("level_elevel");
    if (type.contains(QStringLiteral("container")) || type.contains(QStringLiteral("pak"))) return QStringLiteral("pak_epak");
    if (type.contains(QStringLiteral("texture")) || type.contains(QStringLiteral("sprite")) || type.contains(QStringLiteral("ui"))) return QStringLiteral("sprite_atlas");
    if (type.contains(QStringLiteral("audio"))) return QStringLiteral("event_bus");
    if (type.contains(QStringLiteral("font"))) return QStringLiteral("cpp20");
    if (type.contains(QStringLiteral("input"))) return QStringLiteral("job_threads");
    if (type.contains(QStringLiteral("lua"))) return QStringLiteral("lua");
    if (type.contains(QStringLiteral("animation"))) return QStringLiteral("animated_sprite");
    if (type.contains(QStringLiteral("physics"))) return QStringLiteral("jolt_rigidbody");
    return QStringLiteral("project_eproj");
}

} // namespace irrcry::editor::icons
