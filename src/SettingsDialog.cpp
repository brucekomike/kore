#include "SettingsDialog.h"
#include "AppSettings.h"
#include "GitConfigManager.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSpinBox>
#include <QVBoxLayout>

SettingsDialog::SettingsDialog(AppSettings *settings, const QString &workspaceRoot, QWidget *parent)
    : QDialog(parent)
    , m_settings(settings)
    , m_workspaceRoot(workspaceRoot)
{
    setWindowTitle(tr("kore Settings"));
    new QShortcut(QKeySequence::Close, this, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout();

    auto *workspaceRow = new QHBoxLayout();
    m_workspaceEdit = new QLineEdit(m_settings->workspaceOverride(), this);
    m_workspaceEdit->setPlaceholderText(tr("Auto-detect (~/Workspace or ~/Projects)"));
    auto *browseButton = new QPushButton(tr("Browse..."), this);
    connect(browseButton, &QPushButton::clicked, this, &SettingsDialog::browseWorkspace);
    workspaceRow->addWidget(m_workspaceEdit);
    workspaceRow->addWidget(browseButton);
    form->addRow(tr("Workspace folder:"), workspaceRow);

    m_scanDepthSpin = new QSpinBox(this);
    m_scanDepthSpin->setRange(1, 10);
    m_scanDepthSpin->setValue(m_settings->scanDepth());
    m_scanDepthSpin->setToolTip(tr("Maximum directory depth to search for Git repositories (default: 3)"));
    form->addRow(tr("Max scan depth:"), m_scanDepthSpin);

    m_ideEdit = new QLineEdit(m_settings->ideCommand(), this);
    m_ideEdit->setPlaceholderText(tr("e.g. code %1"));
    auto *ideRow = new QHBoxLayout();
    ideRow->addWidget(m_ideEdit);
    auto *detectIdeButton = new QPushButton(tr("Auto-detect"), this);
    connect(detectIdeButton, &QPushButton::clicked, this, &SettingsDialog::detectIde);
    ideRow->addWidget(detectIdeButton);
    form->addRow(tr("IDE command template:"), ideRow);

    m_terminalEdit = new QLineEdit(m_settings->terminalCommand(), this);
    m_terminalEdit->setPlaceholderText(tr("e.g. open -a Terminal %1"));
    auto *terminalRow = new QHBoxLayout();
    terminalRow->addWidget(m_terminalEdit);
    auto *detectTerminalButton = new QPushButton(tr("Auto-detect"), this);
    connect(detectTerminalButton, &QPushButton::clicked, this, &SettingsDialog::detectTerminal);
    terminalRow->addWidget(detectTerminalButton);
    form->addRow(tr("CLI command template:"), terminalRow);

    m_openCodeEdit = new QLineEdit(m_settings->openCodeCommand(), this);
    m_openCodeEdit->setPlaceholderText(tr("e.g. opencode %1"));
    auto *agentIdeRow = new QHBoxLayout();
    agentIdeRow->addWidget(m_openCodeEdit);
    auto *detectAgentIdeButton = new QPushButton(tr("Auto-detect"), this);
    connect(detectAgentIdeButton, &QPushButton::clicked, this, &SettingsDialog::detectAgentIde);
    agentIdeRow->addWidget(detectAgentIdeButton);
    form->addRow(tr("Agent IDE command template:"), agentIdeRow);

    layout->addLayout(form);
    layout->addWidget(new QLabel(tr("Use %1 as a placeholder for the project path; it is automatically shell-quoted, so do not add your own quotes around it.").arg(QStringLiteral("%1")), this));

    // Game-style navigation keybindings
    auto *navGroup = new QGroupBox(tr("Game-Style Keyboard Navigation"), this);
    auto *navLayout = new QVBoxLayout(navGroup);
    auto *navGrid = new QGridLayout();
    const NavigationKeybindings kb = m_settings->navigationKeybindings();

    auto makeKeyEdit = [this](const QKeySequence &seq) {
        auto *edit = new QKeySequenceEdit(seq, this);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        edit->setMaximumSequenceLength(1);
#endif
        return edit;
    };

    m_keyPaneGroups = makeKeyEdit(kb.paneGroups);
    m_keyPaneProjects = makeKeyEdit(kb.paneProjects);
    m_keyMoveUp = makeKeyEdit(kb.moveUp);
    m_keyMoveDown = makeKeyEdit(kb.moveDown);
    m_keyPrevAction = makeKeyEdit(kb.prevAction);
    m_keyNextAction = makeKeyEdit(kb.nextAction);
    m_keyConfirm = makeKeyEdit(kb.confirm);
    m_keyPrevGroup = makeKeyEdit(kb.prevGroup);
    m_keyNextGroup = makeKeyEdit(kb.nextGroup);

    navGrid->addWidget(new QLabel(tr("Focus Groups:"), this), 0, 0);
    navGrid->addWidget(m_keyPaneGroups, 0, 1);
    navGrid->addWidget(new QLabel(tr("Focus Projects:"), this), 0, 2);
    navGrid->addWidget(m_keyPaneProjects, 0, 3);

    navGrid->addWidget(new QLabel(tr("Move Up:"), this), 1, 0);
    navGrid->addWidget(m_keyMoveUp, 1, 1);
    navGrid->addWidget(new QLabel(tr("Move Down:"), this), 1, 2);
    navGrid->addWidget(m_keyMoveDown, 1, 3);

    navGrid->addWidget(new QLabel(tr("Prev Action:"), this), 2, 0);
    navGrid->addWidget(m_keyPrevAction, 2, 1);
    navGrid->addWidget(new QLabel(tr("Next Action:"), this), 2, 2);
    navGrid->addWidget(m_keyNextAction, 2, 3);

    navGrid->addWidget(new QLabel(tr("Prev Group:"), this), 3, 0);
    navGrid->addWidget(m_keyPrevGroup, 3, 1);
    navGrid->addWidget(new QLabel(tr("Next Group:"), this), 3, 2);
    navGrid->addWidget(m_keyNextGroup, 3, 3);

    navGrid->addWidget(new QLabel(tr("Open / Confirm:"), this), 4, 0);
    navGrid->addWidget(m_keyConfirm, 4, 1);

    auto *resetNavBtn = new QPushButton(tr("Reset Defaults"), this);
    connect(resetNavBtn, &QPushButton::clicked, this, &SettingsDialog::resetNavigationDefaults);
    navGrid->addWidget(resetNavBtn, 4, 2, 1, 2);

    navLayout->addLayout(navGrid);
    layout->addWidget(navGroup);

    // Global .gitignore preset
    auto *gitIgnoreGroup = new QGroupBox(tr("Global Git Ignore"), this);
    auto *gitIgnoreLayout = new QHBoxLayout(gitIgnoreGroup);
    const QString currentExcludes = GitConfigManager::currentGlobalExcludesFile();
    m_globalGitignoreLabel = new QLabel(
        currentExcludes.isEmpty()
            ? tr("core.excludesfile: not set (default target: %1)").arg(GitConfigManager::defaultGlobalGitignorePath())
            : tr("core.excludesfile: %1").arg(currentExcludes),
        gitIgnoreGroup);
    m_globalGitignoreLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *applyPresetBtn = new QPushButton(tr("Apply Preset (~/.gitignore)"), gitIgnoreGroup);
    connect(applyPresetBtn, &QPushButton::clicked, this, &SettingsDialog::applyGlobalGitignorePreset);
    gitIgnoreLayout->addWidget(m_globalGitignoreLabel, 1);
    gitIgnoreLayout->addWidget(applyPresetBtn);
    layout->addWidget(gitIgnoreGroup);

    // Workspace skip config (.config/.workspace-clean.conf)
    if (!m_workspaceRoot.trimmed().isEmpty()) {
        auto *skipGroup = new QGroupBox(
            tr("Workspace Skip Config (%1)").arg(GitConfigManager::workspaceCleanConfigPath(m_workspaceRoot)),
            this);
        auto *skipLayout = new QVBoxLayout(skipGroup);
        skipLayout->addWidget(new QLabel(tr("Lines: 'skip-repo <pattern>' or 'skip-branch-review <pattern>' (relative to workspace root)."), skipGroup));
        m_skipConfigEdit = new QPlainTextEdit(skipGroup);
        m_skipConfigEdit->setPlainText(GitConfigManager::readWorkspaceCleanConfigText(m_workspaceRoot));
        m_skipConfigEdit->setMaximumHeight(110);
        connect(m_skipConfigEdit, &QPlainTextEdit::textChanged, this, [this]() {
            m_skipConfigDirty = true;
        });
        skipLayout->addWidget(m_skipConfigEdit);
        layout->addWidget(skipGroup);
    }

    auto *clearHistoryButton = new QPushButton(tr("Clear Recent History"), this);
    connect(clearHistoryButton, &QPushButton::clicked, this, &SettingsDialog::clearRecentHistory);
    layout->addWidget(clearHistoryButton);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::save);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void SettingsDialog::browseWorkspace()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Select Workspace Folder"), m_workspaceEdit->text());
    if (!dir.isEmpty()) {
        m_workspaceEdit->setText(dir);
    }
}

