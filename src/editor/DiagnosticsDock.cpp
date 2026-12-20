#include "editor/DiagnosticsDock.h"
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QStringList>
#include <utility>
#include <QVBoxLayout>
namespace irrcry::editor {
DiagnosticsDock::DiagnosticsDock(QWidget* parent):QWidget(parent){auto*root=new QVBoxLayout(this);frameSummary_=new QLabel(QStringLiteral("Frame timing: waiting for viewport samples"),this);renderSummary_=new QLabel(QStringLiteral("Frame capture: waiting for viewport sample"),this);renderSummary_->setWordWrap(true);subsystemSummary_=new QLabel(QStringLiteral("Subsystem timing: waiting for samples"),this);subsystemSummary_->setWordWrap(true);crashPath_=new QLabel(QStringLiteral("Crash reports: not configured"),this);crashPath_->setWordWrap(true);passTable_=new QTableWidget(0,3,this);passTable_->setHorizontalHeaderLabels({QStringLiteral("Pass"),QStringLiteral("Draws"),QStringLiteral("CPU ms")});passTable_->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);passTable_->horizontalHeader()->setSectionResizeMode(1,QHeaderView::ResizeToContents);passTable_->horizontalHeader()->setSectionResizeMode(2,QHeaderView::ResizeToContents);root->addWidget(frameSummary_);root->addWidget(subsystemSummary_);root->addWidget(renderSummary_);root->addWidget(passTable_,1);root->addWidget(crashPath_);}
void DiagnosticsDock::updateFrameTiming(const runtime::FrameTimingStats&s){if(s.samples==0||frameSummary_==nullptr)return;frameSummary_->setText(QStringLiteral("Frame pacing: avg %1 ms (%2 FPS) | P50 %3 ms | P95 %4 ms | P99 %5 ms | 1%-low %6 FPS | %7 samples").arg(s.averageMs,0,'f',2).arg(s.averageFps,0,'f',1).arg(s.p50Ms,0,'f',2).arg(s.p95Ms,0,'f',2).arg(s.p99Ms,0,'f',2).arg(s.onePercentLowFps,0,'f',1).arg(static_cast<qulonglong>(s.samples)));}
void DiagnosticsDock::updateSubsystemTimings(const runtime::Profiler& profiler){
    if(subsystemSummary_==nullptr)return;
    static constexpr std::pair<const char*, const char*> entries[] = {
        {"Events.Dispatch", "Events"}, {"Input.Update", "Input"},
        {"Physics.FixedStep", "Physics total"}, {"Physics.3D.Step", "Physics 3D"},
        {"Physics.2D.Step", "Physics 2D"}, {"Animation.StateMachine", "Animation"},
        {"Streaming.OpenWorld.Tick", "Open-world streaming"}, {"Navigation.FindPath", "Navigation"},
        {"UI.BuildBatches", "Runtime UI"}, {"Assets.Load", "Asset loading"},
        {"Graph.Evaluator.Tick", "Graph evaluation"},
        {"VFX.ParticleEmitter.Update", "Particle simulation"},
        {"Audio.PlayTrigger", "Audio trigger play"},
        {"Audio.StopTrigger", "Audio trigger stop"},
        {"Audio.StopAll", "Audio stop all"},
        {"Viewport render", "Viewport CPU"}
    };
    QStringList lines;
    for (const auto& [key, label] : entries) {
        const auto stats = profiler.stats(key);
        if (stats.samples == 0) continue;
        lines.push_back(QStringLiteral("%1: avg %2 ms | P95 %3 ms | P99 %4 ms (%5 samples)")
            .arg(QString::fromLatin1(label)).arg(stats.averageMs, 0, 'f', 3)
            .arg(stats.p95Ms, 0, 'f', 3).arg(stats.p99Ms, 0, 'f', 3)
            .arg(static_cast<qulonglong>(stats.samples)));
    }
    subsystemSummary_->setText(lines.isEmpty()
        ? QStringLiteral("Subsystem timing: waiting for runtime subsystem samples")
        : QStringLiteral("Subsystem CPU timings (rolling samples):\n%1").arg(lines.join('\n')));
}
void DiagnosticsDock::updateFrameSnapshot(const diagnostics::FrameSnapshot&s,const std::vector<std::string>&hints){
    if(renderSummary_==nullptr||passTable_==nullptr)return;
    QString drawCapture = s.drawCalls.empty() ? QStringLiteral("per-draw capture unavailable") : QString::number(static_cast<qulonglong>(s.drawCalls.size()));
    const QString gpuTiming = s.gpuMs > 0.0 ? QStringLiteral("%1 ms").arg(s.gpuMs,0,'f',2) : QStringLiteral("n/a (no GPU timer backend)");
    const QString uploadTiming = s.uploadMs > 0.0 ? QStringLiteral("%1 ms / %2 bytes").arg(s.uploadMs,0,'f',2).arg(static_cast<qulonglong>(s.uploadedBytes)) : QStringLiteral("n/a (no upload hook)");
    QString joined;for(const auto&h:hints){if(!joined.isEmpty())joined+=QStringLiteral("\n");joined+=QString::fromStdString(h);}
    renderSummary_->setText(QStringLiteral("Frame %1 | CPU frame %2 ms | GPU %3 | upload %4 | %5 | Irrlicht primitives %6 | culling counters not connected\n%7")
        .arg(static_cast<qulonglong>(s.frameId)).arg(s.frameMs,0,'f',2).arg(gpuTiming).arg(uploadTiming).arg(drawCapture)
        .arg(static_cast<qulonglong>(s.triangles)).arg(joined));
    passTable_->setRowCount(static_cast<int>(s.passes.size()));
    for(int i=0;i<static_cast<int>(s.passes.size());++i){const auto&p=s.passes[static_cast<std::size_t>(i)];passTable_->setItem(i,0,new QTableWidgetItem(QString::fromStdString(p.name)));passTable_->setItem(i,1,new QTableWidgetItem(QString::number(static_cast<qulonglong>(p.drawCount))));passTable_->setItem(i,2,new QTableWidgetItem(QString::number(p.cpuMs,'f',3)));}
}
void DiagnosticsDock::setCrashReportPath(const QString&p){if(crashPath_!=nullptr)crashPath_->setText(QStringLiteral("Crash report path: %1").arg(p));}
} // namespace irrcry::editor
