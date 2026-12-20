#include "editor/CreateObjectsDock.h"
#include "editor/EditorIconCatalog.h"
#include "engine/IrrlichtSceneService.h"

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
        const char* label;
        const char* icon;
        engine::EntityKind kind;
        const char* category;
    };
    const Entry entries[] = {
        {"Empty Entity", "ecs_entity", engine::EntityKind::Empty, "Entities"},
        {"Cube", "irrlicht_3d_cube", engine::EntityKind::Cube, "Entities"},
        {"Sphere", "meshlet", engine::EntityKind::Sphere, "Entities"},
        {"Cylinder", "meshlet", engine::EntityKind::Cylinder, "Entities"},
        {"Plane", "viewport_2d3d", engine::EntityKind::Plane, "Entities"},
        {"Mesh Asset", "prefab_override", engine::EntityKind::MeshAsset, "Entities"},
        {"Point Light", "shader_node", engine::EntityKind::PointLight, "Lighting"},
        {"Water Volume", "terrain_sculpt", engine::EntityKind::WaterVolume, "Volumes"},
        {"Particle Emitter", "animated_sprite", engine::EntityKind::ParticleEmitter, "Effects"},
        {"Decal", "decal", engine::EntityKind::Decal, "Effects"}
    };

    struct Category { const char* label; const char* icon; };
    const Category categories[] = {
        {"Entities", "ecs_entity"}, {"Lighting", "shader_node"},
        {"Volumes", "terrain_sculpt"}, {"Effects", "animated_sprite"}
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
            icons::applyIconOnly(button, QString::fromLatin1(entry.icon), label, 38);
            button->setObjectName(QStringLiteral("CreateObjectIconButton"));
            button->setProperty("filterText", label.toLower());
            button->setToolButtonStyle(Qt::ToolButtonIconOnly);
            button->setAutoRaise(false);
            button->setFixedSize(58, 58);
            button->setFocusPolicy(Qt::StrongFocus);
            const int kind = static_cast<int>(entry.kind);
            connect(button, &QToolButton::clicked, this, [this, kind]() {
                emit createEntityRequested(kind);
            });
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
