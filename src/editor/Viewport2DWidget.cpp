#include "editor/Viewport2DWidget.h"
#include "core/CVarSystem.h"

#include <QFocusEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QRadialGradient>
#include <QWheelEvent>
#include <QPixmap>
#include <QFileInfo>
#include <QHash>

#include <algorithm>
#include <cmath>

namespace irrcry::editor {

Viewport2DWidget::Viewport2DWidget(engine::IrrlichtSceneService* sceneService, QWidget* parent)
    : QWidget(parent)
    , m_sceneService(sceneService) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(320, 240);

    connect(&m_refreshTimer, &QTimer::timeout, this, QOverload<>::of(&QWidget::update));
    m_refreshTimer.start(33); // ~30 FPS UI repaint synced with 2D sim
}

Viewport2DWidget::~Viewport2DWidget() {
    m_refreshTimer.stop();
}

void Viewport2DWidget::setSelectedNode2D(core::Node2DId id) {
    m_selectedId = id;
    update();
}

void Viewport2DWidget::setTool(Viewport2DTool tool) {
    m_tool = tool;
    update();
}

void Viewport2DWidget::setShowNavOverlay(bool visible) {
    m_showNavOverlay = visible;
    update();
}

void Viewport2DWidget::setShowLighting(bool visible) {
    m_showLighting = visible;
    update();
}

void Viewport2DWidget::resetCameraView() {
    m_panOffsetPx = {40.0f, 30.0f};
    m_zoom = 1.0f;
    update();
}

core::Vec2 Viewport2DWidget::screenToWorldPx(const QPointF& p) const {
    return {
        static_cast<float>(p.x() / std::max(0.1f, m_zoom)) - m_panOffsetPx.x,
        static_cast<float>(p.y() / std::max(0.1f, m_zoom)) - m_panOffsetPx.y
    };
}

QPointF Viewport2DWidget::worldPxToScreen(const core::Vec2& w) const {
    return QPointF(
        static_cast<double>(w.x + m_panOffsetPx.x) * m_zoom,
        static_cast<double>(w.y + m_panOffsetPx.y) * m_zoom
    );
}

void Viewport2DWidget::applyTileBrushAt(const QPointF& screenPos) {
    if (m_sceneService == nullptr) return;
    auto& s2d = m_sceneService->scene2D();
    auto& tm = s2d.tileMap();
    const int tileSize = tm.tileSizePx();
    if (tileSize <= 0) return;
    const core::Vec2 wp = screenToWorldPx(screenPos);
    const int cx = static_cast<int>(std::floor(wp.x / static_cast<float>(tileSize)));
    const int cy = static_cast<int>(std::floor(wp.y / static_cast<float>(tileSize)));
    if (!tm.isCellInBounds(cx, cy)) return;

    int tileId = 0;
    switch (m_tool) {
        case Viewport2DTool::PaintGrassAutoTile:  tileId = static_cast<int>(engine::TileKind::AutoTerrainGrass); break;
        case Viewport2DTool::PaintOneWayPlatform: tileId = static_cast<int>(engine::TileKind::OneWayPlatform); break;
        case Viewport2DTool::PaintSolidStone:     tileId = static_cast<int>(engine::TileKind::SolidStone); break;
        case Viewport2DTool::PaintHazardLava:     tileId = static_cast<int>(engine::TileKind::HazardLava); break;
        case Viewport2DTool::EraseTile:           tileId = static_cast<int>(engine::TileKind::Empty); break;
        default: return;
    }
    tm.setTile(cx, cy, tileId, true);
    emit tileMapModified();
    update();
}

