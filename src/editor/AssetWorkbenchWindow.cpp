#include "editor/AssetWorkbenchWindow.h"
#include "editor/EditorIconCatalog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QPixmap>
#include <QStringList>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QSize>
#include <QTabWidget>
#include <QVBoxLayout>

namespace irrcry::editor {
namespace {
QCheckBox* checkBox(const QString& text, QWidget* parent) { return new QCheckBox(text, parent); }
QString normalizedSuffix(const QString& path) { return QFileInfo(path).suffix().toLower(); }
}

AssetWorkbenchWindow::AssetWorkbenchWindow(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("Asset Import & Properties Studio"));
    setWindowIcon(icons::get(QStringLiteral("meshlet")));
    setWindowFlag(Qt::Window, true);
    resize(760, 660);
    auto* root = new QVBoxLayout(this);
    auto* pathRow = new QHBoxLayout();
    pathEdit_ = new QLineEdit(this);
    pathEdit_->setPlaceholderText(QStringLiteral("Select a mesh, texture, audio, font or animation source…"));
    auto* browse = new QPushButton(this);
    auto* reload = new QPushButton(this);
    icons::applyIconOnly(browse, QStringLiteral("project_eproj"), QStringLiteral("Browse for an asset source"), 20);
    icons::applyIconOnly(reload, QStringLiteral("hot_reload"), QStringLiteral("Reload the asset and import profile"), 20);
    browse->setFixedSize(34, 30);
    reload->setFixedSize(34, 30);
    pathRow->addWidget(pathEdit_, 1);
    pathRow->addWidget(browse);
    pathRow->addWidget(reload);
    root->addLayout(pathRow);

    typeLabel_ = new QLabel(QStringLiteral("No asset selected"), this);
    typeLabel_->setObjectName(QStringLiteral("AssetWorkbenchType"));
    detailsLabel_ = new QLabel(QStringLiteral("Select an asset to edit its import profile."), this);
    detailsLabel_->setWordWrap(true);
    root->addWidget(typeLabel_);
    root->addWidget(detailsLabel_);

    tabs_ = new QTabWidget(this);
    root->addWidget(tabs_, 1);

    auto* geometryPage = new QWidget(tabs_);
    auto* geometryForm = new QFormLayout(geometryPage);
    meshScale_ = new QDoubleSpinBox(geometryPage); meshScale_->setRange(0.0001, 10000.0); meshScale_->setDecimals(4); meshScale_->setValue(1.0);
    recalculateNormals_ = checkBox(QStringLiteral("Recalculate normals"), geometryPage);
    generateTangents_ = checkBox(QStringLiteral("Generate tangents"), geometryPage);
    generateLods_ = checkBox(QStringLiteral("Generate LOD chain"), geometryPage);
    generateCollider_ = checkBox(QStringLiteral("Generate collision mesh"), geometryPage);
    geometryForm->addRow(QStringLiteral("Import scale"), meshScale_);
    geometryForm->addRow(recalculateNormals_); geometryForm->addRow(generateTangents_);
    geometryForm->addRow(generateLods_); geometryForm->addRow(generateCollider_);
    tabs_->addTab(geometryPage, icons::get(QStringLiteral("meshlet")), QStringLiteral("Geometry / Mesh"));

    auto* texturePage = new QWidget(tabs_);
    auto* textureForm = new QFormLayout(texturePage);
    textureColorSpace_ = new QComboBox(texturePage); textureColorSpace_->addItems({"sRGB", "Linear", "Normal Map"});
    textureCompression_ = new QComboBox(texturePage); textureCompression_->addItems({"Auto", "BC1", "BC3", "BC5", "BC7", "Uncompressed"});
    textureMaxSize_ = new QSpinBox(texturePage); textureMaxSize_->setRange(16, 16384); textureMaxSize_->setValue(4096);
    textureMipmaps_ = checkBox(QStringLiteral("Generate mipmaps"), texturePage);
    textureFlipY_ = checkBox(QStringLiteral("Flip vertically on import"), texturePage);
    textureForm->addRow(QStringLiteral("Color space / usage"), textureColorSpace_);
    textureForm->addRow(QStringLiteral("Compression"), textureCompression_);
    textureForm->addRow(QStringLiteral("Maximum dimension"), textureMaxSize_);
    textureForm->addRow(textureMipmaps_); textureForm->addRow(textureFlipY_);
    tabs_->addTab(texturePage, icons::get(QStringLiteral("sprite_atlas")), QStringLiteral("Texture"));

