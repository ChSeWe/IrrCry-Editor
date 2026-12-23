#include "editor/TrackViewDock.h"
#include "editor/EditorIconCatalog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGraphicsScene>
#include <QGraphicsTextItem>
#include <QGraphicsPolygonItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QSize>
#include <QSplitter>
#include <QVBoxLayout>
#include <QMessageBox>
#include <QPolygonF>
#include <QRectF>

#include <algorithm>
#include <cmath>
#include <functional>

namespace irrcry::editor {
namespace {
constexpr qreal kTimelineLeft = 74.0;
constexpr qreal kTimelineRight = 920.0;
constexpr qreal kTimelineTop = 34.0;
constexpr qreal kTrackHeight = 42.0;

class TimelineView final : public QGraphicsView {
public:
    explicit TimelineView(QWidget* parent = nullptr) : QGraphicsView(parent) {
        setRenderHint(QPainter::Antialiasing, true);
        setDragMode(QGraphicsView::NoDrag);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setBackgroundBrush(QColor(31, 33, 37));
    }
    void setScrubCallback(std::function<void(qreal)> callback, qreal duration) {
        scrub_ = std::move(callback);
        duration_ = std::max<qreal>(0.1, duration);
    }
protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && scrub_) {
            const qreal x = mapToScene(event->position().toPoint()).x();
            const qreal t = std::clamp((x-kTimelineLeft)/(kTimelineRight-kTimelineLeft), 0.0, 1.0)*duration_;
            scrub_(t);
            event->accept();
            return;
        }
        QGraphicsView::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if ((event->buttons() & Qt::LeftButton) && scrub_) {
            const qreal x = mapToScene(event->position().toPoint()).x();
            const qreal t = std::clamp((x-kTimelineLeft)/(kTimelineRight-kTimelineLeft), 0.0, 1.0)*duration_;
            scrub_(t);
            event->accept();
            return;
        }
        QGraphicsView::mouseMoveEvent(event);
    }
private:
    std::function<void(qreal)> scrub_;
    qreal duration_{10.0};
};

QPolygonF diamond(qreal x, qreal y, qreal radius) {
    QPolygonF points;
    points << QPointF(x, y-radius) << QPointF(x+radius, y)
           << QPointF(x, y+radius) << QPointF(x-radius, y);
    return points;
}
}

