#pragma once

#include "core/Types.h"
#include "engine/IrrlichtSceneService.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGraphicsScene;
class QGraphicsView;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;

namespace irrcry::editor {

/** CRYENGINE TrackView-inspired cinematic timeline and curve editor. */
class TrackViewDock final : public QWidget {
    Q_OBJECT
public:
    explicit TrackViewDock(engine::IrrlichtSceneService* sceneService, QWidget* parent = nullptr);
    void setSelectedEntity(core::EntityId entityId);
    void refreshFromService();

signals:
    void entityMutated(irrcry::core::EntityId entityId);

private slots:
    void onPlayClicked();
    void onStopClicked();
    void onAddKeyframeClicked();
    void onRemoveTrackClicked();
    void onScrubSliderChanged(int value);
    void onDurationChanged(double value);
    void onLoopToggled(bool loop);
    void onTrackSelectionChanged();
    void onSequencePropertiesClicked();

private:
    void rebuildTimeline();
    void rebuildCurve();
    void scrubTo(float seconds);

    engine::IrrlichtSceneService* m_sceneService{nullptr};
    core::EntityId m_selectedEntity;
    bool m_isRefreshing{false};
    QPushButton* m_playButton{nullptr};
    QPushButton* m_stopButton{nullptr};
    QPushButton* m_addKeyButton{nullptr};
    QPushButton* m_delTrackButton{nullptr};
    QPushButton* m_sequencePropertiesButton{nullptr};
    QComboBox* m_propCombo{nullptr};
    QSlider* m_timeSlider{nullptr};
    QLabel* m_timeLabel{nullptr};
    QDoubleSpinBox* m_durationSpin{nullptr};
    QCheckBox* m_loopCheck{nullptr};
    QLineEdit* m_sequenceName{nullptr};
    QListWidget* m_trackList{nullptr};
    QGraphicsScene* m_timelineScene{nullptr};
    QGraphicsView* m_timelineView{nullptr};
    QGraphicsScene* m_curveScene{nullptr};
    QGraphicsView* m_curveView{nullptr};
};

} // namespace irrcry::editor
