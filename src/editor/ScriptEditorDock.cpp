#include "editor/ScriptEditorDock.h"
#include "core/Logger.h"
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
#include "scripting/EClass.h"
#endif

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTextStream>
#include <QVBoxLayout>

namespace irrcry::editor {

ScriptEditorDock::ScriptEditorDock(engine::IrrlichtSceneService* sceneService, QWidget* parent)
    : QWidget(parent)
    , m_sceneService(sceneService) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);

    auto* topBar = new QHBoxLayout();
    m_targetLabel = new QLabel(QStringLiteral("Script Target: (Select a Node2D)"), this);
    m_templateCombo = new QComboBox(this);
    m_templateCombo->addItem(QStringLiteral("GDScript: Platformer Patrol"));
    m_templateCombo->addItem(QStringLiteral("GDScript: Emit Signal + Glow"));
    m_templateCombo->addItem(QStringLiteral("C# Style: Move & Rotate"));

    auto* loadTplBtn = new QPushButton(QStringLiteral("Load Preset"), this);
    auto* applyBtn = new QPushButton(QStringLiteral("Apply Script & @exports"), this);
    auto* stepBtn = new QPushButton(QStringLiteral("Test Step (_process)"), this);

    connect(loadTplBtn, &QPushButton::clicked, this, &ScriptEditorDock::onLoadTemplateClicked);
    connect(applyBtn, &QPushButton::clicked, this, &ScriptEditorDock::onApplyClicked);
    connect(stepBtn, &QPushButton::clicked, this, &ScriptEditorDock::onStepTestClicked);

    topBar->addWidget(m_targetLabel, 1);
    topBar->addWidget(m_templateCombo);
    topBar->addWidget(loadTplBtn);
    topBar->addWidget(applyBtn);
    topBar->addWidget(stepBtn);
    layout->addLayout(topBar);

    m_editor = new QPlainTextEdit(this);
    m_editor->setObjectName(QStringLiteral("script.node2dEditor"));
    QFont mono(QStringLiteral("Cascadia Mono"), 9);
    mono.setStyleHint(QFont::Monospace);
    m_editor->setFont(mono);
    m_editor->setPlaceholderText(QStringLiteral(
        "@export var speed: float = 80.0\n"
        "func _ready():\n"
        "    play_anim(\"Idle\")\n"
        "func _process(dt):\n"
        "    position.x = position.x + speed * dt\n"
    ));
    layout->addWidget(m_editor, 3);

    buildScriptClassTab(layout);
    layout->addStretch(0);
}

void ScriptEditorDock::buildScriptClassTab(QVBoxLayout* rootLayout) {
    if (rootLayout == nullptr) return;
    auto* group = new QGroupBox(QStringLiteral("Script Class (.eclass) — Rev. 11"), this);
    group->setObjectName(QStringLiteral("script.eclass"));
    auto* column = new QVBoxLayout(group);

    auto* row = new QHBoxLayout();
    auto* openButton = new QPushButton(QStringLiteral("Open .eclass..."), group);
    m_validateButton = new QPushButton(QStringLiteral("Validate"), group);
    m_generateLuaButton = new QPushButton(QStringLiteral("Generate Lua"), group);
    m_generateCppButton = new QPushButton(QStringLiteral("Generate C++ (.generated)"), group);
    m_validateButton->setEnabled(false);
    m_generateLuaButton->setEnabled(false);
    m_generateCppButton->setEnabled(false);
    connect(openButton, &QPushButton::clicked, this, &ScriptEditorDock::onOpenEClassClicked);
    connect(m_validateButton, &QPushButton::clicked, this, &ScriptEditorDock::onValidateEClassClicked);
    connect(m_generateLuaButton, &QPushButton::clicked, this, &ScriptEditorDock::onGenerateLuaClicked);
    connect(m_generateCppButton, &QPushButton::clicked, this, &ScriptEditorDock::onGenerateCppClicked);
    row->addWidget(openButton);
    row->addWidget(m_validateButton);
    row->addWidget(m_generateLuaButton);
    row->addWidget(m_generateCppButton);
    row->addStretch(1);
    column->addLayout(row);

    m_classSummary = new QPlainTextEdit(group);
    m_classSummary->setReadOnly(true);
    QFont summaryFont(QStringLiteral("Cascadia Mono"), 9);
    summaryFont.setStyleHint(QFont::Monospace);
    m_classSummary->setFont(summaryFont);
    m_classSummary->setPlaceholderText(QStringLiteral(
        "Open a .eclass graph class to inspect its SerializeFields,\n"
        "CustomFunctions and events, then generate Lua or C++ targets."));
    column->addWidget(m_classSummary, 2);

    m_classStatus = new QLabel(QStringLiteral("No class loaded"), group);
    m_classStatus->setWordWrap(true);
    column->addWidget(m_classStatus);

    rootLayout->addWidget(group, 2);
}