TrackViewDock::TrackViewDock(engine::IrrlichtSceneService* sceneService, QWidget* parent)
    : QWidget(parent), m_sceneService(sceneService) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);

    auto* controls = new QHBoxLayout();
    m_playButton = new QPushButton(this);
    m_stopButton = new QPushButton(this);
    icons::applyButtonIcon(m_playButton, QStringLiteral("play"), QStringLiteral("Play sequence"), 18);
    icons::applyButtonIcon(m_stopButton, QStringLiteral("stop"), QStringLiteral("Stop sequence playback"), 18);
    m_playButton->setFixedSize(32, 30);
    m_stopButton->setFixedSize(32, 30);
    m_sequenceName = new QLineEdit(QStringLiteral("Cutscene_01"), this);
    m_sequenceName->setMaximumWidth(180);
    m_propCombo = new QComboBox(this);
    m_propCombo->addItem(QStringLiteral("Position X"), static_cast<int>(engine::TrackProperty::PositionX));
    m_propCombo->addItem(QStringLiteral("Position Y"), static_cast<int>(engine::TrackProperty::PositionY));
    m_propCombo->addItem(QStringLiteral("Position Z"), static_cast<int>(engine::TrackProperty::PositionZ));
    m_propCombo->addItem(QStringLiteral("Rotation X"), static_cast<int>(engine::TrackProperty::RotX));
    m_propCombo->addItem(QStringLiteral("Rotation Y"), static_cast<int>(engine::TrackProperty::RotY));
    m_propCombo->addItem(QStringLiteral("Rotation Z"), static_cast<int>(engine::TrackProperty::RotZ));
    m_propCombo->addItem(QStringLiteral("Scale X"), static_cast<int>(engine::TrackProperty::ScaleX));
    m_propCombo->addItem(QStringLiteral("Scale Y"), static_cast<int>(engine::TrackProperty::ScaleY));
    m_propCombo->addItem(QStringLiteral("Scale Z"), static_cast<int>(engine::TrackProperty::ScaleZ));
    m_propCombo->addItem(QStringLiteral("Visibility"), static_cast<int>(engine::TrackProperty::Visible));
    m_addKeyButton = new QPushButton(this);
    m_delTrackButton = new QPushButton(this);
    m_sequencePropertiesButton = new QPushButton(this);
    icons::applyButtonIcon(m_addKeyButton, QStringLiteral("keyframe"), QStringLiteral("Add keyframe"), 18);
    icons::applyButtonIcon(m_delTrackButton, QStringLiteral("delete"), QStringLiteral("Remove selected track"), 18);
    icons::applyButtonIcon(m_sequencePropertiesButton, QStringLiteral("settings"), QStringLiteral("Sequence properties"), 18);
    m_addKeyButton->setFixedSize(32, 30);
    m_delTrackButton->setFixedSize(32, 30);
    m_sequencePropertiesButton->setFixedSize(32, 30);
    m_durationSpin = new QDoubleSpinBox(this);
    m_durationSpin->setRange(0.5, 3600.0);
    m_durationSpin->setDecimals(2);
    m_durationSpin->setValue(10.0);
    m_durationSpin->setSuffix(QStringLiteral(" s"));
    m_loopCheck = new QCheckBox(QStringLiteral("Loop"), this);
    m_loopCheck->setChecked(true);
    controls->addWidget(m_playButton);
    controls->addWidget(m_stopButton);
    controls->addSpacing(8);
    controls->addWidget(new QLabel(QStringLiteral("Sequence"), this));
    controls->addWidget(m_sequenceName);
    controls->addWidget(m_propCombo);
    controls->addWidget(m_addKeyButton);
    controls->addWidget(m_delTrackButton);
    controls->addWidget(m_sequencePropertiesButton);
    controls->addStretch(1);
    controls->addWidget(new QLabel(QStringLiteral("Duration"), this));
    controls->addWidget(m_durationSpin);
    controls->addWidget(m_loopCheck);
    layout->addLayout(controls);

    auto* body = new QSplitter(Qt::Horizontal, this);
    m_trackList = new QListWidget(body);
    m_trackList->setMinimumWidth(210);
    m_trackList->setMaximumWidth(320);
    auto* right = new QSplitter(Qt::Vertical, body);
    m_timelineScene = new QGraphicsScene(this);
    m_timelineView = new TimelineView(right);
    m_timelineView->setScene(m_timelineScene);
    m_timelineView->setMinimumHeight(190);
    m_curveScene = new QGraphicsScene(this);
    m_curveView = new QGraphicsView(m_curveScene, right);
    m_curveView->setMinimumHeight(115);
    m_curveView->setRenderHint(QPainter::Antialiasing, true);
    m_curveView->setBackgroundBrush(QColor(31, 33, 37));
    m_curveView->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    right->addWidget(m_timelineView);
    right->addWidget(m_curveView);
    right->setStretchFactor(0, 3);
    right->setStretchFactor(1, 1);
    body->addWidget(m_trackList);
    body->addWidget(right);
    body->setStretchFactor(0, 0);
    body->setStretchFactor(1, 1);
    layout->addWidget(body, 1);

    auto* scrubRow = new QHBoxLayout();
    m_timeSlider = new QSlider(Qt::Horizontal, this);
    m_timeSlider->setRange(0, 1000);
    m_timeLabel = new QLabel(QStringLiteral("00:00.00 / 00:10.00"), this);
    scrubRow->addWidget(new QLabel(QStringLiteral("Playhead"), this));
    scrubRow->addWidget(m_timeSlider, 1);
    scrubRow->addWidget(m_timeLabel);
    layout->addLayout(scrubRow);

    connect(m_playButton, &QPushButton::clicked, this, &TrackViewDock::onPlayClicked);
    connect(m_stopButton, &QPushButton::clicked, this, &TrackViewDock::onStopClicked);
    connect(m_addKeyButton, &QPushButton::clicked, this, &TrackViewDock::onAddKeyframeClicked);
    connect(m_delTrackButton, &QPushButton::clicked, this, &TrackViewDock::onRemoveTrackClicked);
    connect(m_durationSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &TrackViewDock::onDurationChanged);
    connect(m_loopCheck, &QCheckBox::toggled, this, &TrackViewDock::onLoopToggled);
    connect(m_timeSlider, &QSlider::valueChanged, this, &TrackViewDock::onScrubSliderChanged);
    connect(m_trackList, &QListWidget::currentRowChanged, this, [this](int) { onTrackSelectionChanged(); });
    connect(m_sequenceName, &QLineEdit::editingFinished, this, [this]() {
        if (!m_sceneService || !m_sequenceName) return;
        m_sceneService->trackView().setSequenceName(m_sequenceName->text().trimmed().toStdString());
    });
    connect(m_sequencePropertiesButton, &QPushButton::clicked, this, &TrackViewDock::onSequencePropertiesClicked);

    if (auto* timeline = dynamic_cast<TimelineView*>(m_timelineView)) {
        timeline->setScrubCallback([this](qreal seconds) { scrubTo(static_cast<float>(seconds)); }, 10.0);
    }
    refreshFromService();
}

