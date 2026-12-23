#include "editor/AssetCreationDialog.h"
#include "editor/EditorIconCatalog.h"

#include "assets_format/EAsset.h"
#include "core/Json.h"
#include "graph/GraphModel.h"
#include "graph/GraphSerializer.h"
#include "level/ELevel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QDir>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QUuid>

#include <algorithm>

namespace irrcry::editor {
namespace {
struct AssetTypeOption {
    const char* label;
    const char* id;
    const char* extension;
    const char* category;
    bool import;
};

constexpr AssetTypeOption kTypes[] = {
    {"Flow Graph", "flowgraph", ".xml", "Graph", false},
    {"3D Level", "level", ".elevel", "Level", false},
    {"2D Scene", "scene2d", ".tscn", "Level", false},
    {"Material", "material", ".emat", "Material", false},
    {"Material Instance", "materialinstance", ".ematinst", "Material Instance", false},
    {"Shader", "shader", ".eshader", "Shader", false},
    {"Prefab", "prefab", ".eprefab", "Prefab Asset", false},
    {"Graph Class", "eclass", ".eclass", "Graph Class", false},
    {"Lua Script", "lua", ".lua", "Lua Script", false},
    {"Input Action Map", "inputmap", ".inputmap.json", "Input Map", false},
    {"Runtime UI Layout", "ui", ".uilayout.json", "Runtime UI", false},
    {"Animated Sprite Frames", "spriteframes", ".spriteframes", "Sprite Frames", false},
    {"Import Mesh", "mesh", "", "Mesh", true},
    {"Import Texture", "texture", "", "Texture", true},
    {"Import Audio", "audio", "", "Audio", true},
    {"Import Font", "font", "", "Font", true},
    {"Import Other File", "raw", "", "Raw File", true},
};

QString optionId(const QComboBox* combo) {
    return combo ? combo->currentData().toString() : QString();
}
const AssetTypeOption* findOption(const QString& id) {
    for (const auto& option : kTypes) if (id == QLatin1String(option.id)) return &option;
    return nullptr;
}
QString cleanRelativeFolder(QString folder) {
    folder = QDir::cleanPath(folder.trimmed().replace('\\', '/'));
    if (folder == ".") return {};
    while (folder.startsWith('/')) folder.remove(0, 1);
    if (folder == ".." || folder.startsWith("../") || QFileInfo(folder).isAbsolute()) return {};
    return folder;
}
bool writeTextAtomic(const QString& path, const QString& text, QString& error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        error = file.errorString();
        return false;
    }
    const QByteArray bytes = text.toUtf8();
    if (file.write(bytes) != bytes.size()) {
        error = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}
QString uniqueGuid() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
}
QString scriptIdentifier(QString value) {
    for (qsizetype i = 0; i < value.size(); ++i) {
        const ushort ch = value.at(i).unicode();
        const bool asciiLetter = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
        const bool asciiDigit = ch >= '0' && ch <= '9';
        if (!(asciiLetter || asciiDigit || ch == '_')) value[i] = QLatin1Char('_');
    }
    if (value.isEmpty()) value = QStringLiteral("NewScript");
    if (value.front().isDigit()) value.prepend(QLatin1Char('_'));
    if (value.size() > 64) value.truncate(64);
    return value;
}
QString jsonQuoted(const QString& value) {
    std::string quoted;
    core::json::quote(quoted, value.toUtf8().toStdString());
    return QString::fromStdString(quoted);
}
QString importProfile(const QString& kind, const QString& sourceName,
                      const QDoubleSpinBox* meshScale, const QCheckBox* meshNormals,
                      const QCheckBox* meshWeld, const QComboBox* textureColorSpace,
                      const QCheckBox* textureMipmaps, const QComboBox* textureCompression,
                      const QDoubleSpinBox* audioQuality, const QCheckBox* audioMono,
                      const QSpinBox* fontSdfSize, const QCheckBox* fontUseSdf) {
    QString settings;
    if (kind == "mesh") {
        settings = QStringLiteral("\n    \"scale\": %1,\n    \"generateNormals\": %2,\n    \"weldVertices\": %3")
            .arg(meshScale ? meshScale->value() : 1.0, 0, 'f', 4)
            .arg(meshNormals && meshNormals->isChecked() ? "true" : "false")
            .arg(meshWeld && meshWeld->isChecked() ? "true" : "false");
    } else if (kind == "texture") {
        settings = QStringLiteral("\n    \"colorSpace\": \"%1\",\n    \"generateMipmaps\": %2,\n    \"compression\": \"%3\"")
            .arg(textureColorSpace ? textureColorSpace->currentData().toString() : "srgb")
            .arg(textureMipmaps && textureMipmaps->isChecked() ? "true" : "false")
            .arg(textureCompression ? textureCompression->currentData().toString() : "balanced");
    } else if (kind == "audio") {
        settings = QStringLiteral("\n    \"quality\": %1,\n    \"forceMono\": %2")
            .arg(audioQuality ? audioQuality->value() : 0.8, 0, 'f', 2)
            .arg(audioMono && audioMono->isChecked() ? "true" : "false");
    } else if (kind == "font") {
        settings = QStringLiteral("\n    \"sdf\": %1,\n    \"sdfSize\": %2")
            .arg(fontUseSdf && fontUseSdf->isChecked() ? "true" : "false")
            .arg(fontSdfSize ? fontSdfSize->value() : 48);
    } else {
        settings = QStringLiteral("\n    \"copyOnly\": true");
    }
    std::string quotedSource;
    core::json::quote(quotedSource, sourceName.toUtf8().toStdString());
    return QStringLiteral(
        "{\n  \"format\": \"irrcry.import\", \"version\": 1,\n"
        "  \"assetType\": \"%1\", \"source\": %2,\n"
        "  \"settings\": {%3\n  }\n}\n")
        .arg(kind, QString::fromStdString(quotedSource), settings);
}
} // namespace