    auto* audioPage = new QWidget(tabs_);
    auto* audioForm = new QFormLayout(audioPage);
    audioFormat_ = new QComboBox(audioPage); audioFormat_->addItems({"Vorbis", "Opus", "PCM WAV"});
    audioSampleRate_ = new QSpinBox(audioPage); audioSampleRate_->setRange(8000, 192000); audioSampleRate_->setSingleStep(8000); audioSampleRate_->setValue(48000);
    audioQuality_ = new QDoubleSpinBox(audioPage); audioQuality_->setRange(0.1, 1.0); audioQuality_->setSingleStep(0.05); audioQuality_->setValue(0.8);
    audioLoop_ = checkBox(QStringLiteral("Loop by default"), audioPage);
    audioNormalize_ = checkBox(QStringLiteral("Normalize peak level"), audioPage);
    audioForm->addRow(QStringLiteral("Target format"), audioFormat_);
    audioForm->addRow(QStringLiteral("Sample rate"), audioSampleRate_);
    audioForm->addRow(QStringLiteral("Quality"), audioQuality_);
    audioForm->addRow(audioLoop_); audioForm->addRow(audioNormalize_);
    tabs_->addTab(audioPage, icons::get(QStringLiteral("event_bus")), QStringLiteral("Audio"));

    auto* fontPage = new QWidget(tabs_);
    auto* fontForm = new QFormLayout(fontPage);
    fontMode_ = new QComboBox(fontPage); fontMode_->addItems({"SDF", "MSDF", "Bitmap"});
    fontSize_ = new QSpinBox(fontPage); fontSize_->setRange(8, 256); fontSize_->setValue(48);
    fontSdfRange_ = new QSpinBox(fontPage); fontSdfRange_->setRange(2, 64); fontSdfRange_->setValue(8);
    fontPadding_ = new QSpinBox(fontPage); fontPadding_->setRange(0, 32); fontPadding_->setValue(4);
    fontForm->addRow(QStringLiteral("Atlas mode"), fontMode_);
    fontForm->addRow(QStringLiteral("Base size"), fontSize_);
    fontForm->addRow(QStringLiteral("Distance range"), fontSdfRange_);
    fontForm->addRow(QStringLiteral("Glyph padding"), fontPadding_);
    tabs_->addTab(fontPage, icons::get(QStringLiteral("cpp20")), QStringLiteral("Font"));

    auto* animationPage = new QWidget(tabs_);
    auto* animationForm = new QFormLayout(animationPage);
    animationRate_ = new QSpinBox(animationPage); animationRate_->setRange(1, 240); animationRate_->setValue(30);
    animationLoop_ = checkBox(QStringLiteral("Loop imported clips"), animationPage);
    animationRootMotion_ = checkBox(QStringLiteral("Extract root motion"), animationPage);
    animationForm->addRow(QStringLiteral("Default frame rate"), animationRate_);
    animationForm->addRow(animationLoop_); animationForm->addRow(animationRootMotion_);
    tabs_->addTab(animationPage, icons::get(QStringLiteral("animated_sprite")), QStringLiteral("Animation"));

    auto* bottom = new QHBoxLayout();
    previewLabel_ = new QLabel(QStringLiteral("Preview not available for this asset type"), this);
    previewLabel_->setMinimumHeight(90); previewLabel_->setAlignment(Qt::AlignCenter);
    previewLabel_->setFrameShape(QFrame::StyledPanel);
    auto* save = new QPushButton(QStringLiteral("Save Import Profile"), this);
    save->setIcon(icons::get(QStringLiteral("delta_journal")));
    save->setDefault(true);
    bottom->addWidget(previewLabel_, 1);
    bottom->addWidget(save);
    root->addLayout(bottom);

    connect(browse, &QPushButton::clicked, this, &AssetWorkbenchWindow::browseAsset);
    connect(reload, &QPushButton::clicked, this, &AssetWorkbenchWindow::reloadProfile);
    connect(save, &QPushButton::clicked, this, &AssetWorkbenchWindow::saveProfile);
    connect(pathEdit_, &QLineEdit::editingFinished, this, &AssetWorkbenchWindow::reloadProfile);
}

QString AssetWorkbenchWindow::assetPath() const { return pathEdit_ ? pathEdit_->text().trimmed() : QString{}; }
QString AssetWorkbenchWindow::profilePath() const { return assetPath() + QStringLiteral(".import.json"); }

QString AssetWorkbenchWindow::assetCategory() const {
    const QString suffix = normalizedSuffix(assetPath());
    if (QStringList{"obj","fbx","gltf","glb","dae","3ds","ply","stl"}.contains(suffix)) return QStringLiteral("Geometry / Mesh");
    if (QStringList{"png","jpg","jpeg","tga","bmp","dds","ktx","ktx2","webp","hdr","exr"}.contains(suffix)) return QStringLiteral("Texture");
    if (QStringList{"wav","ogg","mp3","flac","opus","aiff"}.contains(suffix)) return QStringLiteral("Audio");
    if (QStringList{"ttf","otf","woff","woff2"}.contains(suffix)) return QStringLiteral("Font");
    if (suffix == QStringLiteral("anim")) return QStringLiteral("Animation");
    return QStringLiteral("General Asset");
}