void TrackViewDock::setSelectedEntity(core::EntityId entityId) {
    m_selectedEntity = entityId;
    if (m_addKeyButton) m_addKeyButton->setEnabled(entityId.isValid());
}

void TrackViewDock::refreshFromService() {
    if (!m_sceneService || !m_durationSpin || !m_loopCheck || !m_timeSlider || !m_timeLabel || !m_playButton || !m_trackList) return;
    m_isRefreshing = true;
    const auto& tv = m_sceneService->trackView();
    const auto& sequence = tv.sequence();
    m_durationSpin->setValue(sequence.durationSec);
    m_loopCheck->setChecked(sequence.looping);
    if (m_sequenceName && !m_sequenceName->hasFocus()) m_sequenceName->setText(QString::fromStdString(sequence.name));
    const int sliderValue = static_cast<int>((tv.currentTime() / std::max(0.1f, sequence.durationSec)) * 1000.0f);
    m_timeSlider->setValue(sliderValue);
    m_timeLabel->setText(QStringLiteral("%1 s / %2 s").arg(tv.currentTime(), 0, 'f', 2).arg(sequence.durationSec, 0, 'f', 2));
    m_playButton->setText(tv.isPlaying() ? QStringLiteral("Pause") : QStringLiteral("Play"));
    m_playButton->setIcon(icons::get(tv.isPlaying() ? QStringLiteral("pause") : QStringLiteral("play")));
    m_playButton->setToolTip(tv.isPlaying() ? QStringLiteral("Pause sequence playback") : QStringLiteral("Play sequence"));

    const int oldRow = m_trackList->currentRow();
    m_trackList->clear();
    for (const auto& track : sequence.tracks) {
        QString entityName = QStringLiteral("Entity#%1").arg(track.entityId.value);
        if (const auto entity = m_sceneService->getEntity(track.entityId)) entityName = QString::fromStdString(entity->name);
        const QString label = QStringLiteral("%1\n   %2  (%3 keys)")
            .arg(entityName, QString::fromStdString(engine::toString(track.property)))
            .arg(track.keys.size());
        m_trackList->addItem(label);
    }
    if (m_trackList->count() > 0) m_trackList->setCurrentRow(std::clamp(oldRow, 0, m_trackList->count()-1));
    m_isRefreshing = false;
    rebuildTimeline();
    rebuildCurve();
}

void TrackViewDock::rebuildTimeline() {
    if (!m_sceneService || !m_timelineScene || !m_timelineView) return;
    m_timelineScene->clear();
    const auto& sequence = m_sceneService->trackView().sequence();
    const qreal duration = std::max<qreal>(0.1, sequence.durationSec);
    const qreal width = kTimelineRight + 36.0;
    const qreal height = std::max<qreal>(150.0, kTimelineTop + sequence.tracks.size()*kTrackHeight + 45.0);
    m_timelineScene->setSceneRect(0, 0, width, height);
    m_timelineScene->addRect(0, 0, width, 27, Qt::NoPen, QBrush(QColor(42,45,51)));
    for (int tick = 0; tick <= 10; ++tick) {
        const qreal x = kTimelineLeft + (kTimelineRight-kTimelineLeft)*tick/10.0;
        const QString label = QString::number(duration*tick/10.0, 'f', 1);
        auto* text = m_timelineScene->addText(label);
        text->setDefaultTextColor(QColor(195,198,205));
        text->setPos(x-13, 4);
        m_timelineScene->addLine(x, 27, x, height-8, QPen(QColor(66,69,76), tick == 0 ? 1.4 : 0.6));
    }
    for (std::size_t i = 0; i < sequence.tracks.size(); ++i) {
        const auto& track = sequence.tracks[i];
        const qreal y = kTimelineTop + i*kTrackHeight;
        m_timelineScene->addRect(0, y, width, kTrackHeight, QPen(Qt::NoPen), QBrush(i%2 ? QColor(38,40,45) : QColor(34,36,41)));
        m_timelineScene->addLine(kTimelineLeft, y+kTrackHeight/2, kTimelineRight, y+kTrackHeight/2, QPen(QColor(83,87,96), 1.0));
        for (const auto& key : track.keys) {
            const qreal x = kTimelineLeft + std::clamp<qreal>(key.timeSec/duration, 0.0, 1.0)*(kTimelineRight-kTimelineLeft);
            auto* diamondItem = m_timelineScene->addPolygon(diamond(x, y+kTrackHeight/2, 6.3), QPen(QColor(25,34,41), 1.0), QBrush(key.smooth ? QColor(95,190,135) : QColor(239,180,73)));
            diamondItem->setToolTip(QStringLiteral("%1 s  |  Value %2  |  %3")
                .arg(key.timeSec, 0, 'f', 3).arg(key.value, 0, 'f', 4)
                .arg(key.smooth ? QStringLiteral("Smooth") : QStringLiteral("Linear")));
        }
    }
    const qreal currentX = kTimelineLeft + std::clamp<qreal>(m_sceneService->trackView().currentTime()/duration, 0.0, 1.0)*(kTimelineRight-kTimelineLeft);
    m_timelineScene->addLine(currentX, 26, currentX, height-5, QPen(QColor(231,76,60), 1.8));
    m_timelineScene->addPolygon(QPolygonF{QPointF(currentX-6,27), QPointF(currentX+6,27), QPointF(currentX,38)}, QPen(Qt::NoPen), QBrush(QColor(231,76,60)));
    if (auto* timeline = dynamic_cast<TimelineView*>(m_timelineView)) timeline->setScrubCallback([this](qreal t) { scrubTo(static_cast<float>(t)); }, duration);
    m_timelineView->fitInView(m_timelineScene->sceneRect(), Qt::KeepAspectRatioByExpanding);
}