AssetCreationDialog::AssetCreationDialog(QString assetRoot, QWidget* parent)
    : QDialog(parent), assetRoot_(QDir::cleanPath(std::move(assetRoot))) {
    setWindowTitle(QStringLiteral("Create / Import Asset"));
    setWindowIcon(icons::get(QStringLiteral("pak_epak")));
    setMinimumWidth(560);

    auto* root = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    typeCombo_ = new QComboBox(this);
    for (const auto& option : kTypes) {
        const QString label = QString::fromUtf8(option.label);
        typeCombo_->addItem(icons::get(icons::assetTypeIcon(label)), label, QString::fromUtf8(option.id));
    }
    nameEdit_ = new QLineEdit(QStringLiteral("NewAsset"), this);
    folderEdit_ = new QLineEdit(QStringLiteral("Assets"), this);
    auto* folderRow = new QWidget(this);
    auto* folderLayout = new QHBoxLayout(folderRow);
    folderLayout->setContentsMargins(0, 0, 0, 0);
    auto* folderBrowse = new QPushButton(folderRow);
    icons::applyIconOnly(folderBrowse, QStringLiteral("project_eproj"), QStringLiteral("Browse project folder"), 20);
    folderBrowse->setFixedSize(34, 30);
    folderLayout->addWidget(folderEdit_, 1);
    folderLayout->addWidget(folderBrowse);
    sourceEdit_ = new QLineEdit(this);
    sourceEdit_->setReadOnly(true);
    auto* sourceRow = new QWidget(this);
    auto* sourceLayout = new QHBoxLayout(sourceRow);
    sourceLayout->setContentsMargins(0, 0, 0, 0);
    auto* sourceBrowse = new QPushButton(sourceRow);
    icons::applyIconOnly(sourceBrowse, QStringLiteral("sprite_atlas"), QStringLiteral("Choose source file"), 20);
    sourceBrowse->setFixedSize(34, 30);
    sourceLayout->addWidget(sourceEdit_, 1);
    sourceLayout->addWidget(sourceBrowse);
    sourceLabel_ = new QLabel(QStringLiteral("Source file:"), this);

    form->addRow(QStringLiteral("Asset type:"), typeCombo_);
    form->addRow(QStringLiteral("Name:"), nameEdit_);
    form->addRow(QStringLiteral("Project folder:"), folderRow);
    form->addRow(sourceLabel_, sourceRow);
    root->addLayout(form);

    settingsStack_ = new QStackedWidget(this);
    auto makePage = [this](const QString& title) {
        auto* group = new QGroupBox(title, settingsStack_);
        auto* layout = new QFormLayout(group);
        settingsStack_->addWidget(group);
        return layout;
    };
    auto* basicPage = new QWidget(this);
    basicPage->setLayout(new QVBoxLayout());
    basicPage->layout()->addWidget(new QLabel(QStringLiteral("A native IrrCry Editor starter file will be generated."), basicPage));
    settingsStack_->addWidget(basicPage);

    auto* materialForm = makePage(QStringLiteral("Material Settings"));
    materialModel_ = new QComboBox(settingsStack_);
    materialModel_->addItems({QStringLiteral("Default Lit"), QStringLiteral("Unlit"),
                               QStringLiteral("Foliage / Subsurface")});
    materialDoubleSided_ = new QCheckBox(QStringLiteral("Render both sides"), settingsStack_);
    materialForm->addRow(QStringLiteral("Shading model:"), materialModel_);
    materialForm->addRow(materialDoubleSided_);

    auto* shaderForm = makePage(QStringLiteral("Shader Settings"));
    shaderDomain_ = new QComboBox(settingsStack_);
    shaderDomain_->addItem(QStringLiteral("3D Spatial"), QStringLiteral("spatial"));
    shaderDomain_->addItem(QStringLiteral("2D Canvas Item"), QStringLiteral("canvas_item"));
    shaderForm->addRow(QStringLiteral("Shader domain:"), shaderDomain_);

    auto* classForm = makePage(QStringLiteral("Graph Class Settings"));
    classBase_ = new QComboBox(settingsStack_);
    classBase_->addItems({QStringLiteral("EntityBehaviour"), QStringLiteral("Component"),
                          QStringLiteral("StateMachine"), QStringLiteral("PureObject")});
    classBackend_ = new QComboBox(settingsStack_);
    classBackend_->addItem(QStringLiteral("Native C++"), QStringLiteral("cpp"));
    classBackend_->addItem(QStringLiteral("Lua"), QStringLiteral("lua"));
    classForm->addRow(QStringLiteral("Base class:"), classBase_);
    classForm->addRow(QStringLiteral("Backend:"), classBackend_);

    auto* meshForm = makePage(QStringLiteral("Mesh Import Settings"));
    meshScale_ = new QDoubleSpinBox(settingsStack_);
    meshScale_->setRange(0.0001, 10000.0);
    meshScale_->setDecimals(4);
    meshScale_->setValue(1.0);
    meshNormals_ = new QCheckBox(QStringLiteral("Generate missing normals"), settingsStack_);
    meshNormals_->setChecked(true);
    meshWeld_ = new QCheckBox(QStringLiteral("Weld duplicate vertices"), settingsStack_);
    meshWeld_->setChecked(true);
    meshForm->addRow(QStringLiteral("Import scale:"), meshScale_);
    meshForm->addRow(meshNormals_);
    meshForm->addRow(meshWeld_);

    auto* textureForm = makePage(QStringLiteral("Texture Import Settings"));
    textureColorSpace_ = new QComboBox(settingsStack_);
    textureColorSpace_->addItem(QStringLiteral("sRGB (color/albedo)"), QStringLiteral("srgb"));
    textureColorSpace_->addItem(QStringLiteral("Linear (normal/data)"), QStringLiteral("linear"));
    textureMipmaps_ = new QCheckBox(QStringLiteral("Generate mipmaps"), settingsStack_);
    textureMipmaps_->setChecked(true);
    textureCompression_ = new QComboBox(settingsStack_);
    textureCompression_->addItem(QStringLiteral("Balanced"), QStringLiteral("balanced"));
    textureCompression_->addItem(QStringLiteral("Quality"), QStringLiteral("quality"));
    textureCompression_->addItem(QStringLiteral("Uncompressed"), QStringLiteral("none"));
    textureForm->addRow(QStringLiteral("Color space:"), textureColorSpace_);
    textureForm->addRow(textureMipmaps_);
    textureForm->addRow(QStringLiteral("Compression profile:"), textureCompression_);

    auto* audioForm = makePage(QStringLiteral("Audio Import Settings"));
    audioQuality_ = new QDoubleSpinBox(settingsStack_);
    audioQuality_->setRange(0.1, 1.0);
    audioQuality_->setSingleStep(0.05);
    audioQuality_->setValue(0.8);
    audioMono_ = new QCheckBox(QStringLiteral("Downmix to mono"), settingsStack_);
    audioForm->addRow(QStringLiteral("Quality factor:"), audioQuality_);
    audioForm->addRow(audioMono_);

    auto* fontForm = makePage(QStringLiteral("Font Import Settings"));
    fontUseSdf_ = new QCheckBox(QStringLiteral("Generate signed-distance-field profile"), settingsStack_);
    fontUseSdf_->setChecked(true);
    fontSdfSize_ = new QSpinBox(settingsStack_);
    fontSdfSize_->setRange(16, 256);
    fontSdfSize_->setValue(48);
    fontForm->addRow(fontUseSdf_);
    fontForm->addRow(QStringLiteral("SDF atlas size:"), fontSdfSize_);

    auto* materialInstanceForm = makePage(QStringLiteral("Material Instance Settings"));
    materialParentGuid_ = new QLineEdit(settingsStack_);
    materialParentGuid_->setPlaceholderText(QStringLiteral("xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx"));
    materialInstanceForm->addRow(QStringLiteral("Parent .emat asset GUID:"), materialParentGuid_);
    materialInstanceForm->addRow(new QLabel(QStringLiteral("Use the parent material GUID from the project's .eproj manifest."), settingsStack_));

    root->addWidget(settingsStack_);
    auto* note = new QLabel(QStringLiteral(
        "Import profiles are versioned metadata. The current cooker embeds them in the .easset META chunk; "
        "it preserves source bytes and does not yet transcode media or re-mesh geometry."), this);
    note->setWordWrap(true);
    note->setObjectName(QStringLiteral("MutedHintLabel"));
    root->addWidget(note);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* create = buttons->addButton(QStringLiteral("Create Asset"), QDialogButtonBox::AcceptRole);
    connect(create, &QPushButton::clicked, this, &AssetCreationDialog::createAsset);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    connect(typeCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &AssetCreationDialog::updateTypeUi);
    connect(folderBrowse, &QPushButton::clicked, this, &AssetCreationDialog::browseFolder);
    connect(folderEdit_, &QLineEdit::textEdited, this, [this]() { folderWasEdited_ = true; });
    connect(sourceBrowse, &QPushButton::clicked, this, &AssetCreationDialog::browseSource);
    updateTypeUi();
}

