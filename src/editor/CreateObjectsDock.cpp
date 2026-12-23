#include "editor/CreateObjectsDock.h"
#include "editor/EditorIconCatalog.h"
#include "engine/IrrlichtSceneService.h"

#include <QAction>
#include <QGridLayout>
#include <QLineEdit>
#include <QToolBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>
#include <QVector>
#include <QSize>

namespace irrcry::editor {

CreateObjectsDock::CreateObjectsDock(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(5, 5, 5, 5);
    root->setSpacing(5);

    search_ = new QLineEdit(this);
    search_->setPlaceholderText(QStringLiteral("Search creation tools…"));
    root->addWidget(search_);

    toolbox_ = new QToolBox(this);
    toolbox_->setObjectName(QStringLiteral("CreateObjectCategories"));
    root->addWidget(toolbox_, 1);

    struct Entry {
        const char* id;
        const char* label;
        const char* icon;
        engine::EntityKind kind;
        const char* category;
    };
    const Entry entries[] = {
        {"empty_entity", "Empty Entity", "object_reference", engine::EntityKind::Empty, "Entities"},
        {"cube", "Cube", "primitive_cube", engine::EntityKind::Cube, "Entities"},
        {"sphere", "Sphere", "material_preview", engine::EntityKind::Sphere, "Entities"},
        {"cylinder", "Cylinder", "primitive_cube", engine::EntityKind::Cylinder, "Entities"},
        {"plane", "Plane", "wireframe_mesh", engine::EntityKind::Plane, "Entities"},
        {"mesh_asset", "Mesh Asset", "mesh_cube", engine::EntityKind::MeshAsset, "Entities"},
        {"point_light", "Point Light", "point_light", engine::EntityKind::PointLight, "Lighting"},
        {"water_volume", "Water Volume", "collision_volume", engine::EntityKind::WaterVolume, "Volumes"},
        {"particle_emitter", "Particle Emitter", "particle_emitter", engine::EntityKind::ParticleEmitter, "Effects"},
        {"decal", "Decal", "decal_stamp", engine::EntityKind::Decal, "Effects"}
    };

    struct Category { const char* label; const char* icon; };
    const Category categories[] = {
        {"Entities", "primitive_cube"}, {"Lighting", "point_light"},
        {"Volumes", "collision_volume"}, {"Effects", "particle_emitter"}
    };

    for (const auto& category : categories) {
        const QString categoryName = QString::fromLatin1(category.label);
        auto* page = new QWidget(toolbox_);
        auto* grid = new QGridLayout(page);
        grid->setContentsMargins(4, 6, 4, 6);
        grid->setSpacing(5);
        int row = 0;
        int column = 0;
        for (const auto& entry : entries) {
            if (categoryName != QString::fromLatin1(entry.category)) continue;
            const QString label = QString::fromLatin1(entry.label);
            auto* button = new QToolButton(page);
            auto* action = new QAction(icons::get(QString::fromLatin1(entry.icon)), label, this);
            action->setObjectName(QStringLiteral("tool.create.%1").arg(QString::fromLatin1(entry.id)));
            action->setData(static_cast<int>(entry.kind));
            action->setToolTip(QStringLiteral("Create %1").arg(label));
            const int kind = static_cast<int>(entry.kind);
            connect(action, &QAction::triggered, this, [this, kind]() {
                emit createEntityRequested(kind);
            });
            addAction(action);
            button->setDefaultAction(action);
            button->setObjectName(QStringLiteral("CreateObjectButton_%1").arg(QString::fromLatin1(entry.id)));
            button->setProperty("filterText", label.toLower());
            button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            button->setIconSize(QSize(30, 30));
            button->setAutoRaise(false);
            button->setFixedSize(72, 66);
            button->setToolTip(QStringLiteral("Create %1 in the active layer").arg(label));
            button->setAccessibleName(label);
            button->setFocusPolicy(Qt::StrongFocus);
            grid->addWidget(button, row, column, Qt::AlignCenter);
            if (++column == 3) { column = 0; ++row; }
        }
        grid->setColumnStretch(3, 1);
        grid->setRowStretch(row + 1, 1);
        toolbox_->addItem(page, icons::get(QString::fromLatin1(category.icon)), categoryName);
    }

    connect(search_, &QLineEdit::textChanged, this, [this](const QString& text) {
        const QString needle = text.trimmed().toLower();
        for (int i = 0; i < toolbox_->count(); ++i) {
            QWidget* page = toolbox_->widget(i);
            const auto buttons = page->findChildren<QToolButton*>();
            bool anyVisible = false;
            for (auto* button : buttons) {
                const bool visible = needle.isEmpty() ||
                    button->property("filterText").toString().contains(needle);
                button->setVisible(visible);
                anyVisible = anyVisible || visible;
            }
            toolbox_->setItemEnabled(i, anyVisible || needle.isEmpty());
        }
    });
}

} // namespace irrcry::editor