void TrackViewDock::rebuildCurve() {
    if (!m_sceneService || !m_curveScene) return;
    m_curveScene->clear();
    const auto& sequence = m_sceneService->trackView().sequence();
    const int row = m_trackList ? m_trackList->currentRow() : -1;
    const QRectF rect(10, 10, 920, 165);
    m_curveScene->setSceneRect(0, 0, 950, 190);
    m_curveScene->addRect(rect, QPen(QColor(73,77,85)), QBrush(QColor(34,36,41)));
    for (int i = 0; i <= 4; ++i) {
        const qreal y = rect.top() + rect.height()*i/4.0;
        m_curveScene->addLine(rect.left(), y, rect.right(), y, QPen(QColor(58,62,70), 0.7));
    }
    if (row < 0 || static_cast<std::size_t>(row) >= sequence.tracks.size()) {
        auto* hint = m_curveScene->addText(QStringLiteral("Select a track to inspect its animation curve"));
        hint->setDefaultTextColor(QColor(155,160,169));
        hint->setPos(28, 72);
        return;
    }
    const auto& track = sequence.tracks[static_cast<std::size_t>(row)];
    if (track.keys.empty()) return;
    float minValue = track.keys.front().value, maxValue = minValue;
    for (const auto& key : track.keys) { minValue = std::min(minValue, key.value); maxValue = std::max(maxValue, key.value); }
    if (std::abs(maxValue-minValue) < 1.0e-4f) { minValue -= 1.0f; maxValue += 1.0f; }
    const auto mapPoint = [&](float t, float value) {
        const qreal x = rect.left() + std::clamp(t/std::max(0.1f, sequence.durationSec), 0.0f, 1.0f)*rect.width();
        const qreal y = rect.bottom() - (value-minValue)/(maxValue-minValue)*rect.height();
        return QPointF(x,y);
    };
    QPainterPath path;
    constexpr int samples = 160;
    for (int i = 0; i <= samples; ++i) {
        const float t = sequence.durationSec * static_cast<float>(i)/samples;
        const QPointF point = mapPoint(t, engine::TrackViewService::evaluateTrackValue(track, t));
        if (i == 0) path.moveTo(point); else path.lineTo(point);
    }
    m_curveScene->addPath(path, QPen(QColor(91,173,235), 2.0));
    for (const auto& key : track.keys) m_curveScene->addEllipse(mapPoint(key.timeSec,key.value).x()-4, mapPoint(key.timeSec,key.value).y()-4, 8, 8, QPen(QColor(28,35,42)), QBrush(QColor(95,190,135)));
}

void TrackViewDock::onTrackSelectionChanged() { rebuildCurve(); }

void TrackViewDock::onPlayClicked() {
    if (!m_sceneService) return;
    auto& trackView = m_sceneService->trackView();
    if (trackView.isPlaying()) trackView.pause(); else trackView.play();
    refreshFromService();
}

void TrackViewDock::onStopClicked() {
    if (!m_sceneService) return;
    m_sceneService->trackView().stop();
    m_sceneService->trackView().evaluateAt(0.0f, *m_sceneService);
    refreshFromService();
    if (m_selectedEntity.isValid()) emit entityMutated(m_selectedEntity);
}

