#include "editor/IrrViewportWidget.h"
#include "core/CVarSystem.h"
#include "core/Logger.h"

#include <irrlicht.h>

#include <QEvent>
#include <QFocusEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QStringList>
#include <QMimeData>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QShowEvent>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#if IRCRY_EDITOR_HAS_DIAGNOSTICS && defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif IRCRY_EDITOR_HAS_DIAGNOSTICS && defined(__linux__)
#include <dlfcn.h>
#endif

namespace irrcry::editor {

namespace {
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

float snapValue(float v, float step) {
    if (step <= 1e-5f) return v;
    return std::round(v / step) * step;
}

#if IRCRY_EDITOR_HAS_DIAGNOSTICS && defined(_WIN32)
void* resolveOpenGlProc(const char* name) {
    using WglGetProcAddressFn = PROC (WINAPI*)(LPCSTR);
    static HMODULE glModule = LoadLibraryW(L"opengl32.dll");
    static auto wglGetProcAddressFn = glModule
        ? reinterpret_cast<WglGetProcAddressFn>(GetProcAddress(glModule, "wglGetProcAddress"))
        : nullptr;
    PROC proc = wglGetProcAddressFn ? wglGetProcAddressFn(name) : nullptr;
    const auto value = reinterpret_cast<std::uintptr_t>(proc);
    if (!proc || value == 1u || value == 2u || value == 3u || value == static_cast<std::uintptr_t>(-1)) {
        proc = glModule ? GetProcAddress(glModule, name) : nullptr;
    }
    return reinterpret_cast<void*>(proc);
}
#elif IRCRY_EDITOR_HAS_DIAGNOSTICS && (defined(__linux__) || defined(__APPLE__))
void* resolveOpenGlProc(const char* name) {
    using GlxGetProcAddressFn = void* (*)(const unsigned char*);
#if defined(__APPLE__)
    static void* glModule = dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_LAZY | RTLD_LOCAL);
    if (void* proc = glModule ? dlsym(glModule, name) : nullptr) return proc;
    return dlsym(RTLD_DEFAULT, name);
#else
    static void* glModule = dlopen("libGL.so.1", RTLD_LAZY | RTLD_LOCAL);
    static auto getProc = glModule
        ? reinterpret_cast<GlxGetProcAddressFn>(dlsym(glModule, "glXGetProcAddressARB"))
        : nullptr;
    if (getProc) {
        if (void* proc = getProc(reinterpret_cast<const unsigned char*>(name))) return proc;
    }
    return glModule ? dlsym(glModule, name) : dlsym(RTLD_DEFAULT, name);
#endif
}
#else
void* resolveOpenGlProc(const char*) { return nullptr; }
#endif
} // namespace

IrrViewportWidget::IrrViewportWidget(
    engine::IrrlichtSceneService* sceneService,
    QWidget* parent
)
    : QWidget(parent)
    , m_sceneService(sceneService) {
    setAttribute(Qt::WA_PaintOnScreen, true);
    setAttribute(Qt::WA_NativeWindow, true);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_NoSystemBackground, true);

    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    setMouseTracking(true);
    setMinimumSize(320, 240);

    m_renderTimer.setTimerType(Qt::PreciseTimer);
    m_renderTimer.setInterval(16);
    connect(&m_renderTimer, &QTimer::timeout, this, &IrrViewportWidget::renderFrame);
}

IrrViewportWidget::~IrrViewportWidget() {
    m_shuttingDown = true;
    shutdownIrrlicht();
}

void IrrViewportWidget::setGridVisible(bool visible) {
    m_showGrid = visible;
    core::CVarSystem::instance().setBool("r_grid", visible);
}

void IrrViewportWidget::setDemoSpinEnabled(bool enabled) {
    m_demoSpinEnabled = enabled;
}

void IrrViewportWidget::setMultiViewportEnabled(bool enabled) {
    m_multiViewport = enabled;
    m_lastPhysicalSize = {0, 0};
    syncViewportSize();
}

void IrrViewportWidget::setSnapSettings(bool gridSnap, bool angleSnap) {
    m_gridSnapEnabled = gridSnap;
    m_angleSnapEnabled = angleSnap;
}

void IrrViewportWidget::setTerrainSculptConfig(
    bool active,
    engine::TerrainBrushMode mode,
    float radius,
    float strength
) {
    m_terrainSculptActive = active;
    m_terrainBrushMode = mode;
    m_terrainBrushRadius = radius;
    m_terrainBrushStrength = strength;
}

void IrrViewportWidget::setSelectedEntity(core::EntityId entityId) {
    m_selectedEntity = entityId;
}

void IrrViewportWidget::setGizmoMode(engine::GizmoMode mode) {
    m_gizmoMode = mode;
}

void IrrViewportWidget::focusOnEntity(core::EntityId entityId) {
    if (m_sceneService == nullptr || !entityId.isValid()) return;
    if (auto rec = m_sceneService->getEntity(entityId)) {
        m_cameraController.focusOn(rec->transform.position);
        emitCameraPosition();
    }
}

void IrrViewportWidget::resetCamera() {
    m_cameraController.reset();
    emitCameraPosition();
}

QSize IrrViewportWidget::computePhysicalSize() const {
    const qreal dpr = std::max<qreal>(1.0, devicePixelRatioF());
    const int physW = std::max(1, static_cast<int>(std::lround(static_cast<qreal>(width()) * dpr)));
    const int physH = std::max(1, static_cast<int>(std::lround(static_cast<qreal>(height()) * dpr)));
    return {physW, physH};
}