void SettingsDialog::detectIde()
{
    bool accepted = false;
    const QString choice = QInputDialog::getItem(this, tr("Choose IDE"),
                                                  tr("Detected IDE command template:"),
                                                  AppSettings::detectedIdeCommands(), 0, false, &accepted);
    if (accepted && !choice.isEmpty()) {
        m_ideEdit->setText(choice);
    }
}

void SettingsDialog::detectTerminal()
{
    bool accepted = false;
    const QString choice = QInputDialog::getItem(this, tr("Choose CLI"),
                                                  tr("Detected CLI command template:"),
                                                  AppSettings::detectedTerminalCommands(), 0, false, &accepted);
    if (accepted && !choice.isEmpty()) {
        m_terminalEdit->setText(choice);
    }
}

void SettingsDialog::detectAgentIde()
{
    bool accepted = false;
    const QString choice = QInputDialog::getItem(this, tr("Choose Agent IDE"),
                                                  tr("Detected Agent IDE command template:"),
                                                  AppSettings::detectedAgentIdeCommands(), 0, false, &accepted);
    if (accepted && !choice.isEmpty()) {
        m_openCodeEdit->setText(choice);
    }
}

void SettingsDialog::applyGlobalGitignorePreset()
{
    const QString target = GitConfigManager::defaultGlobalGitignorePath();
    QString err;
    if (!GitConfigManager::applyGlobalGitignorePreset(target, &err)) {
        QMessageBox::warning(this, tr("Global .gitignore"), err);
        return;
    }
    m_globalGitignoreLabel->setText(tr("core.excludesfile: %1").arg(target));
    QMessageBox::information(this, tr("Global .gitignore"),
                             tr("Applied preset (macOS .DS_Store, Windows Thumbs.db, Linux *~, editor swap files) to:\n%1\n\nand set git config --global core.excludesfile.").arg(target));
}