void TrackViewDock::onAddKeyframeClicked() {
    if (!m_sceneService || !m_propCombo || !m_selectedEntity.isValid()) return;
    const auto entity = m_sceneService->getEntity(m_selectedEntity);
    if (!entity) return;
    const auto propVar = m_propCombo->currentData();
    if (!propVar.isValid()) return;
    const auto property = static_cast<engine::TrackProperty>(propVar.toInt());
    float value = 0.0f;
    switch (property) {
        case engine::TrackProperty::PositionX: value=entity->transform.position.x; break;
        case engine::TrackProperty::PositionY: value=entity->transform.position.y; break;
        case engine::TrackProperty::PositionZ: value=entity->transform.position.z; break;
        case engine::TrackProperty::RotX: value=entity->transform.rotationEulerDeg.x; break;
        case engine::TrackProperty::RotY: value=entity->transform.rotationEulerDeg.y; break;
        case engine::TrackProperty::RotZ: value=entity->transform.rotationEulerDeg.z; break;
        case engine::TrackProperty::ScaleX: value=entity->transform.scale.x; break;
        case engine::TrackProperty::ScaleY: value=entity->transform.scale.y; break;
        case engine::TrackProperty::ScaleZ: value=entity->transform.scale.z; break;
        case engine::TrackProperty::Visible: value=entity->visible?1.0f:0.0f; break;
    }
    const float currentTime = m_sceneService->trackView().currentTime();
    m_sceneService->trackView().addKeyframe(m_selectedEntity, property, currentTime, value, true);
    refreshFromService();
}

void TrackViewDock::onRemoveTrackClicked() {
    if (!m_sceneService || !m_trackList) return;
    const int row = m_trackList->currentRow();
    if (row >= 0) { m_sceneService->trackView().removeTrack(static_cast<std::size_t>(row)); refreshFromService(); }
}

void TrackViewDock::scrubTo(float seconds) {
    if (!m_sceneService) return;
    auto& trackView = m_sceneService->trackView();
    trackView.setCurrentTime(seconds);
    trackView.evaluateAt(trackView.currentTime(), *m_sceneService);
    if (m_isRefreshing) return;
    m_isRefreshing = true;
    if (m_timeSlider) m_timeSlider->setValue(static_cast<int>(trackView.currentTime()/std::max(0.1f,trackView.sequence().durationSec)*1000.0f));
    if (m_timeLabel) m_timeLabel->setText(QStringLiteral("%1 s / %2 s").arg(trackView.currentTime(),0,'f',2).arg(trackView.sequence().durationSec,0,'f',2));
    m_isRefreshing = false;
    rebuildTimeline();
    if (m_selectedEntity.isValid()) emit entityMutated(m_selectedEntity);
}

void TrackViewDock::onScrubSliderChanged(int value) {
    if (m_isRefreshing || !m_sceneService) return;
    const float time = (static_cast<float>(value)/1000.0f)*m_sceneService->trackView().sequence().durationSec;
    scrubTo(time);
}

void TrackViewDock::onDurationChanged(double value) {
    if (m_isRefreshing || !m_sceneService) return;
    m_sceneService->trackView().setDuration(static_cast<float>(value));
    refreshFromService();
}

void TrackViewDock::onLoopToggled(bool loop) {
    if (!m_isRefreshing && m_sceneService) m_sceneService->trackView().setLooping(loop);
}

void TrackViewDock::onSequencePropertiesClicked() {
    if (!m_sceneService) return;
    const auto& sequence = m_sceneService->trackView().sequence();
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Sequence Properties"));
    auto* form = new QFormLayout(&dialog);
    auto* name = new QLineEdit(QString::fromStdString(sequence.name), &dialog);
    auto* duration = new QDoubleSpinBox(&dialog);
    duration->setRange(0.5,3600.0); duration->setDecimals(2); duration->setValue(sequence.durationSec); duration->setSuffix(QStringLiteral(" s"));
    auto* looping = new QCheckBox(QStringLiteral("Loop sequence"), &dialog); looping->setChecked(sequence.looping);
    form->addRow(QStringLiteral("Sequence Name"), name);
    form->addRow(QStringLiteral("End Time"), duration);
    form->addRow(QStringLiteral("Out Of Range"), looping);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if (dialog.exec()!=QDialog::Accepted) return;
    m_sceneService->trackView().setSequenceName(name->text().trimmed().toStdString());
    m_sceneService->trackView().setDuration(static_cast<float>(duration->value()));
    m_sceneService->trackView().setLooping(looping->isChecked());
    refreshFromService();
}

} // namespace irrcry::editor