void AssetWorkbenchWindow::setAssetPath(const QString& path) {
    if (pathEdit_) pathEdit_->setText(QFileInfo(path).absoluteFilePath());
    updateAssetPresentation();
    loadProfileValues();
}

void AssetWorkbenchWindow::browseAsset() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Select asset source"), assetPath());
    if (!path.isEmpty()) setAssetPath(path);
}

void AssetWorkbenchWindow::reloadProfile() { updateAssetPresentation(); loadProfileValues(); }

void AssetWorkbenchWindow::updateAssetPresentation() {
    const QString path = assetPath();
    const QFileInfo info(path);
    const QString category = assetCategory();
    typeLabel_->setText(QStringLiteral("%1  ·  %2").arg(category, info.fileName()));
    if (!info.exists()) {
        detailsLabel_->setText(QStringLiteral("The source file does not exist. Select a valid file path."));
        previewLabel_->setText(QStringLiteral("Missing source file")); previewLabel_->setPixmap(QPixmap{}); return;
    }
    detailsLabel_->setText(QStringLiteral("%1  |  %2 bytes  |  Modified: %3  |  Profile: %4")
        .arg(info.absoluteFilePath()).arg(info.size()).arg(info.lastModified().toString(Qt::ISODate))
        .arg(QFileInfo::exists(profilePath()) ? QStringLiteral("present") : QStringLiteral("not created")));
    if (category == QStringLiteral("Texture")) {
        QImageReader reader(path); reader.setAutoTransform(true); reader.setScaledSize(QSize(256, 256));
        const QImage image = reader.read();
        if (!image.isNull()) {
            previewLabel_->setPixmap(QPixmap::fromImage(image).scaled(220, 100, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            previewLabel_->setText({});
        } else previewLabel_->setText(QStringLiteral("Image preview unavailable: %1").arg(reader.errorString()));
    } else {
        previewLabel_->setPixmap(QPixmap{});
        previewLabel_->setText(category == QStringLiteral("Audio") ? QStringLiteral("Audio source detected — playback/transcoding is handled by the audio pipeline.") :
            category == QStringLiteral("Geometry / Mesh") ? QStringLiteral("Mesh source detected — configure scale, normals, LOD and collision import options.") :
            category == QStringLiteral("Font") ? QStringLiteral("Font source detected — configure atlas generation options.") :
            QStringLiteral("Source asset metadata and import profile."));
    }
    const int tab = category == QStringLiteral("Geometry / Mesh") ? 0 : category == QStringLiteral("Texture") ? 1 :
        category == QStringLiteral("Audio") ? 2 : category == QStringLiteral("Font") ? 3 : 4;
    tabs_->setCurrentIndex(tab);
}

void AssetWorkbenchWindow::loadProfileValues() {
    // Each asset starts from deterministic defaults. Never inherit values from the
    // previously selected asset when the new source has no sidecar profile.
    meshScale_->setValue(1.0);
    recalculateNormals_->setChecked(false);
    generateTangents_->setChecked(false);
    generateLods_->setChecked(false);
    generateCollider_->setChecked(false);
    textureColorSpace_->setCurrentText(QStringLiteral("sRGB"));
    textureCompression_->setCurrentText(QStringLiteral("Auto"));
    textureMaxSize_->setValue(4096);
    textureMipmaps_->setChecked(true);
    textureFlipY_->setChecked(false);
    audioFormat_->setCurrentText(QStringLiteral("Vorbis"));
    audioSampleRate_->setValue(48000);
    audioQuality_->setValue(0.8);
    audioLoop_->setChecked(false);
    audioNormalize_->setChecked(false);
    fontMode_->setCurrentText(QStringLiteral("SDF"));
    fontSize_->setValue(48);
    fontSdfRange_->setValue(8);
    fontPadding_->setValue(4);
    animationRate_->setValue(30);
    animationLoop_->setChecked(true);
    animationRootMotion_->setChecked(false);

    QFile file(profilePath());
    if (!file.open(QIODevice::ReadOnly)) return;
    QJsonParseError parseError;
    const auto doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        QMessageBox::warning(this, QStringLiteral("Invalid import profile"), parseError.errorString());
        return;
    }
    const auto profileObject = doc.object();
    const auto geometry = profileObject.value(QStringLiteral("geometry")).toObject();
    meshScale_->setValue(geometry.value(QStringLiteral("scale")).toDouble(1.0));
    recalculateNormals_->setChecked(geometry.value(QStringLiteral("recalculateNormals")).toBool());
    generateTangents_->setChecked(geometry.value(QStringLiteral("generateTangents")).toBool());
    generateLods_->setChecked(geometry.value(QStringLiteral("generateLods")).toBool());
    generateCollider_->setChecked(geometry.value(QStringLiteral("generateCollider")).toBool());
    const auto texture = profileObject.value(QStringLiteral("texture")).toObject();
    textureColorSpace_->setCurrentText(texture.value(QStringLiteral("colorSpace")).toString(QStringLiteral("sRGB")));
    textureCompression_->setCurrentText(texture.value(QStringLiteral("compression")).toString(QStringLiteral("Auto")));
    textureMaxSize_->setValue(texture.value(QStringLiteral("maxSize")).toInt(4096));
    textureMipmaps_->setChecked(texture.value(QStringLiteral("generateMipmaps")).toBool(true));
    textureFlipY_->setChecked(texture.value(QStringLiteral("flipY")).toBool(false));
    const auto audio = profileObject.value(QStringLiteral("audio")).toObject();
    audioFormat_->setCurrentText(audio.value(QStringLiteral("format")).toString(QStringLiteral("Vorbis")));
    audioSampleRate_->setValue(audio.value(QStringLiteral("sampleRate")).toInt(48000));
    audioQuality_->setValue(audio.value(QStringLiteral("quality")).toDouble(0.8));
    audioLoop_->setChecked(audio.value(QStringLiteral("loop")).toBool(false));
    audioNormalize_->setChecked(audio.value(QStringLiteral("normalize")).toBool(false));
    const auto font = profileObject.value(QStringLiteral("font")).toObject();
    fontMode_->setCurrentText(font.value(QStringLiteral("mode")).toString(QStringLiteral("SDF")));
    fontSize_->setValue(font.value(QStringLiteral("size")).toInt(48));
    fontSdfRange_->setValue(font.value(QStringLiteral("sdfRange")).toInt(8));
    fontPadding_->setValue(font.value(QStringLiteral("padding")).toInt(4));
    const auto animation = profileObject.value(QStringLiteral("animation")).toObject();
    animationRate_->setValue(animation.value(QStringLiteral("frameRate")).toInt(30));
    animationLoop_->setChecked(animation.value(QStringLiteral("loop")).toBool(true));
    animationRootMotion_->setChecked(animation.value(QStringLiteral("rootMotion")).toBool(false));
}

void AssetWorkbenchWindow::saveProfile() {
    if (assetPath().isEmpty() || !QFileInfo::exists(assetPath())) {
        QMessageBox::warning(this, QStringLiteral("No valid asset"), QStringLiteral("Select an existing asset source first."));
        return;
    }
    QJsonObject geometry{{"scale",meshScale_->value()},{"recalculateNormals",recalculateNormals_->isChecked()},
        {"generateTangents",generateTangents_->isChecked()},{"generateLods",generateLods_->isChecked()},{"generateCollider",generateCollider_->isChecked()}};
    QJsonObject texture{{"colorSpace",textureColorSpace_->currentText()},{"compression",textureCompression_->currentText()},
        {"maxSize",textureMaxSize_->value()},{"generateMipmaps",textureMipmaps_->isChecked()},{"flipY",textureFlipY_->isChecked()}};
    QJsonObject audio{{"format",audioFormat_->currentText()},{"sampleRate",audioSampleRate_->value()},
        {"quality",audioQuality_->value()},{"loop",audioLoop_->isChecked()},{"normalize",audioNormalize_->isChecked()}};
    QJsonObject font{{"mode",fontMode_->currentText()},{"size",fontSize_->value()},
        {"sdfRange",fontSdfRange_->value()},{"padding",fontPadding_->value()}};
    QJsonObject animation{{"frameRate",animationRate_->value()},{"loop",animationLoop_->isChecked()},
        {"rootMotion",animationRootMotion_->isChecked()}};
    QJsonObject root{{"schemaVersion",1},{"source",QFileInfo(assetPath()).fileName()},{"sourceType",assetCategory()},
        {"geometry",geometry},{"texture",texture},{"audio",audio},{"font",font},{"animation",animation}};
    QSaveFile file(profilePath());
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (!file.open(QIODevice::WriteOnly) || file.write(payload) != payload.size() || !file.commit()) {
        QMessageBox::critical(this, QStringLiteral("Save failed"), file.errorString());
        return;
    }
    updateAssetPresentation();
    QMessageBox::information(this, QStringLiteral("Import profile saved"),
        QStringLiteral("Saved %1\n\nThe settings are versioned metadata; actual mesh conversion, texture transcoding, audio encoding and SDF generation still require their importer backends.").arg(profilePath()));
}

} // namespace irrcry::editor
