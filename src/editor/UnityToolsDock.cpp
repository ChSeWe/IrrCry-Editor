#include "editor/UnityToolsDock.h"
#include "core/CVarSystem.h"
#include "core/Logger.h"
#include "core/UnityWorkflowSystem.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>

namespace irrcry::editor {

UnityToolsDock::UnityToolsDock(engine::IrrlichtSceneService* sceneService, QWidget* parent)
    : QWidget(parent)
    , m_sceneService(sceneService) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);

    m_tabs = new QTabWidget(this);
    root->addWidget(m_tabs);
    auto* tabs = m_tabs;

    // --- Tab 1: UPM Packages, Git URL, Scoped Registry & Addressables ---
    {
        auto* page = new QWidget(tabs);
        page->setObjectName(QStringLiteral("unity.packageManager"));
        auto* vl = new QVBoxLayout(page);

        m_pkgList = new QListWidget(page);
        connect(m_pkgList, &QListWidget::itemDoubleClicked, this, &UnityToolsDock::onPackageItemClicked);
        vl->addWidget(m_pkgList, 1);

        auto* hint = new QLabel(QStringLiteral("Double-click package to toggle Install/Remove (.asmdef modular builds active)."), page);
        hint->setObjectName(QStringLiteral("MutedHintLabel"));
        vl->addWidget(hint);

        auto* gitRow = new QHBoxLayout();
        m_gitIdEdit = new QLineEdit(page);
        m_gitIdEdit->setPlaceholderText(QStringLiteral("com.studio.custom2d"));
        m_gitUrlEdit = new QLineEdit(page);
        m_gitUrlEdit->setPlaceholderText(QStringLiteral("https://github.com/org/pkg.git"));
        auto* addGitBtn = new QPushButton(QStringLiteral("+ Git Pkg"), page);
        connect(addGitBtn, &QPushButton::clicked, this, &UnityToolsDock::onAddGitPackageClicked);
        gitRow->addWidget(m_gitIdEdit);
        gitRow->addWidget(m_gitUrlEdit, 1);
        gitRow->addWidget(addGitBtn);
        vl->addLayout(gitRow);

        tabs->addTab(page, QStringLiteral("UPM & Addressables"));
    }

    // --- Tab 2: ScriptableObjects & Prefab Variants ---
    {
        auto* page = new QWidget(tabs);
        auto* vl = new QVBoxLayout(page);

        auto* soGroup = new QGroupBox(QStringLiteral("ScriptableObject Data Assets"), page);soGroup->setObjectName(QStringLiteral("unity.scriptableObjects"));
        auto* soLayout = new QVBoxLayout(soGroup);
        m_soCombo = new QComboBox(soGroup);
        connect(m_soCombo, &QComboBox::currentIndexChanged, this, &UnityToolsDock::onSoSelectionChanged);
        m_soFieldsList = new QListWidget(soGroup);
        m_soFieldsList->setMaximumHeight(110);
        soLayout->addWidget(m_soCombo);
        soLayout->addWidget(m_soFieldsList);
        vl->addWidget(soGroup);

        auto* varGroup = new QGroupBox(QStringLiteral("Prefab Variants (Overrides without Breaking Base)"), page);varGroup->setObjectName(QStringLiteral("unity.prefabVariants"));
        auto* varLayout = new QVBoxLayout(varGroup);
        m_variantsList = new QListWidget(varGroup);
        varLayout->addWidget(m_variantsList, 1);

        auto* addRow = new QHBoxLayout();
        m_variantNameEdit = new QLineEdit(varGroup);
        m_variantNameEdit->setPlaceholderText(QStringLiteral("BossGuard_GoldVariant"));
        auto* addVarBtn = new QPushButton(QStringLiteral("+ Variant"), varGroup);
        connect(addVarBtn, &QPushButton::clicked, this, &UnityToolsDock::onAddVariantClicked);
        addRow->addWidget(m_variantNameEdit, 1);
        addRow->addWidget(addVarBtn);
        varLayout->addLayout(addRow);
        vl->addWidget(varGroup, 1);

        tabs->addTab(page, QStringLiteral("SO & Variants"));
    }

    // --- Tab 3: Animator Controller & Multi-Frame Coroutines ---
    {
        auto* page = new QWidget(tabs);
        auto* vl = new QVBoxLayout(page);

        auto* animGroup = new QGroupBox(QStringLiteral("Animator Controller (Player2D_AC | AnyState)"), page);animGroup->setObjectName(QStringLiteral("unity.animator"));
        auto* form = new QFormLayout(animGroup);

        m_animStateLabel = new QLabel(QStringLiteral("Idle"), animGroup);
        m_animStateLabel->setStyleSheet(QStringLiteral("font-weight: bold; color: #f6b43e;"));
        m_animSpeedSpin = new QDoubleSpinBox(animGroup);
        m_animSpeedSpin->setRange(0.0, 500.0);
        m_animGroundSpin = new QDoubleSpinBox(animGroup);
        m_animGroundSpin->setRange(0.0, 1.0);
        m_animGroundSpin->setValue(1.0);
        m_animGroundSpin->setSingleStep(0.5);

        connect(m_animSpeedSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &UnityToolsDock::onAnimatorParamChanged);
        connect(m_animGroundSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &UnityToolsDock::onAnimatorParamChanged);

        auto* jumpTrigBtn = new QPushButton(QStringLiteral("Fire Trigger: JumpTrigger (AnyState)"), animGroup);
        connect(jumpTrigBtn, &QPushButton::clicked, this, &UnityToolsDock::onAnimatorTriggerClicked);

        form->addRow(QStringLiteral("Active State:"), m_animStateLabel);
        form->addRow(QStringLiteral("Float 'Speed':"), m_animSpeedSpin);
        form->addRow(QStringLiteral("Float 'OnGround':"), m_animGroundSpin);
        form->addRow(jumpTrigBtn);
        vl->addWidget(animGroup);

        auto* corGroup = new QGroupBox(QStringLiteral("Multi-Frame Coroutine Scheduler"), page);corGroup->setObjectName(QStringLiteral("unity.coroutines"));
        auto* corLayout = new QHBoxLayout(corGroup);
        m_coroutineStatusLabel = new QLabel(QStringLiteral("Active Coroutines: 0"), corGroup);
        auto* testCorBtn = new QPushButton(QStringLiteral("Start 1.5s Coroutine"), corGroup);
        connect(testCorBtn, &QPushButton::clicked, this, &UnityToolsDock::onStartCoroutineClicked);
        corLayout->addWidget(m_coroutineStatusLabel, 1);
        corLayout->addWidget(testCorBtn);
        vl->addWidget(corGroup);
        vl->addStretch(1);

        tabs->addTab(page, QStringLiteral("Animator & Coroutines"));
    }

    // --- Tab 4: Enter Play Mode Settings & Multi-Platform Build Targets ---
    {
        auto* page = new QWidget(tabs);
        auto* vl = new QVBoxLayout(page);

        auto* playGroup = new QGroupBox(QStringLiteral("Enter Play Mode Options (Fast Iteration)"), page);playGroup->setObjectName(QStringLiteral("unity.playMode"));
        auto* playLayout = new QVBoxLayout(playGroup);
        m_noDomainReloadCheck = new QCheckBox(QStringLiteral("Disable Domain Reload (ed_fastPlayNoDomainReload)"), playGroup);
        m_noSceneReloadCheck = new QCheckBox(QStringLiteral("Disable Scene Reload (ed_fastPlayNoSceneReload)"), playGroup);
        m_noDomainReloadCheck->setChecked(core::CVarSystem::instance().getBool("ed_fastPlayNoDomainReload", false));
        m_noSceneReloadCheck->setChecked(core::CVarSystem::instance().getBool("ed_fastPlayNoSceneReload", false));
        connect(m_noDomainReloadCheck, &QCheckBox::toggled, this, [](bool on) {
            core::CVarSystem::instance().setBool("ed_fastPlayNoDomainReload", on);
        });
        connect(m_noSceneReloadCheck, &QCheckBox::toggled, this, [](bool on) {
            core::CVarSystem::instance().setBool("ed_fastPlayNoSceneReload", on);
        });
        playLayout->addWidget(m_noDomainReloadCheck);
        playLayout->addWidget(m_noSceneReloadCheck);
        vl->addWidget(playGroup);

        auto* buildGroup = new QGroupBox(QStringLiteral("Build Profile & Target Platform"), page);buildGroup->setObjectName(QStringLiteral("unity.buildProfile"));
        auto* bl = new QVBoxLayout(buildGroup);
        m_buildTargetCombo = new QComboBox(buildGroup);
        m_buildTargetCombo->addItems({
            QStringLiteral("Windows x64 (Standalone)"),
            QStringLiteral("WebGL (WASM)"),
            QStringLiteral("Android (ARM64 Vulkan)"),
            QStringLiteral("iOS (Metal)"),
            QStringLiteral("Console (Target SDK)")
        });
        connect(m_buildTargetCombo, &QComboBox::currentTextChanged, this, [](const QString& txt) {
            core::UnityWorkflowManager::instance().setActiveBuildTarget(txt.toStdString());
            core::Logger::instance().info("Unity Build Target switched to: " + txt.toStdString());
        });
        bl->addWidget(m_buildTargetCombo);

        auto* cloudBtn = new QPushButton(QStringLiteral("Prepare Addressables & Build Manifest"), buildGroup);
        connect(cloudBtn, &QPushButton::clicked, this, []() {
            const auto& target = core::UnityWorkflowManager::instance().activeBuildTarget();
            core::Logger::instance().info("[Unity Cloud Build] Addressables bundle catalog prepared for " + target);
        });
        bl->addWidget(cloudBtn);
        vl->addWidget(buildGroup);
        vl->addStretch(1);

        tabs->addTab(page, QStringLiteral("Play Mode & Build"));
    }

    connect(&m_refreshTimer, &QTimer::timeout, this, [this]() {
        auto& mgr = core::UnityWorkflowManager::instance();
        if (m_animStateLabel != nullptr) {
            if (const auto* ac = mgr.findAnimator("Player2D_AC")) {
                m_animStateLabel->setText(QString::fromStdString(ac->currentState));
            }
        }
        if (m_coroutineStatusLabel != nullptr) {
            m_coroutineStatusLabel->setText(
                QStringLiteral("Active Coroutines: %1").arg(mgr.coroutines().activeCount())
            );
        }
    });
    m_refreshTimer.start(200);

    refreshAll();
}

