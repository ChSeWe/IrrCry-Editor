#include "editor/EditorIconCatalog.h"

#include <QAbstractButton>
#include <QAction>
#include <QFile>
#include <QHash>
#include <QSize>
#include <QResource>

static void initializeIrrCryEditorIconResources() {
    Q_INIT_RESOURCE(irrcry_editor_icons);
}

namespace irrcry::editor::icons {
namespace {
const QHash<QString, QString>& aliases() {
    static const QHash<QString, QString> values{
        // Previous project icon IDs remain source-compatible, but resolve to the
        // supplied production icon set or a newly authored matching glyph.
        {QStringLiteral("animated_sprite"), QStringLiteral("play")},
        {QStringLiteral("box2d_box"), QStringLiteral("collision_volume")},
        {QStringLiteral("cmake_build"), QStringLiteral("build")},
        {QStringLiteral("cpp20"), QStringLiteral("script_code")},
        {QStringLiteral("crash_reporter"), QStringLiteral("profiler_graph")},
        {QStringLiteral("cssp_stride_ring"), QStringLiteral("world_streaming")},
        {QStringLiteral("decal"), QStringLiteral("decal_stamp")},
        {QStringLiteral("delta_journal"), QStringLiteral("undo")},
        {QStringLiteral("ecs_entity"), QStringLiteral("mesh_cube")},
        {QStringLiteral("event_bus"), QStringLiteral("event_trigger")},
        {QStringLiteral("fps_profiler"), QStringLiteral("profiler_graph")},
        {QStringLiteral("frame_debugger"), QStringLiteral("profiler_graph")},
        {QStringLiteral("graph_class"), QStringLiteral("flow_graph")},
        {QStringLiteral("hot_reload"), QStringLiteral("refresh")},
        {QStringLiteral("ik_animation"), QStringLiteral("animation_clip")},
        {QStringLiteral("irrlicht_3d_cube"), QStringLiteral("primitive_cube")},
        {QStringLiteral("job_threads"), QStringLiteral("job_system")},
        {QStringLiteral("jolt_rigidbody"), QStringLiteral("collision_volume")},
        {QStringLiteral("lua"), QStringLiteral("script_code")},
        {QStringLiteral("meshlet"), QStringLiteral("wireframe_mesh")},
        {QStringLiteral("pak_epak"), QStringLiteral("asset_folder")},
        {QStringLiteral("prefab_override"), QStringLiteral("prefab_asset")},
        {QStringLiteral("project_eproj"), QStringLiteral("project_file")},
        {QStringLiteral("quality_tiers"), QStringLiteral("color_controls")},
        {QStringLiteral("shader_eshader"), QStringLiteral("shader_compile")},
        {QStringLiteral("shader_node"), QStringLiteral("material_graph")},
        {QStringLiteral("snap_grid"), QStringLiteral("frame_selection")},
        {QStringLiteral("spline"), QStringLiteral("spline_area")},
        {QStringLiteral("sprite_2d"), QStringLiteral("texture_albedo")},
        {QStringLiteral("sprite_atlas"), QStringLiteral("texture_albedo")},
        {QStringLiteral("terrain_sculpt"), QStringLiteral("terrain")},
        {QStringLiteral("timeline"), QStringLiteral("time_ruler")},
        {QStringLiteral("upscaling"), QStringLiteral("scale_gizmo")},
        {QStringLiteral("viewport_2d3d"), QStringLiteral("camera")}
    };
    return values;
}

QString resolvedName(const QString& name) {
    const QString key = name.trimmed();
    return aliases().value(key, key);
}
} // namespace

void initialize() {
    static const bool initialized = []() {
        initializeIrrCryEditorIconResources();
        return true;
    }();
    Q_UNUSED(initialized);
}

QIcon get(const QString& name) {
    initialize();
    const QString canonical = resolvedName(name);
    const QString path = QStringLiteral(":/irrcry/icons/%1.png").arg(canonical);
    if (QFile::exists(path)) return QIcon(path);
    const QString fallback = QStringLiteral(":/irrcry/icons/project_file.png");
    return QIcon(fallback);
}

void applyIconOnly(QAbstractButton* button, const QString& name,
                   const QString& accessibleLabel, int iconSize) {
    if (button == nullptr) return;
    button->setIcon(get(name));
    button->setIconSize(QSize(iconSize, iconSize));
    button->setText(QString{});
    button->setToolTip(accessibleLabel);
    button->setAccessibleName(accessibleLabel);
    button->setProperty("editorIconName", resolvedName(name));
    button->setProperty("editorIconOnly", true);
}

void applyButtonIcon(QAbstractButton* button, const QString& name,
                     const QString& accessibleLabel, int iconSize) {
    if (button == nullptr) return;
    button->setIcon(get(name));
    button->setIconSize(QSize(iconSize, iconSize));
    if (button->toolTip().isEmpty()) button->setToolTip(accessibleLabel);
    button->setAccessibleName(accessibleLabel);
    button->setProperty("editorIconName", resolvedName(name));
    button->setProperty("editorIconOnly", false);
}

void apply(QAction* action, const QString& name,
           const QString& accessibleLabel) {
    if (action == nullptr) return;
    action->setIcon(get(name));
    action->setToolTip(accessibleLabel);
    action->setStatusTip(accessibleLabel);
    action->setProperty("editorIconName", resolvedName(name));
}

QString assetTypeIcon(const QString& assetType) {
    const QString type = assetType.trimmed().toLower();
    if (type.contains(QStringLiteral("mesh"))) return QStringLiteral("mesh_cube");
    if (type.contains(QStringLiteral("graph class"))) return QStringLiteral("behavior_tree");
    if (type.contains(QStringLiteral("graph"))) return QStringLiteral("flow_graph");
    if (type.contains(QStringLiteral("material"))) return QStringLiteral("material_asset");
    if (type.contains(QStringLiteral("shader"))) return QStringLiteral("shader_compile");
    if (type.contains(QStringLiteral("prefab"))) return QStringLiteral("prefab_asset");
    if (type.contains(QStringLiteral("level")) || type.contains(QStringLiteral("scene"))) return QStringLiteral("level_scene");
    if (type.contains(QStringLiteral("container")) || type.contains(QStringLiteral("pak"))) return QStringLiteral("asset_folder");
    if (type.contains(QStringLiteral("texture")) || type.contains(QStringLiteral("sprite")) || type.contains(QStringLiteral("ui"))) return QStringLiteral("texture_albedo");
    if (type.contains(QStringLiteral("audio"))) return QStringLiteral("audio");
    if (type.contains(QStringLiteral("font"))) return QStringLiteral("script_file");
    if (type.contains(QStringLiteral("input"))) return QStringLiteral("game_variable");
    if (type.contains(QStringLiteral("lua")) || type.contains(QStringLiteral("script"))) return QStringLiteral("script_code");
    if (type.contains(QStringLiteral("animation"))) return QStringLiteral("animation_clip");
    if (type.contains(QStringLiteral("physics")) || type.contains(QStringLiteral("collision"))) return QStringLiteral("collision_volume");
    if (type.contains(QStringLiteral("terrain"))) return QStringLiteral("terrain");
    if (type.contains(QStringLiteral("vegetation")) || type.contains(QStringLiteral("foliage"))) return QStringLiteral("vegetation");
    return QStringLiteral("project_file");
}

} // namespace irrcry::editor::icons
