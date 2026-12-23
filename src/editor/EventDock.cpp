#include "editor/EventDock.h"
#include "editor/EditorIconCatalog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>

namespace irrcry::editor {
namespace {
QStringList triggers() { return {"Interact", "Auto", "Enter Area", "Exit Area", "Collision", "Animation", "Signal", "Parallel"}; }
QStringList commands() { return {"Message", "Set Variable", "Branch", "Wait", "Play Animation", "Stop Animation", "Set Transform", "Set Visibility", "Set Tile", "Spawn Entity", "Destroy Entity", "Play Audio", "Emit Signal", "Call Event", "Change Level", "Camera"}; }
QStringList conditionOps() { return {"Equals", "Does not equal", "Greater than", "At least", "Less than", "At most", "Is true", "Is false", "Exists", "Does not exist", "Distance less than", "Distance greater than", "Contains"}; }
QStringList conditionSources() { return {"Game variable", "3D vector", "Scene object", "Flow Graph point"}; }
events::EventTrigger triggerAt(int index) { return static_cast<events::EventTrigger>(index == 0 ? 1 : index == 1 ? 0 : index); }
events::EventCommand commandAt(int index) {
    switch (index) {
    case 0:return events::EventCommand::Message; case 1:return events::EventCommand::SetVariable; case 2:return events::EventCommand::Branch;
    case 3:return events::EventCommand::Wait; case 4:return events::EventCommand::PlayAnimation; case 5:return events::EventCommand::StopAnimation;
    case 6:return events::EventCommand::SetTransform; case 7:return events::EventCommand::SetVisibility; case 8:return events::EventCommand::SetTile;
    case 9:return events::EventCommand::SpawnEntity; case 10:return events::EventCommand::DestroyEntity; case 11:return events::EventCommand::PlayAudio;
    case 12:return events::EventCommand::EmitSignal; case 13:return events::EventCommand::CallEvent; case 14:return events::EventCommand::ChangeLevel;
    default:return events::EventCommand::Camera;
    }
}
int commandComboIndex(events::EventCommand command) {
    for (int i=0;i<16;++i) if (commandAt(i)==command) return i;
    return 0;
}
events::ConditionOp opAt(int index) { return static_cast<events::ConditionOp>(std::clamp(index,0,12)); }
int opIndex(events::ConditionOp op) { return std::clamp(static_cast<int>(op),0,12); }
QDoubleSpinBox* number(QWidget* parent, double low=-1000000.0, double high=1000000.0) {
    auto* widget=new QDoubleSpinBox(parent);
    widget->setRange(low,high); widget->setDecimals(4); widget->setSingleStep(0.1);
    return widget;
}
QString conditionSummary(const events::EventCondition& condition) {
    return QString::fromStdString(events::describeCondition(condition));
}
}

EventDock::EventDock(QWidget* parent) : QWidget(parent) {
    auto* root=new QVBoxLayout(this);
    auto* split=new QSplitter(this); root->addWidget(split,1);

    auto* left=new QWidget(split); auto* leftLayout=new QVBoxLayout(left);
    leftLayout->addWidget(new QLabel("Events",left));
    m_eventList=new QListWidget(left); leftLayout->addWidget(m_eventList,1);
    auto* eventButtons=new QHBoxLayout;
    auto* addEventButton=new QPushButton("+ Event",left); auto* removeEventButton=new QPushButton("Remove",left);
    eventButtons->addWidget(addEventButton); eventButtons->addWidget(removeEventButton); leftLayout->addLayout(eventButtons);

    auto* middle=new QWidget(split); auto* middleLayout=new QVBoxLayout(middle);
    middleLayout->addWidget(new QLabel("Pages — highest matching page wins",middle));
    m_pageList=new QListWidget(middle); middleLayout->addWidget(m_pageList,1);
    auto* pageButtons=new QHBoxLayout; auto* addPageButton=new QPushButton("+ Page",middle); auto* removePageButton=new QPushButton("Remove",middle);
    pageButtons->addWidget(addPageButton); pageButtons->addWidget(removePageButton); middleLayout->addLayout(pageButtons);

    auto* right=new QWidget(split); auto* rightLayout=new QVBoxLayout(right);
    auto* eventForm=new QFormLayout;
    m_eventName=new QLineEdit(right); m_eventEntity=new QLineEdit(right);
    m_eventEntity->setPlaceholderText("0 = any entity; otherwise stable entity ID");
    m_trigger=new QComboBox(right); m_trigger->addItems(triggers());
    m_enabled=new QCheckBox("Enabled",right); m_enabled->setChecked(true);
    eventForm->addRow("Event name",m_eventName); eventForm->addRow("Object / entity ID",m_eventEntity);
    eventForm->addRow("When this happens",m_trigger); eventForm->addRow("",m_enabled);
    rightLayout->addLayout(eventForm);

    auto* pageForm=new QFormLayout;
    m_parallel=new QCheckBox("Keep running in parallel",right); m_autorun=new QCheckBox("Run when level opens",right);
    pageForm->addRow("Page behavior",m_parallel); pageForm->addRow("",m_autorun);
    rightLayout->addLayout(pageForm);

    rightLayout->addWidget(new QLabel("Conditions — all must be true",right));
    m_conditionList=new QListWidget(right); m_conditionList->setMaximumHeight(105); rightLayout->addWidget(m_conditionList);
    auto* conditionForm=new QFormLayout;
    m_conditionSource=new QComboBox(right); m_conditionSource->addItems(conditionSources());
    m_conditionKey=new QLineEdit(right); m_conditionKey->setPlaceholderText("Variable name, vector property, object ID or graph point ID");
    m_conditionOp=new QComboBox(right); m_conditionOp->addItems(conditionOps());
    m_conditionValue=number(right);
    m_conditionText=new QLineEdit(right); m_conditionText->setPlaceholderText("Text to compare / search for");
    conditionForm->addRow("What to check",m_conditionSource); conditionForm->addRow("Name / ID",m_conditionKey);
    conditionForm->addRow("Comparison",m_conditionOp); conditionForm->addRow("Number / distance",m_conditionValue);
    conditionForm->addRow("Text value",m_conditionText);
    rightLayout->addLayout(conditionForm);

    auto* vectorRow=new QWidget(right); auto* vectorLayout=new QHBoxLayout(vectorRow); vectorLayout->setContentsMargins(0,0,0,0);
    vectorLayout->addWidget(new QLabel("Vector target",vectorRow));
    m_conditionX=number(vectorRow); m_conditionY=number(vectorRow); m_conditionZ=number(vectorRow);
    m_conditionX->setPrefix("X "); m_conditionY->setPrefix("Y "); m_conditionZ->setPrefix("Z ");
    vectorLayout->addWidget(m_conditionX); vectorLayout->addWidget(m_conditionY); vectorLayout->addWidget(m_conditionZ);
    rightLayout->addWidget(vectorRow);
    auto* conditionHelp=new QLabel("Tip: For an object, enter its numeric ID. For a Flow Graph point, enter the ID shown by the Condition (Event) node. Vector comparisons use a 3D vector or distance to the target vector.",right);
    conditionHelp->setWordWrap(true); conditionHelp->setStyleSheet("color: palette(mid); font-size: 11px;"); rightLayout->addWidget(conditionHelp);
    auto* conditionButtons=new QHBoxLayout; auto* addConditionButton=new QPushButton("+ Condition",right); auto* removeConditionButton=new QPushButton("Remove",right);
    conditionButtons->addWidget(addConditionButton); conditionButtons->addWidget(removeConditionButton); rightLayout->addLayout(conditionButtons);

    rightLayout->addWidget(new QLabel("Actions — executed in order",right));
    m_commandList=new QListWidget(right); rightLayout->addWidget(m_commandList,1);
    auto* commandButtons=new QHBoxLayout; auto* addCommandButton=new QPushButton("+ Action",right); auto* removeCommandButton=new QPushButton("Remove",right);
    const auto setButtonIcon = [](QPushButton* button, const QString& iconId) {
        if (button == nullptr) return;
        icons::applyButtonIcon(button, iconId, button->text(), 16);
    };
    setButtonIcon(addEventButton, QStringLiteral("event_trigger"));
    setButtonIcon(removeEventButton, QStringLiteral("delete"));
    setButtonIcon(addPageButton, QStringLiteral("scene_sequence"));
    setButtonIcon(removePageButton, QStringLiteral("delete"));
    setButtonIcon(addConditionButton, QStringLiteral("condition_node"));
    setButtonIcon(removeConditionButton, QStringLiteral("delete"));
    setButtonIcon(addCommandButton, QStringLiteral("event_timeline"));
    setButtonIcon(removeCommandButton, QStringLiteral("delete"));
    commandButtons->addWidget(addCommandButton); commandButtons->addWidget(removeCommandButton); rightLayout->addLayout(commandButtons);
    auto* commandForm=new QFormLayout;
    m_commandType=new QComboBox(right); m_commandType->addItems(commands());
    m_commandTarget=new QLineEdit(right); m_commandName=new QLineEdit(right); m_commandText=new QLineEdit(right);
    m_x=number(right);m_y=number(right);m_z=number(right);m_value=number(right);
    commandForm->addRow("Action",m_commandType); commandForm->addRow("Target / entity ID",m_commandTarget);
    commandForm->addRow("Name / variable",m_commandName); commandForm->addRow("Text / signal",m_commandText);
    commandForm->addRow("X",m_x);commandForm->addRow("Y",m_y);commandForm->addRow("Z",m_z);commandForm->addRow("Value",m_value);
    rightLayout->addLayout(commandForm);

    split->setStretchFactor(0,1); split->setStretchFactor(1,1); split->setStretchFactor(2,3);
    connect(addEventButton,&QPushButton::clicked,this,&EventDock::addEvent);
    connect(removeEventButton,&QPushButton::clicked,this,&EventDock::removeEvent);
    connect(addPageButton,&QPushButton::clicked,this,&EventDock::addPage);
    connect(removePageButton,&QPushButton::clicked,this,&EventDock::removePage);
    connect(addConditionButton,&QPushButton::clicked,this,&EventDock::addCondition);
    connect(removeConditionButton,&QPushButton::clicked,this,&EventDock::removeCondition);
    connect(addCommandButton,&QPushButton::clicked,this,&EventDock::addCommand);
    connect(removeCommandButton,&QPushButton::clicked,this,&EventDock::removeCommand);

    connect(m_eventList,&QListWidget::currentRowChanged,this,[this](int) {
        const int index=eventIndex();
        if(index>=0&&index<int(m_events.size())) {
            const auto& event=m_events[static_cast<std::size_t>(index)];
            m_eventName->setText(QString::fromStdString(event.name)); m_eventEntity->setText(QString::number(qulonglong(event.entityId)));
            m_trigger->setCurrentIndex(event.trigger==events::EventTrigger::Auto?1:static_cast<int>(event.trigger));
            m_enabled->setChecked(event.enabled);
        }
        refreshPages();
    });
    connect(m_pageList,&QListWidget::currentRowChanged,this,[this](int) {
        const int e=eventIndex(),p=pageIndex();
        if(e>=0&&p>=0&&p<int(m_events[e].pages.size())) {
            const auto& page=m_events[e].pages[p]; m_parallel->setChecked(page.parallel);m_autorun->setChecked(page.autorun);
        }
        refreshConditions();refreshCommands();
    });
    connect(m_conditionList,&QListWidget::currentRowChanged,this,[this](int) {
        const int e=eventIndex(),p=pageIndex(),c=conditionIndex();
        if(e<0||p<0||c<0||c>=int(m_events[e].pages[p].conditions.size()))return;
        const auto& condition=m_events[e].pages[p].conditions[c];
        m_conditionSource->setCurrentIndex(static_cast<int>(condition.source));
        m_conditionKey->setText(QString::fromStdString(condition.key));m_conditionOp->setCurrentIndex(opIndex(condition.op));
        m_conditionValue->setValue(condition.value);m_conditionText->setText(QString::fromStdString(condition.text));
        m_conditionX->setValue(condition.vectorValue.x);m_conditionY->setValue(condition.vectorValue.y);m_conditionZ->setValue(condition.vectorValue.z);
        if(condition.source==events::ConditionSource::Object&&condition.objectId)m_conditionKey->setText(QString::number(qulonglong(condition.objectId)));
        if(condition.source==events::ConditionSource::FlowGraphPoint&&condition.flowGraphPointId)m_conditionKey->setText(QString::number(qulonglong(condition.flowGraphPointId)));
    });
    connect(m_commandList,&QListWidget::currentRowChanged,this,[this](int) {
        const int e=eventIndex(),p=pageIndex(),c=commandIndex();
        if(e<0||p<0||c<0||c>=int(m_events[e].pages[p].commands.size()))return;
        const auto& command=m_events[e].pages[p].commands[c];
        m_commandType->setCurrentIndex(commandComboIndex(command.type));m_commandTarget->setText(QString::fromStdString(command.target));
        m_commandName->setText(QString::fromStdString(command.name));m_commandText->setText(QString::fromStdString(command.text));
        m_x->setValue(command.x);m_y->setValue(command.y);m_z->setValue(command.z);m_value->setValue(command.value);
    });

    auto changed=[this]() { if(eventIndex()<0)return;syncEvent();syncPage();syncCommand();emit eventsChanged(); };
    connect(m_eventName,&QLineEdit::editingFinished,changed);connect(m_eventEntity,&QLineEdit::editingFinished,changed);
    connect(m_trigger,qOverload<int>(&QComboBox::activated),this,[changed](int){changed();});
    connect(m_enabled,&QCheckBox::toggled,this,[changed](bool){changed();});connect(m_parallel,&QCheckBox::toggled,this,[changed](bool){changed();});
    connect(m_autorun,&QCheckBox::toggled,this,[changed](bool){changed();});
    connect(m_conditionSource,qOverload<int>(&QComboBox::activated),this,[changed](int){changed();});
    connect(m_conditionKey,&QLineEdit::editingFinished,changed);connect(m_conditionOp,qOverload<int>(&QComboBox::activated),this,[changed](int){changed();});
    connect(m_conditionValue,&QDoubleSpinBox::editingFinished,changed);connect(m_conditionText,&QLineEdit::editingFinished,changed);
    for(auto* widget:{m_conditionX,m_conditionY,m_conditionZ,m_x,m_y,m_z,m_value}) connect(widget,&QDoubleSpinBox::editingFinished,changed);
    connect(m_commandType,qOverload<int>(&QComboBox::activated),this,[changed](int){changed();});
    connect(m_commandTarget,&QLineEdit::editingFinished,changed);connect(m_commandName,&QLineEdit::editingFinished,changed);connect(m_commandText,&QLineEdit::editingFinished,changed);

    addEvent();
}

void EventDock::setEvents(const std::vector<events::LevelEvent>& events) { m_events=events;refreshEvents(); }
int EventDock::eventIndex() const { return m_eventList->currentRow(); }
int EventDock::pageIndex() const { return m_pageList->currentRow(); }
int EventDock::conditionIndex() const { return m_conditionList->currentRow(); }
int EventDock::commandIndex() const { return m_commandList->currentRow(); }

void EventDock::refreshEvents() {
    m_eventList->clear();
    for (const auto& event : m_events) {
        auto* item = new QListWidgetItem(icons::get(QStringLiteral("event_trigger")), QString::fromStdString(event.name), m_eventList);
        item->setToolTip(QStringLiteral("Event: %1").arg(QString::fromStdString(event.name)));
    }
    if(!m_events.empty())m_eventList->setCurrentRow(0);else{m_pageList->clear();m_conditionList->clear();m_commandList->clear();}
}
void EventDock::refreshPages() {
    m_pageList->clear();const int e=eventIndex();if(e<0||e>=int(m_events.size()))return;
    const auto& pages=m_events[e].pages;
    for (std::size_t i = 0; i < pages.size(); ++i) {
        auto* item = new QListWidgetItem(icons::get(QStringLiteral("scene_sequence")),
            QString("Page %1 — %2 actions / %3 conditions").arg(i+1).arg(pages[i].commands.size()).arg(pages[i].conditions.size()), m_pageList);
    }
    if(!pages.empty())m_pageList->setCurrentRow(static_cast<int>(pages.size()-1));
}
void EventDock::refreshConditions() {
    m_conditionList->clear();const int e=eventIndex(),p=pageIndex();if(e<0||p<0)return;
    const auto& conditions=m_events[e].pages[p].conditions;
    for (std::size_t i = 0; i < conditions.size(); ++i) {
        auto* item = new QListWidgetItem(icons::get(QStringLiteral("condition_node")),
            QString("%1. %2").arg(i+1).arg(conditionSummary(conditions[i])), m_conditionList);
    }
    if(!conditions.empty())m_conditionList->setCurrentRow(0);else{m_conditionKey->clear();m_conditionText->clear();m_conditionValue->setValue(0);}
}
void EventDock::refreshCommands() {
    m_commandList->clear();const int e=eventIndex(),p=pageIndex();if(e<0||p<0)return;
    const auto& commandsList=m_events[e].pages[p].commands;
    for (std::size_t i = 0; i < commandsList.size(); ++i) {
        auto* item = new QListWidgetItem(icons::get(QStringLiteral("event_timeline")),
            QString("%1. %2 — %3").arg(i+1).arg(commands().value(commandComboIndex(commandsList[i].type))).arg(QString::fromStdString(commandsList[i].name)), m_commandList);
    }
    if(!commandsList.empty())m_commandList->setCurrentRow(0);
}
void EventDock::syncEvent() {
    const int i=eventIndex();if(i<0||i>=int(m_events.size()))return;auto& event=m_events[i];
    event.name=m_eventName->text().toStdString();bool ok=false;const auto entity=m_eventEntity->text().toULongLong(&ok);if(ok)event.entityId=entity;
    event.trigger=triggerAt(m_trigger->currentIndex());event.enabled=m_enabled->isChecked();
    if(m_eventList->item(i))m_eventList->item(i)->setText(m_eventName->text());
}
void EventDock::syncPage() {
    const int e=eventIndex(),p=pageIndex(),c=conditionIndex();if(e<0||p<0||p>=int(m_events[e].pages.size()))return;
    auto& page=m_events[e].pages[p];page.parallel=m_parallel->isChecked();page.autorun=m_autorun->isChecked();
    if(c<0||c>=int(page.conditions.size()))return;
    auto& condition=page.conditions[c];
    condition.source=static_cast<events::ConditionSource>(std::clamp(m_conditionSource->currentIndex(),0,3));
    condition.key=m_conditionKey->text().toStdString();condition.op=opAt(m_conditionOp->currentIndex());
    condition.value=m_conditionValue->value();condition.text=m_conditionText->text().toStdString();
    condition.vectorValue={float(m_conditionX->value()),float(m_conditionY->value()),float(m_conditionZ->value())};
    bool ok=false;const auto id=m_conditionKey->text().toULongLong(&ok);
    condition.objectId=condition.source==events::ConditionSource::Object&&ok?id:0;
    condition.flowGraphPointId=condition.source==events::ConditionSource::FlowGraphPoint&&ok?id:0;
    if(m_conditionList->item(c))m_conditionList->item(c)->setText(QString("%1. %2").arg(c+1).arg(conditionSummary(condition)));
}
void EventDock::syncCommand() {
    const int e=eventIndex(),p=pageIndex(),c=commandIndex();if(e<0||p<0||c<0||c>=int(m_events[e].pages[p].commands.size()))return;
    auto& command=m_events[e].pages[p].commands[c];command.type=commandAt(m_commandType->currentIndex());
    command.target=m_commandTarget->text().toStdString();command.name=m_commandName->text().toStdString();command.text=m_commandText->text().toStdString();
    command.x=m_x->value();command.y=m_y->value();command.z=m_z->value();command.value=m_value->value();
}
void EventDock::addEvent() {
    events::LevelEvent event;event.id=1;for(const auto& existing:m_events)event.id=std::max(event.id,existing.id+1);
    event.name="New Event";event.pages.push_back({});m_events.push_back(std::move(event));refreshEvents();emit eventsChanged();
}
void EventDock::removeEvent() { const int i=eventIndex();if(i<0)return;m_events.erase(m_events.begin()+i);refreshEvents();emit eventsChanged(); }
void EventDock::addPage() { const int i=eventIndex();if(i<0)return;m_events[i].pages.push_back({});refreshPages();emit eventsChanged(); }
void EventDock::removePage() { const int i=eventIndex(),p=pageIndex();if(i<0||p<0)return;auto& pages=m_events[i].pages;if(pages.size()<=1)return;pages.erase(pages.begin()+p);refreshPages();emit eventsChanged(); }
void EventDock::addCondition() { const int i=eventIndex(),p=pageIndex();if(i<0||p<0)return;events::EventCondition c;c.key="new_variable";c.op=events::ConditionOp::IsTrue;m_events[i].pages[p].conditions.push_back(c);refreshConditions();m_conditionList->setCurrentRow(static_cast<int>(m_events[i].pages[p].conditions.size()-1));emit eventsChanged(); }
void EventDock::removeCondition() { const int i=eventIndex(),p=pageIndex(),c=conditionIndex();if(i<0||p<0||c<0)return;auto& conditions=m_events[i].pages[p].conditions;conditions.erase(conditions.begin()+c);refreshConditions();emit eventsChanged(); }
void EventDock::addCommand() { const int i=eventIndex(),p=pageIndex();if(i<0||p<0)return;events::EventCommandData command;command.type=events::EventCommand::Message;command.text="Hello";m_events[i].pages[p].commands.push_back(command);refreshCommands();emit eventsChanged(); }
void EventDock::removeCommand() { const int i=eventIndex(),p=pageIndex(),c=commandIndex();if(i<0||p<0||c<0)return;auto& commandsList=m_events[i].pages[p].commands;commandsList.erase(commandsList.begin()+c);refreshCommands();emit eventsChanged(); }

} // namespace irrcry::editor