UnityToolsDock::~UnityToolsDock() {
    m_refreshTimer.stop();
}

bool UnityToolsDock::focusTool(const QString& toolId) {
    if (!m_tabs || toolId.isEmpty()) return false;
    if (auto* target = findChild<QWidget*>(toolId)) {
        QWidget* page = target;
        while (page && m_tabs->indexOf(page) < 0) page = page->parentWidget();
        if (page) m_tabs->setCurrentWidget(page);
        target->setFocusPolicy(Qt::StrongFocus);
        target->setFocus(Qt::OtherFocusReason);
        return true;
    }
    return false;
}

bool UnityToolsDock::activateToolPage(const QString& pageName) {
    if (!m_tabs) return false;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (m_tabs->tabText(i).compare(pageName, Qt::CaseInsensitive) == 0) {
            m_tabs->setCurrentIndex(i);
            return true;
        }
    }
    return false;
}

void UnityToolsDock::refreshAll() {
    if (m_pkgList == nullptr || m_soCombo == nullptr || m_variantsList == nullptr) return;
    const auto& mgr = core::UnityWorkflowManager::instance();

    m_pkgList->clear();
    for (const auto& p : mgr.packages()) {
        const char* srcStr = "Registry";
        if (p.source == core::UnityPackageSource::GitUrl) srcStr = "GitURL";
        else if (p.source == core::UnityPackageSource::ScopedRegistry) srcStr = "Scoped";
        else if (p.source == core::UnityPackageSource::AddressablesBundle) srcStr = "Addressables";

        m_pkgList->addItem(QStringLiteral("[%1] %2 v%3 (%4) - %5")
            .arg(p.installed ? QStringLiteral("ON") : QStringLiteral("OFF"))
            .arg(QString::fromStdString(p.displayName))
            .arg(QString::fromStdString(p.version))
            .arg(QString::fromUtf8(srcStr))
            .arg(QString::fromStdString(p.id)));
    }

    {
        QSignalBlocker blocker(m_soCombo);
        m_soCombo->clear();
        for (const auto& so : core::UnityWorkflowManager::instance().scriptableObjects()) {
            m_soCombo->addItem(QString::fromStdString(so.assetName + " (" + so.classType + ")"),
                               QString::fromStdString(so.assetName));
        }
    }
    onSoSelectionChanged(m_soCombo->currentIndex());

    m_variantsList->clear();
    for (const auto& v : mgr.prefabVariants()) {
        m_variantsList->addItem(QStringLiteral("%1 -> Base: %2 (%3 overrides)")
            .arg(QString::fromStdString(v.variantName))
            .arg(QString::fromStdString(v.basePrefabPath))
            .arg(v.propertyOverrides.size()));
    }
}

