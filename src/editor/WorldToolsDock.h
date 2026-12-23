#pragma once

#include <QWidget>
#include <QString>

class QLineEdit;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QCheckBox;

namespace irrcry::editor {
class WorldToolsDock final : public QWidget {
    Q_OBJECT
public:
    explicit WorldToolsDock(QWidget* parent = nullptr);
    bool focusTool(const QString& toolId);
signals:
    void scatterRequested(const QString& assetPath, int count, float centerX, float centerZ,
                          float radius, float spacing, quint32 seed,
                          float minSlope, float maxSlope, bool foliage);
    void splinePlacementRequested(const QString& assetPath, const QString& points,
                                   float spacing, float centerY);
    void terrainBrushRequested(int mode, float centerX, float centerZ, float radius,
                               float strength, float flattenTarget);
    void decalRequested(const QString& texturePath, float centerX, float centerZ,
                        float size, float rotationDegrees);
private:
    void browseAsset();
    void requestScatter(bool foliage);
    QLineEdit* assetPath_{};
    QLineEdit* splinePoints_{};
    QDoubleSpinBox* centerX_{};
    QDoubleSpinBox* centerZ_{};
    QDoubleSpinBox* centerY_{};
    QDoubleSpinBox* radius_{};
    QDoubleSpinBox* spacing_{};
    QDoubleSpinBox* minSlope_{};
    QDoubleSpinBox* maxSlope_{};
    QDoubleSpinBox* terrainStrength_{};
    QDoubleSpinBox* flattenTarget_{};
    QComboBox* terrainMode_{};
    QDoubleSpinBox* decalSize_{};
    QDoubleSpinBox* decalRotation_{};
    QLineEdit* decalTexture_{};
    QSpinBox* count_{};
    QSpinBox* seed_{};
};
} // namespace irrcry::editor