void IrrViewportWidget::ensureInitialized() {
    if (m_shuttingDown || m_device != nullptr || m_initAttempted) return;
    if (!isVisible() || width() <= 0 || height() <= 0) return;

    const QSize physSize = computePhysicalSize();
    if (physSize.width() <= 0 || physSize.height() <= 0) return;

    m_initAttempted = true;

    struct DriverCandidate {
        irr::video::E_DRIVER_TYPE type;
        irr::u8 antiAlias;
        const char* label;
    };

#if defined(IRRCRY_IRRLICHT_ENABLE_DIRECTX9) && IRRCRY_IRRLICHT_ENABLE_DIRECTX9
    constexpr std::array<DriverCandidate, 4> kCandidates{{
        {irr::video::EDT_OPENGL, 4, "OpenGL (4x MSAA)"},
        {irr::video::EDT_OPENGL, 0, "OpenGL"},
        {irr::video::EDT_DIRECT3D9, 0, "Direct3D 9"},
        {irr::video::EDT_BURNINGSVIDEO, 0, "Burnings Software Renderer"}
    }};
#else
    constexpr std::array<DriverCandidate, 3> kCandidates{{
        {irr::video::EDT_OPENGL, 4, "OpenGL (4x MSAA)"},
        {irr::video::EDT_OPENGL, 0, "OpenGL"},
        {irr::video::EDT_BURNINGSVIDEO, 0, "Burnings Software Renderer"}
    }};
#endif

    const char* selectedLabel = "Unknown";

    for (const auto& candidate : kCandidates) {
        irr::SIrrlichtCreationParameters params;
        params.DriverType = candidate.type;
        params.WindowId = reinterpret_cast<void*>(static_cast<std::uintptr_t>(winId()));
        params.WindowSize = irr::core::dimension2d<irr::u32>(
            static_cast<irr::u32>(physSize.width()),
            static_cast<irr::u32>(physSize.height())
        );
        params.Bits = 32;
        params.ZBufferBits = 24;
        params.Stencilbuffer = false;
        params.Vsync = false;
        params.AntiAlias = candidate.antiAlias;
        params.IgnoreInput = true;
        params.LoggingLevel = irr::ELL_WARNING;

        m_device = irr::createDeviceEx(params);
        if (m_device != nullptr) {
            selectedLabel = candidate.label;
            break;
        }
    }

    if (m_device == nullptr) {
        core::Logger::instance().error("Failed to create Irrlicht 1.8.5 device for HWND viewport.");
        return;
    }

    m_boundWinId = internalWinId();
    m_driver = m_device->getVideoDriver();
    m_smgr = m_device->getSceneManager();
    m_lastPhysicalSize = {0, 0};
    if (m_driver == nullptr || m_smgr == nullptr) {
        core::Logger::instance().error("Irrlicht 1.8.5 device returned null driver or scene manager.");
        shutdownIrrlicht();
        return;
    }

    if (m_sceneService != nullptr) {
        m_sceneService->attachIrrlicht(m_smgr, m_driver);
        m_sceneService->populateDefaultScene();
    }

    m_camera = m_smgr->addCameraSceneNode(
        nullptr,
        irr::core::vector3df(6.0f, 5.0f, -8.0f),
        irr::core::vector3df(0.0f, 1.0f, 0.0f)
    );
    if (m_camera != nullptr) {
        m_camera->setNearValue(0.1f);
        m_camera->setFarValue(2000.0f);
        m_camera->setFOV(60.0f * kDegToRad);
        m_cameraController.attachCamera(m_camera);
    }

    // Orthographic cameras for Quad Multi-Viewport mode (Top, Front, Left)
    m_topCamera = m_smgr->addCameraSceneNode(nullptr, {0.0f, 45.0f, 0.0f}, {0.0f, 0.0f, 0.0f});
    if (m_topCamera != nullptr) {
        m_topCamera->setUpVector({0.0f, 0.0f, 1.0f});
    }
    m_frontCamera = m_smgr->addCameraSceneNode(nullptr, {0.0f, 2.0f, -45.0f}, {0.0f, 2.0f, 0.0f});
    m_leftCamera = m_smgr->addCameraSceneNode(nullptr, {-45.0f, 2.0f, 0.0f}, {0.0f, 2.0f, 0.0f});

    if (m_camera != nullptr) {
        m_smgr->setActiveCamera(m_camera);
    }

    syncViewportSize();
    emitCameraPosition();

    m_frameTimer.start();
    m_fpsTimer.start();
    m_fpsFrameCount = 0;

    if (!m_renderTimer.isActive()) {
        m_renderTimer.start();
    }

    const QString driverName = QString::fromUtf8(selectedLabel);
    core::Logger::instance().info(
        ("Irrlicht 1.8.5 initialized with " + driverName +
         QStringLiteral(" (%1x%2 px).").arg(physSize.width()).arg(physSize.height())).toStdString()
    );
    emit viewportInitialized(driverName);
    emit sceneInitialized();
}