void UnityToolsDock::onAddGitPackageClicked() {
    if (m_gitIdEdit == nullptr || m_gitUrlEdit == nullptr) return;
    const std::string id = m_gitIdEdit->text().trimmed().toStdString();
    const std::string url = m_gitUrlEdit->text().trimmed().toStdString();
    if (id.empty() || url.empty()) return;

    core::UnityWorkflowManager::instance().addPackage({
        id, id, "1.0.0-git", url, core::UnityPackageSource::GitUrl, true
    });
    m_gitIdEdit->clear();
    m_gitUrlEdit->clear();
    refreshAll();
}

void UnityToolsDock::onPackageItemClicked() {
    if (m_pkgList == nullptr) return;
    const int row = m_pkgList->currentRow();
    const auto& pkgs = core::UnityWorkflowManager::instance().packages();
    if (row >= 0 && static_cast<std::size_t>(row) < pkgs.size()) {
        core::UnityWorkflowManager::instance().togglePackageInstalled(pkgs[static_cast<std::size_t>(row)].id);
        refreshAll();
    }
}

void UnityToolsDock::onSoSelectionChanged(int index) {
    if (m_soFieldsList == nullptr || m_soCombo == nullptr) return;
    m_soFieldsList->clear();
    if (index < 0) return;
    const QVariant itemData = m_soCombo->itemData(index);
    if (!itemData.isValid()) return;
    const std::string assetName = itemData.toString().toStdString();
    if (const auto* so = core::UnityWorkflowManager::instance().findScriptableObject(assetName)) {
        for (const auto& f : so->fields) {
            m_soFieldsList->addItem(QStringLiteral("%1 (%2) = %3")
                .arg(QString::fromStdString(f.key))
                .arg(QString::fromStdString(f.typeName))
                .arg(QString::fromStdString(f.value)));
        }
    }
}

