#pragma once

#include "core/Logger.h"
#include "core/Types.h"

#include <QWidget>

#include <atomic>
#include <memory>

class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace irrcry::editor {

/**
 * @brief Dockable Console & Log panel subscribed to core::Logger.
 */
class ConsoleDock final : public QWidget {
    Q_OBJECT

public:
    explicit ConsoleDock(QWidget* parent = nullptr);
    ~ConsoleDock() override;

    void clear();

signals:
    void commandSubmitted(const QString& command);

private slots:
    void appendEntry(irrcry::core::LogLevel level, const QString& message);
    void onReturnPressed();

private:
    QPlainTextEdit* m_output{nullptr};
    QLineEdit*      m_input{nullptr};
    QPushButton*    m_clearButton{nullptr};
    core::Logger::SinkId m_sinkId{0};
    std::shared_ptr<std::atomic_bool> m_alive{std::make_shared<std::atomic_bool>(true)};
};

} // namespace irrcry::editor