void IrrViewportWidget::shutdownIrrlicht() {
    m_renderTimer.stop();
    m_cameraController.detachCamera();

    if (m_sceneService != nullptr) {
        m_sceneService->detachIrrlicht();
    }

    if (m_device != nullptr) {
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
        if (m_driver != nullptr && m_gpuTimestampQueries.available()) {
            // Make the Irrlicht GL context current before deleting pending query objects.
            if (m_driver->beginScene(false, false)) {
                m_gpuTimestampQueries.shutdown();
                m_driver->endScene();
            } else {
                m_gpuTimestampQueries.shutdown();
            }
        } else {
            m_gpuTimestampQueries.shutdown();
        }
#endif
        m_device->closeDevice();
        m_device->drop();
        m_device = nullptr;
    }

    m_driver = nullptr;
    m_smgr = nullptr;
    m_camera = nullptr;
    m_topCamera = nullptr;
    m_frontCamera = nullptr;
    m_leftCamera = nullptr;
    m_boundWinId = 0;
    m_lastPhysicalSize = {0, 0};
}

void IrrViewportWidget::updateOrthoCameras(int subW, int subH) {
    const float orthoSpanY = 22.0f;
    const float aspect = static_cast<float>(std::max(1, subW)) / static_cast<float>(std::max(1, subH));
    const float orthoSpanX = orthoSpanY * aspect;

    irr::core::matrix4 orthoProj;
    orthoProj.buildProjectionMatrixOrthoLH(orthoSpanX, orthoSpanY, 0.1f, 500.0f);

    if (m_topCamera) {
        m_topCamera->setProjectionMatrix(orthoProj, true);
    }
    if (m_frontCamera) {
        m_frontCamera->setProjectionMatrix(orthoProj, true);
    }
    if (m_leftCamera) {
        m_leftCamera->setProjectionMatrix(orthoProj, true);
    }
}

void IrrViewportWidget::syncViewportSize() {
    if (m_shuttingDown || m_device == nullptr || m_driver == nullptr || m_smgr == nullptr) return;
    if (width() <= 0 || height() <= 0) return;

    const QSize physSize = computePhysicalSize();
    if (physSize.width() <= 0 || physSize.height() <= 0 || physSize == m_lastPhysicalSize) return;

    m_lastPhysicalSize = physSize;
    m_driver->OnResize(irr::core::dimension2d<irr::u32>(
        static_cast<irr::u32>(physSize.width()),
        static_cast<irr::u32>(physSize.height())
    ));

    const int subW = m_multiViewport ? std::max(1, physSize.width() / 2) : physSize.width();
    const int subH = m_multiViewport ? std::max(1, physSize.height() / 2) : physSize.height();

    if (m_camera != nullptr) {
        const irr::f32 aspect = static_cast<irr::f32>(subW) / static_cast<irr::f32>(std::max(1, subH));
        m_camera->setAspectRatio(aspect);
    }
    updateOrthoCameras(subW, subH);
}

void IrrViewportWidget::drawEditorGrid() const {
    const bool cvarGrid = core::CVarSystem::instance().getBool("r_grid", true);
    if ((!m_showGrid && !cvarGrid) || m_driver == nullptr) return;

    irr::video::SMaterial gridMat;
    gridMat.Lighting = false;
    gridMat.ZWriteEnable = true;
    gridMat.Thickness = 1.0f;
    m_driver->setMaterial(gridMat);
    m_driver->setTransform(irr::video::ETS_WORLD, irr::core::IdentityMatrix);

    constexpr int kHalfExtent = 16;
    const irr::video::SColor minorColor(255, 56, 61, 69);
    const irr::video::SColor majorColor(255, 78, 84, 94);

    for (int i = -kHalfExtent; i <= kHalfExtent; ++i) {
        if (i == 0) continue;
        const irr::f32 pos = static_cast<irr::f32>(i);
        const irr::f32 extent = static_cast<irr::f32>(kHalfExtent);
        const irr::video::SColor col = (i % 4 == 0) ? majorColor : minorColor;
        m_driver->draw3DLine({pos, 0.0f, -extent}, {pos, 0.0f, extent}, col);
        m_driver->draw3DLine({-extent, 0.0f, pos}, {extent, 0.0f, pos}, col);
    }

    const irr::f32 extent = static_cast<irr::f32>(kHalfExtent);
    m_driver->draw3DLine({-extent, 0.0f, 0.0f}, {extent, 0.0f, 0.0f}, irr::video::SColor(255, 196, 68, 68));
    m_driver->draw3DLine({0.0f, 0.0f, -extent}, {0.0f, 0.0f, extent}, irr::video::SColor(255, 68, 128, 212));
    m_driver->draw3DLine({0.0f, 0.0f, 0.0f}, {0.0f, 2.5f, 0.0f}, irr::video::SColor(255, 84, 188, 96));
}