void SettingsDialog::clearRecentHistory()
{
    if (QMessageBox::question(this, tr("Clear Recent History"),
                              tr("Remove all recently opened projects?"),
                              QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
        m_settings->clearRecentProjects();
    }
}

void SettingsDialog::resetNavigationDefaults()
{
    NavigationKeybindings defaults;
    m_keyPaneGroups->setKeySequence(defaults.paneGroups);
    m_keyPaneProjects->setKeySequence(defaults.paneProjects);
    m_keyMoveUp->setKeySequence(defaults.moveUp);
    m_keyMoveDown->setKeySequence(defaults.moveDown);
    m_keyPrevAction->setKeySequence(defaults.prevAction);
    m_keyNextAction->setKeySequence(defaults.nextAction);
    m_keyConfirm->setKeySequence(defaults.confirm);
    m_keyPrevGroup->setKeySequence(defaults.prevGroup);
    m_keyNextGroup->setKeySequence(defaults.nextGroup);
}

void SettingsDialog::save()
{
    m_settings->setWorkspaceOverride(m_workspaceEdit->text());
    m_settings->setScanDepth(m_scanDepthSpin->value());
    m_settings->setIdeCommand(m_ideEdit->text());
    m_settings->setTerminalCommand(m_terminalEdit->text());
    m_settings->setOpenCodeCommand(m_openCodeEdit->text());

    NavigationKeybindings kb;
    kb.paneGroups = m_keyPaneGroups->keySequence();
    kb.paneProjects = m_keyPaneProjects->keySequence();
    kb.moveUp = m_keyMoveUp->keySequence();
    kb.moveDown = m_keyMoveDown->keySequence();
    kb.prevAction = m_keyPrevAction->keySequence();
    kb.nextAction = m_keyNextAction->keySequence();
    kb.confirm = m_keyConfirm->keySequence();
    kb.prevGroup = m_keyPrevGroup->keySequence();
    kb.nextGroup = m_keyNextGroup->keySequence();
    m_settings->setNavigationKeybindings(kb);

    if (m_skipConfigEdit && m_skipConfigDirty && !m_workspaceRoot.trimmed().isEmpty()) {
        QString err;
        if (!GitConfigManager::writeWorkspaceCleanConfigText(m_workspaceRoot, m_skipConfigEdit->toPlainText(), &err)) {
            QMessageBox::warning(this, tr("Skip Config Error"), err);
            return;
        }
    }

    accept();
}