void UnityToolsDock::onAddVariantClicked() {
    if (m_variantNameEdit == nullptr) return;
    const std::string name = m_variantNameEdit->text().trimmed().toStdString();
    if (name.empty()) return;
    core::UnityWorkflowManager::instance().registerPrefabVariant({
        name,
        "assets/prefabs/BaseUnit.tscn",
        {{"speed", "290.0"}, {"modulate", "255,215,90,255"}}
    });
    m_variantNameEdit->clear();
    refreshAll();
}

void UnityToolsDock::onAnimatorParamChanged() {
    if (m_animSpeedSpin == nullptr || m_animGroundSpin == nullptr || m_animStateLabel == nullptr) return;
    if (auto* ac = core::UnityWorkflowManager::instance().findAnimator("Player2D_AC")) {
        ac->setFloat("Speed", static_cast<float>(m_animSpeedSpin->value()));
        ac->setFloat("OnGround", static_cast<float>(m_animGroundSpin->value()));
        m_animStateLabel->setText(QString::fromStdString(ac->evaluate(0.016f)));
    }
}

void UnityToolsDock::onAnimatorTriggerClicked() {
    if (m_animStateLabel == nullptr) return;
    if (auto* ac = core::UnityWorkflowManager::instance().findAnimator("Player2D_AC")) {
        ac->setTrigger("JumpTrigger");
        m_animStateLabel->setText(QString::fromStdString(ac->evaluate(0.016f)));
    }
}

void UnityToolsDock::onStartCoroutineClicked() {
    core::UnityWorkflowManager::instance().coroutines().startCoroutine(
        "TestWaitCoroutine",
        1.5f,
        []() {
            core::Logger::instance().info("[Unity Coroutine] WaitForSeconds(1.5f) resumed!");
        }
    );
}

} // namespace irrcry::editor