void IrrViewportWidget::drawViewportOverlays() const {
    if (m_driver == nullptr || m_device == nullptr) return;
    const int W = m_lastPhysicalSize.width();
    const int H = m_lastPhysicalSize.height();
    if (W <= 0 || H <= 0) return;
    irr::gui::IGUIFont* font = m_device->getGUIEnvironment() ? m_device->getGUIEnvironment()->getBuiltInFont() : nullptr;

    if (m_multiViewport && W >= 4 && H >= 4) {
        const int halfW = W / 2;
        const int halfH = H / 2;
        m_driver->draw2DLine({halfW, 0}, {halfW, H}, irr::video::SColor(255, 224, 132, 42));
        m_driver->draw2DLine({0, halfH}, {W, halfH}, irr::video::SColor(255, 224, 132, 42));

        if (font != nullptr) {
            font->draw(L"PERSPECTIVE", {8, 8, 180, 26}, irr::video::SColor(255, 240, 170, 80));
            font->draw(L"TOP (Y)", {halfW + 8, 8, W, 26}, irr::video::SColor(255, 175, 205, 240));
            font->draw(L"FRONT (Z)", {8, halfH + 8, 180, H}, irr::video::SColor(255, 175, 205, 240));
            font->draw(L"LEFT (X)", {halfW + 8, halfH + 8, W, H}, irr::video::SColor(255, 175, 205, 240));
        }
    }

    if (font != nullptr && m_sceneService != nullptr) {
        if (core::CVarSystem::instance().getBool("r_profiler", false) && W > 400 && H > 40) {
            const auto st = m_sceneService->collectStats();
            const std::wstring perfText =
                L"CRY PROFILER | FPS: " + std::to_wstring(st.fps) +
                L" | Prims: " + std::to_wstring(st.primitiveCount) +
                L" | Entities: " + std::to_wstring(st.entityCount);
            m_driver->draw2DRectangle(irr::video::SColor(180, 20, 24, 30), {8, H - 30, 390, H - 6});
            font->draw(perfText.c_str(), {14, H - 25, 386, H - 8}, irr::video::SColor(255, 145, 230, 155));
        }

        const std::string hud = m_sceneService->activeHudMessage();
        if (!hud.empty() && W > 64 && H > 56) {
            const std::wstring whud(hud.begin(), hud.end());
            const int boxW = std::min(W - 40, 460);
            const int x0 = (W - boxW) / 2;
            m_driver->draw2DRectangle(irr::video::SColor(210, 26, 32, 42), {x0, 16, x0 + boxW, 48});
            m_driver->draw2DRectangleOutline({x0, 16, x0 + boxW, 48}, irr::video::SColor(255, 240, 145, 48));
            font->draw(whud.c_str(), {x0 + 12, 24, x0 + boxW - 12, 44}, irr::video::SColor(255, 245, 245, 250), true, true);
        }
    }
}

void IrrViewportWidget::emitCameraPosition() {
    const core::Vec3 pos = m_cameraController.cameraPosition();
    emit cameraMoved(pos.x, pos.y, pos.z);
}

void IrrViewportWidget::renderFrame() {
    renderScene(true);
}

void IrrViewportWidget::renderScene(bool emitTelemetry) {
    if (m_shuttingDown || m_inRenderFrame || !isVisible() || width() <= 0 || height() <= 0) return;

    struct RenderGuard {
        bool& flag;
        explicit RenderGuard(bool& f) : flag(f) { flag = true; }
        ~RenderGuard() { flag = false; }
    } renderGuard(m_inRenderFrame);

    ensureInitialized();
    if (m_device == nullptr || m_driver == nullptr || m_smgr == nullptr) return;
    // Do NOT call m_device->run(): on Windows, CIrrDeviceWin32::run() runs
    // PeekMessage(NULL, ...) / DispatchMessage(), re-entrantly pumping Qt's own
    // dock/resize messages mid-layout. Only tick Irrlicht's internal timer here.
    if (auto* timer = m_device->getTimer()) {
        timer->tick();
    }

    syncViewportSize();

    const qint64 elapsedNs = m_frameTimer.nsecsElapsed();
    m_frameTimer.restart();
    const float deltaSec = std::clamp(
        static_cast<float>(static_cast<double>(elapsedNs) * 1e-9),
        0.0f,
        0.1f
    );

    if (m_orbitActive && !m_pressedKeys.isEmpty()) {
        const float fwd = (m_pressedKeys.contains(Qt::Key_W) ? 1.0f : 0.0f) -
                          (m_pressedKeys.contains(Qt::Key_S) ? 1.0f : 0.0f);
        const float right = (m_pressedKeys.contains(Qt::Key_D) ? 1.0f : 0.0f) -
                            (m_pressedKeys.contains(Qt::Key_A) ? 1.0f : 0.0f);
        const float up = (m_pressedKeys.contains(Qt::Key_E) ? 1.0f : 0.0f) -
                         (m_pressedKeys.contains(Qt::Key_Q) ? 1.0f : 0.0f);
        const bool boost = m_pressedKeys.contains(Qt::Key_Shift);
        if (fwd != 0.0f || right != 0.0f || up != 0.0f) {
            m_cameraController.moveFly(fwd, right, up, deltaSec, boost);
            emitCameraPosition();
        }
    }

    QElapsedTimer renderCpuTimer;
    renderCpuTimer.start();
    irr::video::SColor skyCol(255, 31, 34, 39);
    if (m_sceneService != nullptr) {
        m_sceneService->updateDemoAnimation(deltaSec, m_demoSpinEnabled);
        m_sceneService->tickHudTimer(deltaSec);
        const auto [r, g, b] = m_sceneService->skyClearColorRgb();
        skyCol = irr::video::SColor(255, r, g, b);
    }

    const int W = m_lastPhysicalSize.width();
    const int H = m_lastPhysicalSize.height();
    if (m_camera == nullptr || W <= 0 || H <= 0) {
        return;
    }

    if (!m_driver->beginScene(true, true, skyCol)) {
        return;
    }
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    const std::uint64_t gpuFrameId = ++m_gpuFrameId;
    if (!m_gpuQueryInitAttempted) {
        m_gpuQueryInitAttempted = true;
        if (m_driver->getDriverType() == irr::video::EDT_OPENGL) {
            std::string timerError;
            if (!m_gpuTimestampQueries.initialize(resolveOpenGlProc, &timerError)) {
                core::Logger::instance().info("OpenGL GPU timestamp queries unavailable: " + timerError);
            }
        }
    }
    const auto gpuResults = m_gpuTimestampQueries.poll();
    const std::uint64_t gpuScope = m_gpuTimestampQueries.available()
        ? m_gpuTimestampQueries.beginScope(gpuFrameId, 0, "Irrlicht viewport") : 0;
#endif

    auto renderViewPass = [&](const irr::core::rect<irr::s32>& vpRect, irr::scene::ICameraSceneNode* cam) {
        if (cam == nullptr) return;
        m_driver->setViewPort(vpRect);
        m_smgr->setActiveCamera(cam);
        drawEditorGrid();
        m_smgr->drawAll();
        if (m_sceneService != nullptr) {
            m_sceneService->renderPhysicsDebugOverlay();
            if (m_selectedEntity.isValid()) {
                m_sceneService->renderSelectionHighlight(m_selectedEntity, m_gizmoMode, m_hotGizmoAxis);
            }
        }
    };

    if (!m_multiViewport || W < 2 || H < 2) {
        renderViewPass({0, 0, W, H}, m_camera);
    } else {
        const int hw = W / 2;
        const int hh = H / 2;
        renderViewPass({0, 0, hw, hh}, m_camera);
        renderViewPass({hw, 0, W, hh}, m_topCamera);
        renderViewPass({0, hh, hw, H}, m_frontCamera);
        renderViewPass({hw, hh, W, H}, m_leftCamera);
        m_driver->setViewPort({0, 0, W, H});
        m_smgr->setActiveCamera(m_camera);
    }

    drawViewportOverlays();
#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    if (gpuScope != 0) (void)m_gpuTimestampQueries.endScope(gpuScope);
#endif
    m_driver->endScene();

    if (!emitTelemetry) {
        return;
    }

#if IRCRY_EDITOR_HAS_DIAGNOSTICS
    for (const auto& result : gpuResults) {
        emit gpuTimingUpdated(static_cast<quint64>(result.frameId), result.milliseconds);
    }
#endif
    emit frameTimeUpdated(static_cast<double>(elapsedNs) / 1.0e6,
                          static_cast<double>(renderCpuTimer.nsecsElapsed()) / 1.0e6,
                          static_cast<quint64>(m_driver->getPrimitiveCountDrawn()));

    ++m_fpsFrameCount;
    const qint64 fpsElapsedMs = m_fpsTimer.elapsed();
    if (fpsElapsedMs >= 500) {
        const double fps = (static_cast<double>(m_fpsFrameCount) * 1000.0) /
                           static_cast<double>(fpsElapsedMs);
        m_fpsFrameCount = 0;
        m_fpsTimer.restart();
        emit statsUpdated(fps, m_lastPhysicalSize.width(), m_lastPhysicalSize.height());
    }
}