void AssetCreationDialog::updateTypeUi() {
    const auto* option = findOption(optionId(typeCombo_));
    if (!option) return;
    sourceLabel_->setVisible(option->import);
    sourceEdit_->parentWidget()->setVisible(option->import);
    nameEdit_->setPlaceholderText(option->import ? QStringLiteral("Imported file name") : QStringLiteral("Asset name"));
    const QString id = QString::fromUtf8(option->id);
    int page = 0;
    if (id == "material") page = 1;
    else if (id == "shader") page = 2;
    else if (id == "eclass") page = 3;
    else if (id == "mesh") page = 4;
    else if (id == "texture") page = 5;
    else if (id == "audio") page = 6;
    else if (id == "font") page = 7;
    else if (id == "materialinstance") page = 8;
    settingsStack_->setCurrentIndex(page);
    if (!folderWasEdited_) {
        const QString defaults = id == "flowgraph" ? "Graphs" :
            id == "level" || id == "scene2d" ? "Scenes" :
            id == "material" || id == "materialinstance" ? "Materials" :
            id == "shader" ? "Shaders" : id == "prefab" ? "Prefabs" :
            id == "eclass" || id == "lua" ? "Scripts" : id == "inputmap" ? "Input" :
            id == "ui" ? "UI" : id == "spriteframes" ? "Animation" :
            id == "mesh" ? "Meshes" : id == "texture" ? "Textures" :
            id == "audio" ? "Audio" : id == "font" ? "Fonts" : "Assets";
        folderEdit_->setText(defaults);
    }
}