void Viewport2DWidget::paintEvent(QPaintEvent* event) {
    if (event == nullptr || width() <= 0 || height() <= 0) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    // Base dark slate background
    p.fillRect(rect(), QColor(20, 23, 28));
    if (m_sceneService == nullptr) return;

    const auto& s2d = m_sceneService->scene2D();
    const auto& tm = s2d.tileMap();
    const bool pixelPerfect = core::CVarSystem::instance().getBool("r_2dPixelPerfect", false);
    const int gridStep = std::max(8, static_cast<int>(core::CVarSystem::instance().getInt("r_2dGridSize", 32)));
    const core::Vec2 camCenter = s2d.activeCameraCenterPx();

    p.save();
    p.scale(m_zoom, m_zoom);
    p.translate(m_panOffsetPx.x, m_panOffsetPx.y);

    // 1. Pixel-Perfect Grid
    const int mapW = tm.cols() * tm.tileSizePx();
    const int mapH = tm.rows() * tm.tileSizePx();
    p.setPen(QPen(QColor(38, 43, 52), 1));
    for (int x = 0; x <= mapW; x += gridStep) {
        p.drawLine(x, 0, x, mapH);
    }
    for (int y = 0; y <= mapH; y += gridStep) {
        p.drawLine(0, y, mapW, y);
    }

    // Collect PointLight2D positions for LightOccluder2D shadow projection
    std::vector<std::pair<core::Vec2, const engine::Node2DRecord*>> pointLights;
    for (const auto& rec : s2d.allNodes()) {
        if (rec.visible && rec.kind == engine::Node2DKind::PointLight2D) {
            pointLights.emplace_back(s2d.computeWorldPositionPx(rec.id), &rec);
        }
    }

    // 2. Render nodes in strict Godot drawOrderSorted (zIndex + YSort)
    const auto sortedIds = s2d.drawOrderSorted();
    for (const core::Node2DId nid : sortedIds) {
        const auto recOpt = s2d.getNode2D(nid);
        if (!recOpt || !recOpt->visible) continue;
        const auto& rec = *recOpt;

        const auto worldTransform = s2d.computeWorldTransform2D(nid);
        core::Vec2 worldPos = worldTransform.positionPx;
        if (pixelPerfect) {
            worldPos.x = std::round(worldPos.x);
            worldPos.y = std::round(worldPos.y);
        }
        const float effAlpha = s2d.computeEffectiveAlpha(nid);
        const QColor modColor(
            std::clamp(static_cast<int>(rec.modulate.r), 0, 255),
            std::clamp(static_cast<int>(rec.modulate.g), 0, 255),
            std::clamp(static_cast<int>(rec.modulate.b), 0, 255),
            std::clamp(static_cast<int>(static_cast<float>(rec.modulate.a) * effAlpha), 0, 255)
        );

        p.save();
        switch (rec.kind) {
            case engine::Node2DKind::Parallax2D: {
                const float pxOff = -(camCenter.x - 420.0f) * rec.parallaxScrollScale.x;
                const float pyOff = -(camCenter.y - 340.0f) * rec.parallaxScrollScale.y;
                p.setBrush(QColor(38, 52, 74, 150));
                p.setPen(QPen(QColor(72, 102, 144, 140), 1, Qt::DotLine));
                p.drawRect(QRectF(worldPos.x + pxOff, worldPos.y + pyOff, rec.sizePx.x, rec.sizePx.y));
                // Parallax mountain silhouette stripes
                p.setPen(QPen(QColor(92, 134, 184, 140), 2));
                p.drawLine(QPointF(worldPos.x + pxOff + 40, worldPos.y + pyOff + 210),
                           QPointF(worldPos.x + pxOff + 260, worldPos.y + pyOff + 90));
                p.drawLine(QPointF(worldPos.x + pxOff + 260, worldPos.y + pyOff + 90),
                           QPointF(worldPos.x + pxOff + 520, worldPos.y + pyOff + 220));
                break;
            }
            case engine::Node2DKind::TileMapLayer: {
                p.translate(worldPos.x, worldPos.y);
                p.rotate(worldTransform.rotationDeg);
                p.scale(worldTransform.scale.x, worldTransform.scale.y);
                const int ts = tm.tileSizePx();
                for (int cy = 0; cy < tm.rows(); ++cy) {
                    for (int cx = 0; cx < tm.cols(); ++cx) {
                        const auto cell = tm.getTile(cx, cy);
                        if (cell.tileId == 0) continue;
                        const QRectF r(cx * ts, cy * ts, ts, ts);
                        if (cell.tileId == static_cast<int>(engine::TileKind::AutoTerrainGrass)) {
                            p.fillRect(r, QColor(58, 128, 72));
                            // Auto-Tile 4-bit top grass edge if North neighbor is empty (bit 1 unset)
                            if ((cell.bitmask & 1u) == 0u) {
                                p.fillRect(QRectF(r.x(), r.y(), ts, 6), QColor(114, 198, 92));
                            }
                            if ((cell.bitmask & 2u) == 0u) {
                                p.fillRect(QRectF(r.right() - 3, r.y(), 3, ts), QColor(42, 92, 54));
                            }
                            if ((cell.bitmask & 8u) == 0u) {
                                p.fillRect(QRectF(r.x(), r.y(), 3, ts), QColor(42, 92, 54));
                            }
                        } else if (cell.tileId == static_cast<int>(engine::TileKind::OneWayPlatform)) {
                            p.fillRect(QRectF(r.x(), r.y(), ts, 9), QColor(206, 152, 74));
                            p.setPen(QPen(QColor(255, 224, 150), 1, Qt::DashLine));
                            p.drawLine(QPointF(r.x(), r.y() + 10), QPointF(r.right(), r.y() + 10));
                        } else if (cell.tileId == static_cast<int>(engine::TileKind::SolidStone)) {
                            p.fillRect(r, QColor(92, 98, 110));
                            p.setPen(QColor(135, 142, 156));
                            p.drawRect(r);
                        } else if (cell.tileId == static_cast<int>(engine::TileKind::HazardLava)) {
                            p.fillRect(r, QColor(218, 68, 42));
                            p.fillRect(QRectF(r.x(), r.y(), ts, 5), QColor(255, 196, 86));
                        }
                    }
                }
                break;
            }
            case engine::Node2DKind::Sprite2D:
            case engine::Node2DKind::AnimatedSprite2D:
            case engine::Node2DKind::CharacterBody2D: {
                p.translate(worldPos.x, worldPos.y);
                p.rotate(worldTransform.rotationDeg);
                const float w = rec.sizePx.x * worldTransform.scale.x;
                const float h = rec.sizePx.y * worldTransform.scale.y;
                const QRectF body(-w * 0.5f, -h * 0.5f, w, h);

                QColor fill = modColor;
                if (rec.shaderTintIntensity > 0.01f) {
                    fill = QColor(
                        std::min(255, fill.red() + static_cast<int>(rec.shaderTintIntensity * 110)),
                        std::max(0, fill.green() - static_cast<int>(rec.shaderTintIntensity * 40)),
                        std::max(0, fill.blue() - static_cast<int>(rec.shaderTintIntensity * 40)),
                        fill.alpha()
                    );
                }
                p.setBrush(fill);
                p.setPen(QPen(rec.kind == engine::Node2DKind::CharacterBody2D ? QColor(255, 210, 120) : QColor(180, 220, 240), 1.5));

                QString spritePath = QString::fromStdString(rec.texturePath);
                QRectF sourceRect;
                bool hasSpriteFrame = false;
                if (rec.spriteFrames) {
                    if (const auto* clip = rec.spriteFrames->find(rec.activeAnimClip);
                        clip != nullptr && !clip->frames.empty()) {
                        const int frameIndex = std::clamp(rec.spritePlayer.frame, 0,
                            static_cast<int>(clip->frames.size()) - 1);
                        const auto& frame = clip->frames[static_cast<std::size_t>(frameIndex)];
                        if (!frame.texture.empty()) spritePath = QString::fromStdString(frame.texture);
                        sourceRect = QRectF(frame.u0, frame.v0, frame.u1 - frame.u0, frame.v1 - frame.v0);
                        hasSpriteFrame = true;
                    }
                }
                QPixmap spritePixmap;
                if (!spritePath.isEmpty()) {
                    const auto cached = m_spritePixmapCache.constFind(spritePath);
                    if (cached != m_spritePixmapCache.cend()) {
                        spritePixmap = cached.value();
                    } else {
                        spritePixmap.load(spritePath);
                        m_spritePixmapCache.insert(spritePath, spritePixmap);
                    }
                }
                if (!spritePixmap.isNull() && spritePixmap.width() > 0 && spritePixmap.height() > 0) {
                    if (!hasSpriteFrame) sourceRect = QRectF(0.0, 0.0, spritePixmap.width(), spritePixmap.height());
                    else sourceRect = QRectF(sourceRect.x() * spritePixmap.width(),
                                             sourceRect.y() * spritePixmap.height(),
                                             sourceRect.width() * spritePixmap.width(),
                                             sourceRect.height() * spritePixmap.height());
                    p.save();
                    p.translate(body.center());
                    p.scale(rec.spritePlayer.flipH ? -1.0 : 1.0,
                            rec.spritePlayer.flipV ? -1.0 : 1.0);
                    const QRectF localBody(-body.width() * 0.5, -body.height() * 0.5,
                                           body.width(), body.height());
                    p.drawPixmap(localBody, spritePixmap, sourceRect);
                    p.restore();
                    p.setBrush(Qt::NoBrush);
                    p.drawRoundedRect(body, 4.0, 4.0);
                } else {
                    p.drawRoundedRect(body, 4.0, 4.0);
                }

                // 9-Slice guide margins
                if (rec.nineSliceEnabled) {
                    p.setPen(QPen(QColor(255, 255, 255, 90), 1, Qt::DashLine));
                    p.drawRect(body.adjusted(5, 5, -5, -5));
                }

                // 2D Skinning Bones preview
                for (const auto& bone : rec.skinBones) {
                    p.setPen(QPen(QColor(110, 235, 255), 1.5));
                    p.drawLine(QPointF(0, 0), QPointF(bone.localOffsetPx.x, bone.localOffsetPx.y));
                    p.setBrush(QColor(255, 255, 255));
                    p.drawEllipse(QPointF(bone.localOffsetPx.x, bone.localOffsetPx.y), 2.5, 2.5);
                }

                if (rec.kind == engine::Node2DKind::AnimatedSprite2D) {
                    p.setPen(QColor(225, 240, 255));
                    const int frameIndex = rec.spriteFrames ? rec.spritePlayer.frame : rec.currentAnimFrame;
                    p.drawText(QPointF(-w * 0.5f, -h * 0.5f - 4),
                               QStringLiteral("%1 [F%2]").arg(QString::fromStdString(rec.activeAnimClip)).arg(frameIndex));
                }
                break;
            }
            case engine::Node2DKind::Area2D: {
                p.translate(worldPos.x, worldPos.y);
                p.rotate(worldTransform.rotationDeg);
                p.scale(worldTransform.scale.x, worldTransform.scale.y);
                const QRectF r(-rec.sizePx.x * 0.5f, -rec.sizePx.y * 0.5f, rec.sizePx.x, rec.sizePx.y);
                p.setBrush(QColor(68, 172, 228, 65));
                p.setPen(QPen(QColor(96, 212, 255), 1.5, Qt::DashLine));
                p.drawRect(r);
                p.drawText(r.topLeft() + QPointF(6, 15),
                           QString::fromStdString(rec.name + (rec.overrideLocalGravity ? " (LowG)" : "")));
                break;
            }
            case engine::Node2DKind::Polygon2D:
            case engine::Node2DKind::LightOccluder2D: {
                if (rec.polyPoints.empty()) {
                    break;
                }
                p.translate(worldPos.x, worldPos.y);
                p.rotate(worldTransform.rotationDeg);
                p.scale(worldTransform.scale.x, worldTransform.scale.y);
                QPolygonF poly;
                for (const auto& pt : rec.polyPoints) {
                    poly << QPointF(pt.x, pt.y);
                }
                if (rec.kind == engine::Node2DKind::LightOccluder2D && m_showLighting && !pointLights.empty()) {
                    // Cast simple 2D shadow volume away from primary PointLight2D
                    const core::Vec2 lPos = pointLights.front().first;
                    const float dx = worldPos.x - lPos.x;
                    const float dy = worldPos.y - lPos.y;
                    const float len = std::max(1.0f, std::sqrt(dx * dx + dy * dy));
                    const QPointF dir(dx / len * 150.0f, dy / len * 150.0f);
                    p.setBrush(QColor(0, 0, 0, 125));
                    p.setPen(Qt::NoPen);
                    QPolygonF shadow = poly.translated(dir);
                    p.drawPolygon(shadow);
                }
                p.setBrush(modColor);
                p.setPen(QPen(QColor(220, 235, 248), 1.5));
                p.drawPolygon(poly);
                break;
            }
            case engine::Node2DKind::Line2D: {
                p.translate(worldPos.x, worldPos.y);
                p.rotate(worldTransform.rotationDeg);
                p.scale(worldTransform.scale.x, worldTransform.scale.y);
                if (rec.polyPoints.size() >= 2) {
                    QPainterPath path;
                    path.moveTo(rec.polyPoints[0].x, rec.polyPoints[0].y);
                    for (std::size_t i = 1; i < rec.polyPoints.size(); ++i) {
                        path.lineTo(rec.polyPoints[i].x, rec.polyPoints[i].y);
                    }
                    p.setPen(QPen(modColor, rec.lineWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p.drawPath(path);
                }
                break;
            }
            case engine::Node2DKind::PointLight2D: {
                const float lightRadius = rec.lightRadiusPx * std::max(std::abs(worldTransform.scale.x), std::abs(worldTransform.scale.y));
                if (m_showLighting && std::isfinite(lightRadius) && lightRadius > 0.5f) {
                    QRadialGradient grad(QPointF(worldPos.x, worldPos.y), lightRadius);
                    grad.setColorAt(0.0, QColor(modColor.red(), modColor.green(), modColor.blue(), std::clamp(static_cast<int>(95.0f * rec.lightEnergy), 0, 160)));
                    grad.setColorAt(1.0, QColor(modColor.red(), modColor.green(), modColor.blue(), 0));
                    p.setBrush(grad);
                    p.setPen(Qt::NoPen);
                    p.drawEllipse(QPointF(worldPos.x, worldPos.y), lightRadius, lightRadius);
                }
                p.setBrush(QColor(255, 226, 128));
                p.setPen(QColor(40, 30, 10));
                p.drawEllipse(QPointF(worldPos.x, worldPos.y), 6, 6);
                break;
            }
            case engine::Node2DKind::Camera2D: {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(nid == s2d.activeCamera2DId() ? QColor(246, 180, 62) : QColor(145, 160, 180), 1.5, Qt::DashDotLine));
                p.drawRect(QRectF(worldPos.x - 160, worldPos.y - 90, 320, 180));
                p.drawText(QPointF(worldPos.x - 155, worldPos.y - 94),
                           QString::fromStdString(rec.name + (rec.pixelPerfectCamera ? " [PixelPerfect]" : "")));
                break;
            }
            case engine::Node2DKind::RemoteTransform2D: {
                p.setBrush(QColor(186, 114, 240));
                p.setPen(QColor(255, 255, 255));
                p.drawEllipse(QPointF(worldPos.x, worldPos.y), 4, 4);
                if (rec.remoteTargetId.isValid()) {
                    const core::Vec2 targetPos = s2d.computeWorldPositionPx(rec.remoteTargetId);
                    p.setPen(QPen(QColor(186, 114, 240, 180), 1, Qt::DotLine));
                    p.drawLine(QPointF(worldPos.x, worldPos.y), QPointF(targetPos.x, targetPos.y));
                }
                break;
            }
            case engine::Node2DKind::UIControlContainer: {
                const QRectF uiRect(worldPos.x, worldPos.y, rec.sizePx.x, rec.sizePx.y);
                p.setBrush(QColor(28, 32, 38, 220));
                p.setPen(QPen(QColor(217, 119, 36), 1.5));
                p.drawRoundedRect(uiRect, 4.0, 4.0);
                p.setPen(QColor(235, 240, 245));
                p.drawText(uiRect.adjusted(8, 6, -8, -6),
                           QStringLiteral("[%1 | %2]\n%3")
                               .arg(QString::fromStdString(rec.uiLayoutMode))
                               .arg(QString::fromStdString(rec.uiThemeLabel))
                               .arg(QString::fromStdString(rec.uiSampleText)));
                break;
            }
            default: {
                p.setBrush(QColor(150, 175, 200));
                p.drawEllipse(QPointF(worldPos.x, worldPos.y), 4, 4);
                break;
            }
        }

        // Selection box
        if (nid == m_selectedId) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(255, 190, 50), 2));
            p.drawRect(QRectF(worldPos.x - 24, worldPos.y - 24, 48, 48));
        }
        p.restore();
    }

    // 3. NavigationServer2D A* Path Overlay
    if (m_showNavOverlay && !m_previewNavPath.empty()) {
        p.setPen(QPen(QColor(92, 242, 164), 2.5, Qt::SolidLine));
        for (std::size_t i = 1; i < m_previewNavPath.size(); ++i) {
            p.drawLine(QPointF(m_previewNavPath[i - 1].x, m_previewNavPath[i - 1].y),
                       QPointF(m_previewNavPath[i].x, m_previewNavPath[i].y));
        }
        p.setBrush(QColor(92, 242, 164));
        for (const auto& wp : m_previewNavPath) {
            p.drawEllipse(QPointF(wp.x, wp.y), 3.5, 3.5);
        }
    }

    // 3b. Box2D / 2D Physics Wireframe Debug-Draw
    if (core::CVarSystem::instance().getBool("r_physicsDebugDraw", false)) {
        for (const auto& line : m_sceneService->physicsBridge().world2D().collectDebugLines()) {
            QColor col(245, 150, 45);
            switch (line.color) {
                case physics::DebugLineColor::StaticGreen:  col = QColor(70, 215, 110); break;
                case physics::DebugLineColor::SleepingBlue: col = QColor(80, 165, 255); break;
                case physics::DebugLineColor::ActiveOrange: col = QColor(245, 150, 45); break;
                case physics::DebugLineColor::TriggerRed:   col = QColor(240, 68, 68); break;
            }
            p.setPen(QPen(col, 1.5));
            p.drawLine(QPointF(line.startPx.x, line.startPx.y), QPointF(line.endPx.x, line.endPx.y));
        }
    }

    p.restore();

    // HUD Corner Legend
    p.setPen(QColor(200, 210, 224));
    p.drawText(
        10,
        height() - 10,
        QStringLiteral("2D Native Pixel Space | Zoom: %1x | Snap: %2px (%3) | MMB Pan, LMB Select/Drag/Paint")
            .arg(m_zoom, 0, 'f', 2)
            .arg(gridStep)
            .arg(pixelPerfect ? QStringLiteral("PixelPerfect ON") : QStringLiteral("Smooth"))
    );
}