irr::scene::ICameraSceneNode* IrrViewportWidget::cameraForScreenPoint(int physX, int physY) const {
    if (!m_multiViewport || m_driver == nullptr) {
        if (m_driver != nullptr) {
            m_driver->setViewPort({0, 0, m_lastPhysicalSize.width(), m_lastPhysicalSize.height()});
        }
        return m_camera;
    }

    const int W = m_lastPhysicalSize.width();
    const int H = m_lastPhysicalSize.height();
    const int hw = W / 2;
    const int hh = H / 2;

    if (physX < hw && physY < hh) {
        m_driver->setViewPort({0, 0, hw, hh});
        return m_camera;
    }
    if (physX >= hw && physY < hh) {
        m_driver->setViewPort({hw, 0, W, hh});
        return m_topCamera ? m_topCamera : m_camera;
    }
    if (physX < hw && physY >= hh) {
        m_driver->setViewPort({0, hh, hw, H});
        return m_frontCamera ? m_frontCamera : m_camera;
    }
    m_driver->setViewPort({hw, hh, W, H});
    return m_leftCamera ? m_leftCamera : m_camera;
}

void IrrViewportWidget::applyTerrainBrushAtScreenPos(int physX, int physY) {
    if (m_sceneService == nullptr || !m_terrainSculptActive) return;
    irr::scene::ICameraSceneNode* cam = cameraForScreenPoint(physX, physY);
    core::Vec3 ro, rd, hit;
    if (m_sceneService->computeRayFromScreen(physX, physY, ro, rd, cam)) {
        if (m_sceneService->terrain().raycastHeightfield(ro, rd, 250.0f, hit)) {
            m_sceneService->terrain().sculpt(hit, m_terrainBrushMode, m_terrainBrushRadius, m_terrainBrushStrength, 0.0f);
        }
    }
    if (m_driver != nullptr) {
        m_driver->setViewPort({0, 0, m_lastPhysicalSize.width(), m_lastPhysicalSize.height()});
    }
}

bool IrrViewportWidget::event(QEvent* ev) {
    if (ev != nullptr && ev->type() == QEvent::WinIdChange && !m_shuttingDown && m_device != nullptr) {
        if (internalWinId() != m_boundWinId) {
            shutdownIrrlicht();
            m_initAttempted = false;
        }
    }
    return QWidget::event(ev);
}

void IrrViewportWidget::showEvent(QShowEvent* event) {
    if (event == nullptr) return;
    QWidget::showEvent(event);
    ensureInitialized();
    if (m_device != nullptr && !m_renderTimer.isActive()) {
        m_renderTimer.start();
    }
}

void IrrViewportWidget::paintEvent(QPaintEvent* event) {
    if (event == nullptr || m_shuttingDown) return;
    renderScene(false);
}