bool ScriptEditorDock::focusTool(const QString& toolId) {
    if (toolId.isEmpty()) return false;
    if (auto* target = findChild<QWidget*>(toolId)) {
        target->setFocusPolicy(Qt::StrongFocus);
        target->setFocus(Qt::OtherFocusReason);
        return true;
    }
    return false;
}

void ScriptEditorDock::setSelectedNode2D(core::Node2DId id) {
    m_selectedId = id;
    if (m_targetLabel == nullptr || m_editor == nullptr) return;
    if (m_sceneService == nullptr || !id.isValid()) {
        m_targetLabel->setText(QStringLiteral("Script Target: (None)"));
        return;
    }
    if (const auto rec = m_sceneService->scene2D().getNode2D(id)) {
        m_targetLabel->setText(QStringLiteral("Script Target: %1 (#%2)")
            .arg(QString::fromStdString(rec->name))
            .arg(rec->id.value));
        m_editor->setPlainText(QString::fromStdString(rec->scriptSource));
    }
}

void ScriptEditorDock::onApplyClicked() {
    if (m_sceneService == nullptr || m_editor == nullptr || !m_selectedId.isValid()) return;
    if (m_sceneService->scene2D().setNode2DScript(m_selectedId, m_editor->toPlainText().toStdString())) {
        core::Logger::instance().info("Applied 2D script & regenerated @export properties.");
        emit scriptApplied(m_selectedId);
    }
}

void ScriptEditorDock::onLoadTemplateClicked() {
    if (m_templateCombo == nullptr || m_editor == nullptr) return;
    const int idx = m_templateCombo->currentIndex();
    if (idx == 0) {
        m_editor->setPlainText(QStringLiteral(
            "@export var patrol_speed: float = 55.0\n"
            "@export var active_clip: String = \"Run\"\n\n"
            "func _ready():\n"
            "    play_anim(\"Idle\")\n"
            "    print(\"Node ready!\")\n\n"
            "func _process(dt):\n"
            "    velocity.x = patrol_speed\n"
            "    move_and_slide()\n"
        ));
    } else if (idx == 1) {
        m_editor->setPlainText(QStringLiteral(
            "@export var signal_name: String = \"OnCollectItem\"\n\n"
            "func _ready():\n"
            "    emit_signal(\"OnArea2DEntered\")\n"
            "    print(\"Emitted 2D signal!\")\n\n"
            "func _process(dt):\n"
            "    rotation = rotation + 45.0 * dt\n"
        ));
    } else {
        m_editor->setPlainText(QStringLiteral(
            "@export var spin_deg_per_sec: float = 60.0\n\n"
            "func _process(dt):\n"
            "    rotation = rotation + spin_deg_per_sec * Time.deltaTime\n"
        ));
    }
}

void ScriptEditorDock::onStepTestClicked() {
    if (m_sceneService == nullptr || !m_selectedId.isValid()) return;
    onApplyClicked();
    m_sceneService->scene2D().step2DSimulation(0.05f);
    emit scriptApplied(m_selectedId);
}

void ScriptEditorDock::openLuaFile(const QString& path) {
    if (path.isEmpty() || m_editor == nullptr) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (m_classStatus != nullptr) {
            m_classStatus->setText(QStringLiteral("Cannot open %1").arg(path));
        }
        return;
    }
    m_editor->setPlainText(QString::fromUtf8(file.readAll()));
    if (m_targetLabel != nullptr) {
        m_targetLabel->setText(QStringLiteral("Script: %1").arg(QFileInfo(path).fileName()));
    }
}

void ScriptEditorDock::openScriptClass(const QString& path) {
    if (path.isEmpty()) return;
    m_classPath = path;
    if (m_validateButton != nullptr) m_validateButton->setEnabled(true);
    if (m_generateLuaButton != nullptr) m_generateLuaButton->setEnabled(true);
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
    if (m_generateCppButton != nullptr) m_generateCppButton->setEnabled(true);
#endif
    refreshEClassSummary();
}

void ScriptEditorDock::onOpenEClassClicked() {
    QPointer<ScriptEditorDock> self(this);
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open Script Class"),
                                                      {}, QStringLiteral("IrrCry Graph Class (*.eclass)"));
    if (!self || path.isEmpty()) return;
    self->openScriptClass(path);
}