void AssetCreationDialog::browseFolder() {
    const QString start = QDir(assetRoot_).filePath(folderEdit_->text());
    const QString selected = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose Project Subfolder"), start);
    if (!selected.isEmpty()) folderEdit_->setText(QDir(assetRoot_).relativeFilePath(selected));
}

void AssetCreationDialog::browseSource() {
    const QString id = optionId(typeCombo_);
    QString filter = QStringLiteral("All files (*.*)");
    if (id == "mesh") filter = QStringLiteral("Mesh files (*.obj *.3ds *.x *.b3d *.ms3d *.fbx *.irrmesh)");
    else if (id == "texture") filter = QStringLiteral("Image files (*.png *.jpg *.jpeg *.dds *.tga *.bmp *.tif *.tiff)");
    else if (id == "audio") filter = QStringLiteral("Audio files (*.wav *.ogg *.mp3 *.flac)");
    else if (id == "font") filter = QStringLiteral("Font files (*.ttf *.otf)");
    const QString source = QFileDialog::getOpenFileName(this, QStringLiteral("Choose Source Asset"), {}, filter);
    if (source.isEmpty()) return;
    sourceEdit_->setText(source);
    if (nameEdit_->text().trimmed().isEmpty() || nameEdit_->text() == "NewAsset")
        nameEdit_->setText(QFileInfo(source).fileName());
}