void IrrViewportWidget::resizeEvent(QResizeEvent* event) {
    if (event == nullptr) return;
    QWidget::resizeEvent(event);
    if (m_shuttingDown || !isVisible() || width() <= 0 || height() <= 0) {
        return;
    }
    ensureInitialized();
    syncViewportSize();
    update();
}

void IrrViewportWidget::changeEvent(QEvent* event) {
    if (event == nullptr) return;
    QWidget::changeEvent(event);
    if (event->type() == QEvent::ScreenChangeInternal
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        || event->type() == QEvent::DevicePixelRatioChange
#endif
    ) {
        syncViewportSize();
    }
}

void IrrViewportWidget::dragEnterEvent(QDragEnterEvent* event) {
    const auto* mime = event ? event->mimeData() : nullptr;
    if (mime && (mime->hasFormat("application/x-engine-asset") || mime->hasFormat("application/x-irrcry-asset")))
        event->acceptProposedAction();
    else
        event->ignore();
}

void IrrViewportWidget::dropEvent(QDropEvent* event) {
    if (!event || !event->mimeData()) { if (event) event->ignore(); return; }
    QString filePath, assetTag, assetName, assetGuid, pluginId;
    const auto* mime = event->mimeData();
    if (mime->hasFormat("application/x-engine-asset")) {
        const QByteArray bytes = mime->data("application/x-engine-asset");
        if (bytes.isEmpty() || bytes.size() > 64 * 1024) { event->ignore(); return; }
        QJsonParseError parseError;
        const auto document = QJsonDocument::fromJson(bytes, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) { event->ignore(); return; }
        const auto object = document.object();
        if (object.value(QStringLiteral("schemaVersion")).toInt(-1) != 1) { event->ignore(); return; }
        assetGuid = object.value(QStringLiteral("guid")).toString().trimmed();
        assetTag = object.value(QStringLiteral("type")).toString().trimmed();
        filePath = object.value(QStringLiteral("path")).toString().trimmed();
        pluginId = object.value(QStringLiteral("pluginId")).toString().trimmed();
        assetName = object.value(QStringLiteral("name")).toString().trimmed();
        if (assetGuid.isEmpty() || assetGuid.size() > 128 || assetTag.isEmpty() || assetTag.size() > 128 ||
            filePath.isEmpty() || assetName.size() > 512 || pluginId.size() > 128) {
            event->ignore(); return;
        }
    } else if (mime->hasFormat("application/x-irrcry-asset")) {
        // Compatibility path for older editor builds and third-party asset browsers.
        const QString payload = QString::fromUtf8(mime->data("application/x-irrcry-asset"));
        const QStringList parts = payload.split(QLatin1Char('\n'));
        if (parts.size() < 3 || parts[0].isEmpty()) { event->ignore(); return; }
        filePath = parts[0].trimmed(); assetTag = parts[1].trimmed(); assetName = parts[2].trimmed();
        const QByteArray canonical = QFileInfo(filePath).absoluteFilePath().toUtf8();
        const QByteArray digest = QCryptographicHash::hash(canonical, QCryptographicHash::Sha256).toHex().left(32);
        assetGuid = QString::fromLatin1(digest);
    } else { event->ignore(); return; }
    // Resolve the drop point from the active viewport camera. Prefer the terrain
    // surface; otherwise intersect the world ground plane (Y=0). This keeps
    // placement tied to the actual cursor rather than a hard-coded origin.
    core::Vec3 placement{};
    bool hit = false;
    if (m_sceneService != nullptr && m_driver != nullptr) {
        const qreal dpr = std::max<qreal>(1.0, devicePixelRatioF());
        const int px = static_cast<int>(std::lround(event->position().x() * dpr));
        const int py = static_cast<int>(std::lround(event->position().y() * dpr));
        auto* camera = cameraForScreenPoint(px, py);
        core::Vec3 origin{}, direction{};
        if (m_sceneService->computeRayFromScreen(px, py, origin, direction, camera)) {
            if (m_sceneService->terrain().isVisible())
                hit = m_sceneService->terrain().raycastHeightfield(origin, direction, 10000.0f, placement);
            if (!hit && std::abs(direction.y) > 1.0e-6f) {
                const float t = -origin.y / direction.y;
                if (t >= 0.0f && std::isfinite(t)) {
                    placement = {origin.x + direction.x * t, 0.0f, origin.z + direction.z * t};
                    hit = true;
                }
            }
        }
        m_driver->setViewPort({0, 0, m_lastPhysicalSize.width(), m_lastPhysicalSize.height()});
    }
    if (!hit) placement = {0.0f, 0.0f, 0.0f};
    emit assetDropped(filePath, assetTag, assetName, placement.x, placement.y, placement.z);
    emit assetDroppedDetailed(assetGuid, assetTag, filePath, pluginId, assetName,
                              placement.x, placement.y, placement.z);
    event->acceptProposedAction();
}

