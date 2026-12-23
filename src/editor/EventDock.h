#pragma once

#include "events/LevelEventSystem.h"

#include <QWidget>
#include <vector>

class QListWidget;
class QComboBox;
class QLineEdit;
class QCheckBox;
class QDoubleSpinBox;

namespace irrcry::editor {

class EventDock final : public QWidget {
    Q_OBJECT
public:
    explicit EventDock(QWidget* parent = nullptr);
    void setEvents(const std::vector<events::LevelEvent>& events);
    [[nodiscard]] const std::vector<events::LevelEvent>& events() const noexcept { return m_events; }

signals:
    void eventsChanged();

private:
    void refreshEvents();
    void refreshPages();
    void refreshConditions();
    void refreshCommands();
    void syncEvent();
    void syncPage();
    void syncCommand();
    void addEvent();
    void addPage();
    void addCondition();
    void addCommand();
    void removeEvent();
    void removePage();
    void removeCondition();
    void removeCommand();
    int eventIndex() const;
    int pageIndex() const;
    int conditionIndex() const;
    int commandIndex() const;

    std::vector<events::LevelEvent> m_events;
    QListWidget *m_eventList{}, *m_pageList{}, *m_conditionList{}, *m_commandList{};
    QLineEdit *m_eventName{}, *m_eventEntity{}, *m_conditionKey{}, *m_conditionText{};
    QLineEdit *m_commandTarget{}, *m_commandName{}, *m_commandText{};
    QComboBox *m_trigger{}, *m_conditionSource{}, *m_conditionOp{}, *m_commandType{};
    QDoubleSpinBox *m_conditionValue{}, *m_conditionX{}, *m_conditionY{}, *m_conditionZ{};
    QDoubleSpinBox *m_x{}, *m_y{}, *m_z{}, *m_value{};
    QCheckBox *m_enabled{}, *m_parallel{}, *m_autorun{};
};

} // namespace irrcry::editor