void Viewport2DWidget::mousePressEvent(QMouseEvent* event) {
    if (event == nullptr) return;
    m_lastMousePos = event->position();

    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && (event->modifiers() & Qt::AltModifier))) {
        m_panning = true;
        return;
    }

    if (event->button() == Qt::LeftButton && m_sceneService != nullptr) {
        if (m_tool >= Viewport2DTool::PaintGrassAutoTile && m_tool <= Viewport2DTool::EraseTile) {
            m_paintingTiles = true;
            applyTileBrushAt(event->position());
            return;
        }

        const core::Vec2 worldPx = screenToWorldPx(event->position());
        if (m_tool == Viewport2DTool::TestNavPath) {
            m_navGoalPx = worldPx;
            core::Vec2 startPx{160.0f, 440.0f};
            if (m_selectedId.isValid()) {
                startPx = m_sceneService->scene2D().computeWorldPositionPx(m_selectedId);
            }
            const auto dynObs = m_sceneService->scene2D().collectNavObstaclesPx();
            m_previewNavPath = m_sceneService->scene2D().tileMap().findPathPx(startPx, m_navGoalPx, dynObs);
            update();
            return;
        }

        const core::Node2DId picked = m_sceneService->scene2D().pickNode2DAtWorldPx(worldPx);
        if (picked.isValid()) {
            m_selectedId = picked;
            if (auto rec = m_sceneService->scene2D().getNode2D(picked)) {
                m_dragStartNodePosPx = rec->transform.positionPx;
                m_dragStartWorldPx = worldPx;
                m_draggingNode = true;
            }
            emit node2DPicked(picked);
            update();
        }
    }
}