void IrrViewportWidget::mousePressEvent(QMouseEvent* event) {
    if (event == nullptr) return;
    setFocus(Qt::MouseFocusReason);
    m_lastMousePos = event->position();
    const bool irrReady = (m_device != nullptr && m_driver != nullptr && m_smgr != nullptr);

    if (event->button() == Qt::LeftButton) {
        const qreal dpr = std::max<qreal>(1.0, devicePixelRatioF());
        const int physX = static_cast<int>(std::lround(event->position().x() * dpr));
        const int physY = static_cast<int>(std::lround(event->position().y() * dpr));

        if (irrReady && m_terrainSculptActive && m_sceneService != nullptr && m_sceneService->terrain().isVisible()) {
            m_terrainDragging = true;
            m_leftPressPos = event->position();
            applyTerrainBrushAtScreenPos(physX, physY);
            QWidget::mousePressEvent(event);
            return;
        }

        if (irrReady && m_sceneService != nullptr && m_selectedEntity.isValid() && m_gizmoMode != engine::GizmoMode::Select) {
            irr::scene::ICameraSceneNode* cam = cameraForScreenPoint(physX, physY);
            const engine::GizmoAxis hitAxis = m_sceneService->pickGizmoAxis(m_selectedEntity, physX, physY, cam);
            if (m_driver != nullptr) {
                m_driver->setViewPort({0, 0, m_lastPhysicalSize.width(), m_lastPhysicalSize.height()});
            }
            if (hitAxis != engine::GizmoAxis::None) {
                if (auto rec = m_sceneService->getEntity(m_selectedEntity)) {
                    m_gizmoDragging = true;
                    m_dragGizmoAxis = hitAxis;
                    m_hotGizmoAxis = hitAxis;
                    m_dragStartTransform = rec->transform;
                    m_leftPressPos = event->position();
                    QWidget::mousePressEvent(event);
                    return;
                }
            }
        }

        m_leftPressCandidate = true;
        m_leftPressPos = event->position();
    } else if (event->button() == Qt::RightButton) {
        m_orbitActive = true;
    } else if (event->button() == Qt::MiddleButton) {
        m_panActive = true;
    }

    QWidget::mousePressEvent(event);
}

void IrrViewportWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event == nullptr) return;
    const bool irrReady = (m_device != nullptr && m_driver != nullptr && m_smgr != nullptr);
    if (event->button() == Qt::LeftButton) {
        if (m_terrainDragging) {
            m_terrainDragging = false;
            QWidget::mouseReleaseEvent(event);
            return;
        }

        if (m_gizmoDragging && m_sceneService != nullptr && m_selectedEntity.isValid()) {
            m_gizmoDragging = false;
            m_dragGizmoAxis = engine::GizmoAxis::None;
            if (auto rec = m_sceneService->getEntity(m_selectedEntity)) {
                if (rec->transform != m_dragStartTransform) {
                    emit entityTransformCommitted(m_selectedEntity, m_dragStartTransform, rec->transform);
                }
            }
            QWidget::mouseReleaseEvent(event);
            return;
        }

        if (m_leftPressCandidate) {
            const QPointF delta = event->position() - m_leftPressPos;
            const double distSq = delta.x() * delta.x() + delta.y() * delta.y();
            if (irrReady && distSq <= 25.0 && m_sceneService != nullptr) {
                const qreal dpr = std::max<qreal>(1.0, devicePixelRatioF());
                const int physX = static_cast<int>(std::lround(event->position().x() * dpr));
                const int physY = static_cast<int>(std::lround(event->position().y() * dpr));
                irr::scene::ICameraSceneNode* cam = cameraForScreenPoint(physX, physY);
                const core::EntityId picked = m_sceneService->pickEntityAtScreenPos(physX, physY, cam);
                if (m_driver != nullptr) {
                    m_driver->setViewPort({0, 0, m_lastPhysicalSize.width(), m_lastPhysicalSize.height()});
                }
                emit entityPicked(picked);
            }
        }
        m_leftPressCandidate = false;
    } else if (event->button() == Qt::RightButton) {
        m_orbitActive = false;
    } else if (event->button() == Qt::MiddleButton) {
        m_panActive = false;
    }

    QWidget::mouseReleaseEvent(event);
}