void AssetCreationDialog::createAsset() {
    const auto* option = findOption(optionId(typeCombo_));
    if (!option) return;
    const QString name = nameEdit_->text().trimmed();
    if (name.isEmpty() || QFileInfo(name).fileName() != name || name == "." || name == "..") {
        QMessageBox::warning(this, QStringLiteral("Invalid asset name"), QStringLiteral("Enter a file name without directory separators."));
        return;
    }
    const QString relativeFolder = cleanRelativeFolder(folderEdit_->text());
    if (relativeFolder.isEmpty() && !folderEdit_->text().trimmed().isEmpty() && folderEdit_->text().trimmed() != ".") {
        QMessageBox::warning(this, QStringLiteral("Invalid project folder"), QStringLiteral("The folder must stay inside the project asset root."));
        return;
    }
    const QString outputDir = relativeFolder.isEmpty() ? assetRoot_ : QDir(assetRoot_).filePath(relativeFolder);
    if (!QDir().mkpath(outputDir)) {
        QMessageBox::critical(this, QStringLiteral("Create asset failed"), QStringLiteral("Could not create project folder: %1").arg(outputDir));
        return;
    }

    QString outputName = name;
    if (option->import) {
        const QString source = sourceEdit_->text();
        if (source.isEmpty() || !QFileInfo::exists(source)) {
            QMessageBox::warning(this, QStringLiteral("Missing source file"), QStringLiteral("Choose a source file to import."));
            return;
        }
        const QString sourceSuffix = QFileInfo(source).suffix();
        const QString requestedSuffix = QFileInfo(outputName).suffix();
        if (sourceSuffix.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("Unsupported source file"),
                QStringLiteral("The selected source file has no extension, so its asset type cannot be preserved."));
            return;
        }
        if (requestedSuffix.isEmpty()) {
            outputName += QStringLiteral(".") + sourceSuffix;
        } else if (requestedSuffix.compare(sourceSuffix, Qt::CaseInsensitive) != 0) {
            QMessageBox::warning(this, QStringLiteral("Import extension mismatch"),
                QStringLiteral("The imported file must keep the source extension .%1 (the selected name uses .%2).")
                    .arg(sourceSuffix, requestedSuffix));
            return;
        }
    } else {
        const QString extension = QString::fromUtf8(option->extension);
        if (!outputName.endsWith(extension, Qt::CaseInsensitive)) outputName += extension;
    }
    const QString outputPath = QDir(outputDir).filePath(outputName);
    if (QFileInfo::exists(outputPath)) {
        QMessageBox::warning(this, QStringLiteral("Asset already exists"), QStringLiteral("This file already exists:\n%1").arg(outputPath));
        return;
    }

    QString error;
    if (option->import) {
        const QString source = sourceEdit_->text();
        if (!QFile::copy(source, outputPath)) {
            QMessageBox::critical(this, QStringLiteral("Import failed"), QStringLiteral("Could not copy source file to:\n%1").arg(outputPath));
            return;
        }
        const QString importJson = importProfile(QString::fromUtf8(option->id), QFileInfo(source).fileName(),
            meshScale_, meshNormals_, meshWeld_, textureColorSpace_, textureMipmaps_, textureCompression_,
            audioQuality_, audioMono_, fontSdfSize_, fontUseSdf_);
        const QString sidecarPath = outputPath + QStringLiteral(".import.json");
        if (QFileInfo::exists(sidecarPath)) {
            QFile::remove(outputPath);
            QMessageBox::warning(this, QStringLiteral("Import profile already exists"),
                QStringLiteral("An import profile already exists for this destination:\n%1").arg(sidecarPath));
            return;
        }
        if (!writeTextAtomic(sidecarPath, importJson, error)) {
            QFile::remove(outputPath);
            QMessageBox::critical(this, QStringLiteral("Import profile failed"), error);
            return;
        }
    } else {
        QString content;
        const QString id = QString::fromUtf8(option->id);
        if (id == "flowgraph") {
            content = QString::fromStdString(graph::GraphSerializer::toXml(graph::Graph{}));
        } else if (id == "level") {
            level::LevelDocument document;
            document.name = QFileInfo(outputPath).completeBaseName().toUtf8().toStdString();
            const auto guidText = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
            if (!assetfmt::Guid::parseUuid(guidText, document.levelGuid)) {
                QMessageBox::critical(this, QStringLiteral("Create Level failed"), QStringLiteral("Could not generate a level GUID."));
                return;
            }
            document.mode = level::LevelMode::Hybrid;
            content = QString::fromStdString(level::serializeELevel(document));
        } else if (id == "scene2d") {
            content = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<GodotTscnScene version=\"4\">\n  <TileMap tiles=\"\" />\n  <Nodes>\n    <Node2D id=\"1\" parentId=\"0\" kind=\"Node2D\" name=\"Root2D\" visible=\"1\" px=\"0\" py=\"0\" rot=\"0\" sx=\"1\" sy=\"1\" z=\"0\" ySort=\"0\" w=\"0\" h=\"0\" cr=\"255\" cg=\"255\" cb=\"255\" ca=\"255\" tex=\"\" spriteFrames=\"\" sortingLayer=\"Default\" orderInLayer=\"0\" sortPoint=\"0\" pivotX=\"0\" pivotY=\"0\" sortingGroup=\"0\" norm=\"\" points=\"\" script=\"\" />\n  </Nodes>\n</GodotTscnScene>\n");
        } else if (id == "material") {
            const int model = materialModel_ ? materialModel_->currentIndex() : 0;
            content = QStringLiteral(
                "{\n  \"schemaVersion\": 1,\n  \"outputNode\": 5,\n"
                "  \"shaderType\": 0,\n  \"blendMode\": 0,\n  \"shadingModel\": %1,\n"
                "  \"doubleSided\": %2,\n  \"nodes\": [\n"
                "    {\"id\": 1, \"kind\": \"Parameter\", \"name\": \"BaseColor\", \"parameterName\": \"base_color\", \"valueType\": \"vec3\", \"value\": [0.35, 0.55, 0.82]},\n"
                "    {\"id\": 2, \"kind\": \"Parameter\", \"name\": \"Roughness\", \"parameterName\": \"roughness\", \"valueType\": \"float\", \"value\": [0.7]},\n"
                "    {\"id\": 3, \"kind\": \"Scalar\", \"name\": \"Metallic\", \"value\": [0.1]},\n"
                "    {\"id\": 5, \"kind\": \"Output\", \"name\": \"Material Output\"}\n  ],\n"
                "  \"links\": [\n"
                "    {\"from\": 1, \"to\": 5, \"input\": \"BaseColor\"},\n"
                "    {\"from\": 2, \"to\": 5, \"input\": \"Roughness\"},\n"
                "    {\"from\": 3, \"to\": 5, \"input\": \"Metallic\"}\n  ]\n}\n")
                .arg(model).arg(materialDoubleSided_ && materialDoubleSided_->isChecked() ? "true" : "false");
        } else if (id == "materialinstance") {
            const QUuid parentGuid(materialParentGuid_ ? materialParentGuid_->text().trimmed() : QString());
            if (parentGuid.isNull()) {
                QMessageBox::warning(this, QStringLiteral("Parent material required"),
                    QStringLiteral("Enter a valid UUID for the parent .emat asset from the project manifest."));
                return;
            }
            content = QStringLiteral("{\n  \"schemaVersion\": 1,\n  \"parentGuid\": \"%1\",\n  \"overrides\": []\n}\n")
                .arg(parentGuid.toString(QUuid::WithoutBraces).toLower());
        } else if (id == "shader") {
            if (optionId(shaderDomain_) == "canvas_item") {
                content = QStringLiteral("shader_type canvas_item;\n\nuniform vec4 tint_color : source_color = vec4(1.0, 1.0, 1.0, 1.0);\n\nvoid fragment() {\n    COLOR *= tint_color;\n}\n");
            } else {
                content = QStringLiteral("shader_type spatial;\nrender_mode cull_back;\n\nuniform vec4 tint_color : source_color = vec4(0.25, 0.55, 0.9, 1.0);\n\nvoid fragment() {\n    ALBEDO = tint_color.rgb;\n    ROUGHNESS = 0.7;\n}\n");
            }
        } else if (id == "prefab") {
            content = QStringLiteral(
                "{\n  \"schemaVersion\": 1,\n  \"guid\": \"irrcry.prefab.%1\",\n  \"name\": %2,\n"
                "  \"basePrefab\": \"\",\n  \"nodes\": [\n    {\n      \"id\": \"root\",\n      \"parent\": \"\",\n"
                "      \"name\": \"Root\",\n      \"components\": [\n        { \"type\": \"Transform\", \"properties\": { \"x\": 0, \"y\": 0, \"z\": 0 } }\n      ]\n    }\n  ],\n"
                "  \"overrides\": [],\n  \"nestedPrefabs\": []\n}\n").arg(uniqueGuid(), jsonQuoted(name));
        } else if (id == "eclass") {
            const QString className = scriptIdentifier(QFileInfo(outputName).completeBaseName());
            content = QStringLiteral(
                "{\n  \"format\": \"irrcry.eclass\",\n  \"version\": 1,\n  \"classGuid\": \"%1\",\n"
                "  \"name\": \"%2\",\n  \"base\": \"%3\",\n  \"parent\": \"\",\n"
                "  \"backend\": \"%4\",\n  \"sourcePath\": \"%5\",\n"
                "  \"fields\": [],\n  \"functions\": [],\n  \"events\": []\n}\n")
                .arg(uniqueGuid(), className, classBase_->currentText(), classBackend_->currentData().toString(),
                     classBackend_->currentData().toString() == "lua" ? className + ".lua" : QString());
        } else if (id == "lua") {
            content = QStringLiteral(
                "-- IrrCry Editor Lua class script\nlocal %1 = {}\n%1.__index = %1\n\n"
                "function %1.new()\n    return setmetatable({}, %1)\nend\n\n"
                "function %1:on_init()\nend\n\nfunction %1:on_tick(delta_seconds)\nend\n\nreturn %1\n")
                .arg(scriptIdentifier(QFileInfo(outputName).completeBaseName()));
        } else if (id == "inputmap") {
            content = QStringLiteral(
                "{\n  \"schemaVersion\": 1,\n  \"activeMap\": \"Gameplay\",\n  \"maps\": [\n"
                "    {\n      \"name\": \"Gameplay\",\n      \"actions\": [\n"
                "        {\"name\": \"Move\", \"type\": 1, \"pressPoint\": 0.1, \"enabled\": true},\n"
                "        {\"name\": \"Jump\", \"type\": 0, \"pressPoint\": 0.5, \"enabled\": true}\n      ],\n"
                "      \"bindings\": [\n        {\"action\":\"Move\",\"device\":0,\"code\":87,\"composite\":1,\"part\":\"up\",\"scheme\":\"Keyboard&Mouse\"},\n"
                "        {\"action\":\"Move\",\"device\":0,\"code\":83,\"composite\":1,\"part\":\"down\",\"scheme\":\"Keyboard&Mouse\"},\n"
                "        {\"action\":\"Jump\",\"device\":0,\"code\":32,\"interaction\":0}\n      ]\n    }\n  ]\n}\n");
        } else if (id == "ui") {
            content = QStringLiteral(
                "{\n  \"schemaVersion\": 2,\n  \"viewport\": [1280, 720],\n  \"widgets\": [\n"
                "    {\"id\": 1, \"parent\": 0, \"type\": 0, \"name\": %1, \"text\": \"\", \"bounds\": [0, 0, 1280, 720], \"anchors\": [0, 0, 1, 1, 0, 0]}\n"
                "  ]\n}\n").arg(jsonQuoted(name));
        } else if (id == "spriteframes") {
            content = QStringLiteral(
                "{\n  \"version\": 1,\n  \"clips\": [\n    {\n      \"name\": \"Idle\",\n"
                "      \"fps\": 8,\n      \"mode\": \"loop\",\n      \"startFrame\": 0,\n      \"frames\": [\n"
                "        {\"texture\": \"\", \"uv\": [0, 0, 1, 1], \"duration\": 0, \"events\": []}\n      ]\n    }\n  ]\n}\n");
        }
        if (!writeTextAtomic(outputPath, content, error)) {
            QMessageBox::critical(this, QStringLiteral("Create asset failed"), error);
            return;
        }
        if (id == "eclass" && classBackend_->currentData().toString() == "lua") {
            const QString luaName = scriptIdentifier(QFileInfo(outputName).completeBaseName());
            const QString luaPath = QDir(outputDir).filePath(luaName + QStringLiteral(".lua"));
            if (QFileInfo::exists(luaPath)) {
                QFile::remove(outputPath);
                QMessageBox::warning(this, QStringLiteral("Lua source already exists"),
                    QStringLiteral("The .eclass companion Lua source already exists:\n%1").arg(luaPath));
                return;
            }
            const QString luaContent = QStringLiteral(
                "-- IrrCry Editor class implementation\nlocal %1 = {}\n%1.__index = %1\n\n"
                "function %1.new()\n    return setmetatable({}, %1)\nend\n\n"
                "function %1:on_init()\nend\n\nfunction %1:on_tick(delta_seconds)\nend\n\nreturn %1\n")
                .arg(luaName);
            if (!writeTextAtomic(luaPath, luaContent, error)) {
                QFile::remove(outputPath);
                QMessageBox::critical(this, QStringLiteral("Lua source creation failed"), error);
                return;
            }
        }
    }

    createdPath_ = outputPath;
    createdTag_ = QString::fromUtf8(option->category);
    accept();
}

} // namespace irrcry::editor