void ScriptEditorDock::refreshEClassSummary() {
    if (m_classSummary == nullptr || m_classStatus == nullptr) return;
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
    if (m_classPath.isEmpty()) return;
    QFile file(m_classPath);
    if (!file.open(QIODevice::ReadOnly)) {
        m_classStatus->setText(QStringLiteral("Cannot open %1").arg(m_classPath));
        return;
    }
    scripting::ScriptClassDefinition definition;
    std::string error;
    if (!scripting::parseEClass(file.readAll().toStdString(), definition, &error)) {
        m_classStatus->setText(QStringLiteral("Invalid: %1").arg(QString::fromStdString(error)));
        m_classSummary->setPlainText({});
        return;
    }
    QString summary;
    QTextStream out(&summary);
    out << "class " << QString::fromStdString(definition.name)
        << " : " << scripting::toString(definition.base)
        << " (backend " << scripting::toString(definition.backend) << ")\n";
    out << "guid " << QString::fromStdString(definition.classGuid.toString()) << "\n\n";
    out << "SerializeField:\n";
    for (const auto& field : definition.serializeFields)
        out << "  " << QString::fromStdString(field.name)
            << " : " << scripting::toString(field.type) << "\n";
    if (!definition.customFunctions.empty()) {
        out << "\nCustomFunctions:\n";
        for (const auto& function : definition.customFunctions) {
            out << "  " << QString::fromStdString(function.name) << "(";
            for (std::size_t i = 0; i < function.parameterTypes.size(); ++i)
                out << (i == 0 ? "" : ", ") << scripting::toString(function.parameterTypes[i]);
            out << ")\n";
        }
    }
    if (!definition.events.empty()) {
        out << "\nEvents (inspector):\n";
        for (const auto& event : definition.events)
            out << "  " << QString::fromStdString(event.name) << "\n";
    }
    m_classSummary->setPlainText(summary);
    m_classStatus->setText(QStringLiteral("Loaded %1").arg(m_classPath));
#else
    m_classStatus->setText(QStringLiteral("Level/scripting pipeline is disabled in this build"));
#endif
}

void ScriptEditorDock::onValidateEClassClicked() {
    refreshEClassSummary();
}

void ScriptEditorDock::onGenerateLuaClicked() {
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
    if (m_classPath.isEmpty() || m_classStatus == nullptr) return;
    scripting::ScriptClassDefinition definition;
    std::string error;
    QFile file(m_classPath);
    if (!file.open(QIODevice::ReadOnly) ||
        !scripting::parseEClass(file.readAll().toStdString(), definition, &error)) {
        m_classStatus->setText(QStringLiteral("Cannot load class: %1").arg(QString::fromStdString(error)));
        return;
    }
    std::string lua;
    if (!scripting::generateLuaClass(definition, lua, &error)) {
        m_classStatus->setText(QStringLiteral("Codegen failed: %1").arg(QString::fromStdString(error)));
        return;
    }
    QPointer<ScriptEditorDock> self(this);
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Generate Lua class"),
        QStringLiteral("%1.lua").arg(QString::fromStdString(definition.name)),
        QStringLiteral("Lua class (*.lua)"));
    if (!self || path.isEmpty() || self->m_classStatus == nullptr) return;
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        self->m_classStatus->setText(QStringLiteral("Cannot write %1").arg(path));
        return;
    }
    out.write(lua.data(), static_cast<qint64>(lua.size()));
    self->m_classStatus->setText(QStringLiteral("Generated %1").arg(path));
#endif
}

void ScriptEditorDock::onGenerateCppClicked() {
#if defined(IRRCRY_HAVE_LEVEL_FORMAT) && IRRCRY_HAVE_LEVEL_FORMAT
    if (m_classPath.isEmpty() || m_classStatus == nullptr) return;
    scripting::ScriptClassDefinition definition;
    std::string error;
    QFile file(m_classPath);
    if (!file.open(QIODevice::ReadOnly) ||
        !scripting::parseEClass(file.readAll().toStdString(), definition, &error)) {
        m_classStatus->setText(QStringLiteral("Cannot load class: %1").arg(QString::fromStdString(error)));
        return;
    }
    scripting::CppClassCodegen codegen;
    if (!scripting::generateCppClass(definition, codegen, &error)) {
        m_classStatus->setText(QStringLiteral("Codegen failed: %1").arg(QString::fromStdString(error)));
        return;
    }
    QPointer<ScriptEditorDock> self(this);
    const QString base = QFileDialog::getExistingDirectory(this, QStringLiteral("Generate C++ class into folder"));
    if (!self || base.isEmpty() || self->m_classStatus == nullptr) return;
    const auto className = QString::fromStdString(codegen.className);
    const QDir dir(base);
    const auto write = [&](const QString& name, const std::string& text) {
        QFile out(dir.filePath(name));
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        out.write(text.data(), static_cast<qint64>(text.size()));
        return true;
    };
    if (!write(className + QStringLiteral(".generated.h"), codegen.header) ||
        !write(className + QStringLiteral(".generated.cpp"), codegen.source)) {
        self->m_classStatus->setText(QStringLiteral("Cannot write the generated files into %1").arg(base));
        return;
    }
    self->m_classStatus->setText(QStringLiteral("Generated %1.generated.h/.cpp").arg(className));
#endif
}

} // namespace irrcry::editor