void IrrViewportWidget::mouseMoveEvent(QMouseEvent* event) {
    if (event == nullptr) return;
    const QPointF currentPos = event->position();
    const QPointF delta = currentPos - m_lastMousePos;
    m_lastMousePos = currentPos;
    const bool irrReady = (m_device != nullptr && m_driver != nullptr && m_smgr != nullptr);

    if (m_terrainDragging) {
        if (irrReady) {
            const qreal dpr = std::max<qreal>(1.0, devicePixelRatioF());
            const int physX = static_cast<int>(std::lround(currentPos.x() * dpr));
            const int physY = static_cast<int>(std::lround(currentPos.y() * dpr));
            applyTerrainBrushAtScreenPos(physX, physY);
        }
        QWidget::mouseMoveEvent(event);
        return;
    }

    if (m_gizmoDragging && m_sceneService != nullptr && m_selectedEntity.isValid()) {
        const QPointF total = currentPos - m_leftPressPos;
        const float dx = static_cast<float>(total.x());
        const float dy = static_cast<float>(total.y());
        const float scalar = (m_dragGizmoAxis == engine::GizmoAxis::Y) ? (-dy * 0.03f) : ((dx - dy * 0.4f) * 0.03f);

        core::Transform tf = m_dragStartTransform;
        const float gridStep = core::CVarSystem::instance().getFloat("g_snapGrid", 0.5f);
        const float angleStep = core::CVarSystem::instance().getFloat("g_snapAngle", 15.0f);

        if (m_gizmoMode == engine::GizmoMode::Move) {
            if (m_dragGizmoAxis == engine::GizmoAxis::X) tf.position.x += scalar;
            if (m_dragGizmoAxis == engine::GizmoAxis::Y) tf.position.y += scalar;
            if (m_dragGizmoAxis == engine::GizmoAxis::Z) tf.position.z += scalar;
            if (m_gridSnapEnabled) {
                if (m_dragGizmoAxis == engine::GizmoAxis::X) tf.position.x = snapValue(tf.position.x, gridStep);
                if (m_dragGizmoAxis == engine::GizmoAxis::Y) tf.position.y = snapValue(tf.position.y, gridStep);
                if (m_dragGizmoAxis == engine::GizmoAxis::Z) tf.position.z = snapValue(tf.position.z, gridStep);
            }
        } else if (m_gizmoMode == engine::GizmoMode::Rotate) {
            const float deg = scalar * 14.0f;
            if (m_dragGizmoAxis == engine::GizmoAxis::X) tf.rotationEulerDeg.x += deg;
            if (m_dragGizmoAxis == engine::GizmoAxis::Y) tf.rotationEulerDeg.y += deg;
            if (m_dragGizmoAxis == engine::GizmoAxis::Z) tf.rotationEulerDeg.z += deg;
            if (m_angleSnapEnabled) {
                if (m_dragGizmoAxis == engine::GizmoAxis::X) tf.rotationEulerDeg.x = snapValue(tf.rotationEulerDeg.x, angleStep);
                if (m_dragGizmoAxis == engine::GizmoAxis::Y) tf.rotationEulerDeg.y = snapValue(tf.rotationEulerDeg.y, angleStep);
                if (m_dragGizmoAxis == engine::GizmoAxis::Z) tf.rotationEulerDeg.z = snapValue(tf.rotationEulerDeg.z, angleStep);
            }
        } else if (m_gizmoMode == engine::GizmoMode::Scale) {
            const float sDelta = scalar * 0.35f;
            if (m_dragGizmoAxis == engine::GizmoAxis::X) tf.scale.x = std::max(0.05f, tf.scale.x + sDelta);
            if (m_dragGizmoAxis == engine::GizmoAxis::Y) tf.scale.y = std::max(0.05f, tf.scale.y + sDelta);
            if (m_dragGizmoAxis == engine::GizmoAxis::Z) tf.scale.z = std::max(0.05f, tf.scale.z + sDelta);
        }

        m_sceneService->setEntityTransform(m_selectedEntity, tf);
        emit entityLiveDragged(m_selectedEntity);
        QWidget::mouseMoveEvent(event);
        return;
    }

    if (m_leftPressCandidate) {
        const QPointF total = currentPos - m_leftPressPos;
        if ((total.x() * total.x() + total.y() * total.y()) > 25.0) {
            m_leftPressCandidate = false;
        }
    }

    if (m_orbitActive) {
        m_cameraController.orbit(static_cast<float>(delta.x()), static_cast<float>(delta.y()));
        emitCameraPosition();
    } else if (m_panActive) {
        m_cameraController.pan(static_cast<float>(delta.x()), static_cast<float>(delta.y()));
        emitCameraPosition();
    } else if (irrReady && m_sceneService != nullptr && m_selectedEntity.isValid() && m_gizmoMode != engine::GizmoMode::Select) {
        const qreal dpr = std::max<qreal>(1.0, devicePixelRatioF());
        const int physX = static_cast<int>(std::lround(currentPos.x() * dpr));
        const int physY = static_cast<int>(std::lround(currentPos.y() * dpr));
        irr::scene::ICameraSceneNode* cam = cameraForScreenPoint(physX, physY);
        m_hotGizmoAxis = m_sceneService->pickGizmoAxis(m_selectedEntity, physX, physY, cam);
        if (m_driver != nullptr) {
            m_driver->setViewPort({0, 0, m_lastPhysicalSize.width(), m_lastPhysicalSize.height()});
        }
    } else {
        m_hotGizmoAxis = engine::GizmoAxis::None;
    }

    QWidget::mouseMoveEvent(event);
}

void IrrViewportWidget::wheelEvent(QWheelEvent* event) {
    if (event == nullptr) return;
    const int deltaY = event->angleDelta().y();
    if (deltaY != 0) {
        m_cameraController.zoom(deltaY);
        emitCameraPosition();
    }
    event->accept();
}

void IrrViewportWidget::keyPressEvent(QKeyEvent* event) {
    if (event == nullptr) return;
    m_pressedKeys.insert(event->key());

    if (!m_orbitActive && !event->isAutoRepeat()) {
        switch (event->key()) {
            case Qt::Key_F:
                focusOnEntity(m_selectedEntity);
                return;
            case Qt::Key_Delete:
                if (m_selectedEntity.isValid()) {
                    emit deleteSelectedRequested();
                    return;
                }
                break;
            case Qt::Key_1:
                emit gizmoModeRequested(engine::GizmoMode::Select);
                return;
            case Qt::Key_2:
                emit gizmoModeRequested(engine::GizmoMode::Move);
                return;
            case Qt::Key_3:
                emit gizmoModeRequested(engine::GizmoMode::Rotate);
                return;
            case Qt::Key_4:
                emit gizmoModeRequested(engine::GizmoMode::Scale);
                return;
            default:
                break;
        }
    }

    QWidget::keyPressEvent(event);
}

void IrrViewportWidget::keyReleaseEvent(QKeyEvent* event) {
    if (event == nullptr) return;
    m_pressedKeys.remove(event->key());
    QWidget::keyReleaseEvent(event);
}

void IrrViewportWidget::focusOutEvent(QFocusEvent* event) {
    m_pressedKeys.clear();
    m_orbitActive = false;
    m_panActive = false;
    m_gizmoDragging = false;
    m_terrainDragging = false;
    QWidget::focusOutEvent(event);
}

} // namespace irrcry::editor
