#include "editor/ConsoleDock.h"

#include <QColor>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QVBoxLayout>

namespace irrcry::editor {

ConsoleDock::ConsoleDock(QWidget* parent)
    : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);

    m_output = new QPlainTextEdit(this);
    m_output->setReadOnly(true);
    m_output->setMaximumBlockCount(3000);
    m_output->setObjectName(QStringLiteral("ConsoleOutput"));
    layout->addWidget(m_output, 1);

    auto* bottomRow = new QHBoxLayout();
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(4);

    m_input = new QLineEdit(this);
    m_input->setPlaceholderText(
        QStringLiteral("Console command (help, clear, cam.reset, r.grid 0|1, r.spin 0|1, scene.stats)...")
    );
    connect(m_input, &QLineEdit::returnPressed, this, &ConsoleDock::onReturnPressed);

    m_clearButton = new QPushButton(QStringLiteral("Clear"), this);
    connect(m_clearButton, &QPushButton::clicked, this, &ConsoleDock::clear);

    bottomRow->addWidget(m_input, 1);
    bottomRow->addWidget(m_clearButton);
    layout->addLayout(bottomRow);

    const auto alive = m_alive;
    const QPointer<ConsoleDock> self(this);
    m_sinkId = core::Logger::instance().addSink(
        [alive, self](const core::LogEntry& entry) {
            if (!alive || !alive->load(std::memory_order_acquire) || !self) {
                return;
            }
            const QString msg = QString::fromUtf8(entry.message.data(), static_cast<qsizetype>(entry.message.size()));
            QMetaObject::invokeMethod(
                self.data(),
                [alive, self, lvl = entry.level, msg]() {
                    if (!alive || !alive->load(std::memory_order_acquire) || !self) {
                        return;
                    }
                    self->appendEntry(lvl, msg);
                },
                Qt::AutoConnection
            );
        },
        true
    );
}

ConsoleDock::~ConsoleDock() {
    if (m_alive) {
        m_alive->store(false, std::memory_order_release);
    }
    if (m_sinkId != 0) {
        core::Logger::instance().removeSink(m_sinkId);
        m_sinkId = 0;
    }
}

void ConsoleDock::clear() {
    if (m_output != nullptr) {
        m_output->clear();
    }
}

void ConsoleDock::appendEntry(core::LogLevel level, const QString& message) {
    if (m_output == nullptr) {
        return;
    }

    const char* tag = "INFO";
    QColor color(214, 218, 224);

    switch (level) {
        case core::LogLevel::Trace:
            tag = "TRACE";
            color = QColor(142, 150, 162);
            break;
        case core::LogLevel::Info:
            tag = "INFO";
            color = QColor(214, 218, 224);
            break;
        case core::LogLevel::Warning:
            tag = "WARN";
            color = QColor(232, 178, 72);
            break;
        case core::LogLevel::Error:
            tag = "ERROR";
            color = QColor(235, 102, 98);
            break;
    }

    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    const QString formatted = QStringLiteral("[%1] [%2] %3").arg(timestamp, QString::fromUtf8(tag), message);

    QTextCursor cursor = m_output->textCursor();
    cursor.movePosition(QTextCursor::End);
    QTextCharFormat fmt;
    fmt.setForeground(color);
    cursor.insertText(formatted + QLatin1Char('\n'), fmt);
    m_output->setTextCursor(cursor);
    m_output->ensureCursorVisible();
}

void ConsoleDock::onReturnPressed() {
    if (m_input == nullptr) {
        return;
    }
    const QString cmd = m_input->text().trimmed();
    if (cmd.isEmpty()) {
        return;
    }
    m_input->clear();
    core::Logger::instance().trace("> " + cmd.toStdString());
    emit commandSubmitted(cmd);
}

} // namespace irrcry::editor
