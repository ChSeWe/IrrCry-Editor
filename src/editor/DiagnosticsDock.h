#pragma once
#include "diagnostics/FrameDebugger.h"
#include "runtime/Profiler.h"
#include <QWidget>
#include <QString>
class QLabel;
class QTableWidget;
class QTabWidget;
namespace irrcry::editor {
class DiagnosticsDock final : public QWidget {
    Q_OBJECT
public:
    explicit DiagnosticsDock(QWidget* parent = nullptr);
    void updateFrameTiming(const runtime::FrameTimingStats& stats);
    void updateSubsystemTimings(const runtime::Profiler& profiler);
    void updateFrameSnapshot(const diagnostics::FrameSnapshot& snapshot,
                             const std::vector<std::string>& hints);
    void setCrashReportPath(const QString& path);
    bool activateToolPage(const QString& pageName);
private:
    QTabWidget* tabs_{};
    QLabel* frameSummary_{};
    QLabel* renderSummary_{};
    QLabel* subsystemSummary_{};
    QLabel* crashPath_{};
    QTableWidget* passTable_{};
};
} // namespace irrcry::editor
