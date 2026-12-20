#pragma once

#include <QWidget>

class QToolBox;
class QLineEdit;

namespace irrcry::editor {

/** CryEngine-style Create Objects palette. Buttons emit engine entity kinds. */
class CreateObjectsDock final : public QWidget {
    Q_OBJECT
public:
    explicit CreateObjectsDock(QWidget* parent = nullptr);

signals:
    void createEntityRequested(int entityKind);

private:
    QToolBox* toolbox_{};
    QLineEdit* search_{};
};

} // namespace irrcry::editor