void Viewport2DWidget::mouseMoveEvent(QMouseEvent* event) {
    if (event == nullptr) return;
    const QPointF cur = event->position();
    const QPointF delta = cur - m_lastMousePos;
    m_lastMousePos = cur;

    if (m_panning) {
        m_panOffsetPx.x += static_cast<float>(delta.x()) / std::max(0.1f, m_zoom);
        m_panOffsetPx.y += static_cast<float>(delta.y()) / std::max(0.1f, m_zoom);
        update();
        return;
    }

    if (m_paintingTiles) {
        applyTileBrushAt(cur);
        return;
    }

    if (m_draggingNode && m_selectedId.isValid() && m_sceneService != nullptr) {
        const core::Vec2 worldPx = screenToWorldPx(cur);
        core::Vec2 nextPos{
            m_dragStartNodePosPx.x + (worldPx.x - m_dragStartWorldPx.x),
            m_dragStartNodePosPx.y + (worldPx.y - m_dragStartWorldPx.y)
        };
        if (core::CVarSystem::instance().getBool("r_2dPixelPerfect", false)) {
            nextPos.x = std::round(nextPos.x);
            nextPos.y = std::round(nextPos.y);
        }
        m_sceneService->scene2D().setNode2DPosition(m_selectedId, nextPos);
        emit node2DMoved(m_selectedId);
        update();
    }
}

void Viewport2DWidget::mouseReleaseEvent(QMouseEvent* /*event*/) {
    m_panning = false;
    m_paintingTiles = false;
    m_draggingNode = false;
}

void Viewport2DWidget::wheelEvent(QWheelEvent* event) {
    if (event == nullptr) return;
    const float factor = (event->angleDelta().y() > 0) ? 1.12f : 0.89f;
    m_zoom = std::clamp(m_zoom * factor, 0.25f, 4.0f);
    update();
}

void Viewport2DWidget::focusOutEvent(QFocusEvent* event) {
    m_panning = false;
    m_paintingTiles = false;
    m_draggingNode = false;
    QWidget::focusOutEvent(event);
}

} // namespace irrcry::editor
