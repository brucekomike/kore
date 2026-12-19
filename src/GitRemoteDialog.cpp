#include "GitRemoteDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QShortcut>
#include <QTreeWidget>
#include <QVBoxLayout>

GitRemoteDialog::GitRemoteDialog(const QString &workspaceRoot, const ProjectInfo &project, QWidget *parent)
    : QDialog(parent)
    , m_workspaceRoot(workspaceRoot)
    , m_project(project)
{
    setWindowTitle(tr("Git Remote & Push — %1").arg(project.name));
    resize(680, 560);
    new QShortcut(QKeySequence::Close, this, this, &QDialog::accept);

    buildUi();
    reloadRemotes();
}

GitRemoteDialog::~GitRemoteDialog()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(1000);
    }
}

void GitRemoteDialog::buildUi()
{
    auto *layout = new QVBoxLayout(this);

    // Header summary
    const QString branch = m_project.gitBranch.isEmpty() ? QStringLiteral("HEAD") : m_project.gitBranch;
    QString statusSummary = tr("Branch: %1").arg(branch);
    if (m_project.gitAhead > 0 || m_project.gitBehind > 0) {
        statusSummary += tr("   •   Ahead: %1  Behind: %2").arg(m_project.gitAhead).arg(m_project.gitBehind);
    }
    if (m_project.isGitDirty()) {
        statusSummary += tr("   •   Dirty (S:%1 M:%2 U:%3)")
                             .arg(m_project.gitStagedCount)
                             .arg(m_project.gitModifiedCount)
                             .arg(m_project.gitUntrackedCount);
    } else {
        statusSummary += tr("   •   Clean");
    }

    auto *headerLabel = new QLabel(QStringLiteral("<b>%1</b> &nbsp; <span style='color:gray;'>%2</span><br/>%3")
                                       .arg(m_project.name.toHtmlEscaped(),
                                            m_project.relativePath.toHtmlEscaped(),
                                            statusSummary.toHtmlEscaped()),
                                   this);
    layout->addWidget(headerLabel);

    // Remotes group
    auto *remotesGroup = new QGroupBox(tr("Configured Remotes"), this);
    auto *remotesLayout = new QVBoxLayout(remotesGroup);

    m_remoteTree = new QTreeWidget(remotesGroup);
    m_remoteTree->setColumnCount(3);
    m_remoteTree->setHeaderLabels({tr("Name"), tr("Fetch URL"), tr("Push URL")});
    m_remoteTree->setRootIsDecorated(false);
    m_remoteTree->setUniformRowHeights(true);
    m_remoteTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_remoteTree->setMaximumHeight(150);
    QHeaderView *header = m_remoteTree->header();
    header->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(1, QHeaderView::Stretch);
    header->setSectionResizeMode(2, QHeaderView::Stretch);
    remotesLayout->addWidget(m_remoteTree);

    auto *remoteBtnRow = new QHBoxLayout();
    m_addBtn = new QPushButton(tr("Add Remote..."), remotesGroup);
    m_editBtn = new QPushButton(tr("Edit URL..."), remotesGroup);
    m_removeBtn = new QPushButton(tr("Remove"), remotesGroup);
    connect(m_addBtn, &QPushButton::clicked, this, &GitRemoteDialog::onAddRemote);
    connect(m_editBtn, &QPushButton::clicked, this, &GitRemoteDialog::onEditRemote);
    connect(m_removeBtn, &QPushButton::clicked, this, &GitRemoteDialog::onRemoveRemote);
    connect(m_remoteTree, &QTreeWidget::itemSelectionChanged, this, [this]() {
        const bool hasSel = m_remoteTree->currentItem() != nullptr;
        m_editBtn->setEnabled(hasSel);
        m_removeBtn->setEnabled(hasSel);
    });
    remoteBtnRow->addWidget(m_addBtn);
    remoteBtnRow->addWidget(m_editBtn);
    remoteBtnRow->addWidget(m_removeBtn);
    remoteBtnRow->addStretch();
    remotesLayout->addLayout(remoteBtnRow);
    layout->addWidget(remotesGroup);

    // Push control group
    auto *pushGroup = new QGroupBox(tr("Push Control (never force-pushes)"), this);
    auto *pushLayout = new QVBoxLayout(pushGroup);
    auto *form = new QFormLayout();

    m_pushRemoteCombo = new QComboBox(pushGroup);
    connect(m_pushRemoteCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &GitRemoteDialog::onPushRemoteChanged);
    form->addRow(tr("Remote:"), m_pushRemoteCombo);

    m_pushUrlLabel = new QLabel(pushGroup);
    m_pushUrlLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_pushUrlLabel->setWordWrap(true);
    form->addRow(tr("Push URL:"), m_pushUrlLabel);

    auto *refRow = new QHBoxLayout();
    m_localBranchEdit = new QLineEdit(branch, pushGroup);
    m_targetRefEdit = new QLineEdit(branch, pushGroup);
    refRow->addWidget(m_localBranchEdit);
    refRow->addWidget(new QLabel(QStringLiteral("→"), pushGroup));
    refRow->addWidget(m_targetRefEdit);
    form->addRow(tr("Branch → Ref:"), refRow);

    m_setUpstreamCheck = new QCheckBox(tr("Set upstream tracking (-u)"), pushGroup);
    form->addRow(QString(), m_setUpstreamCheck);

    pushLayout->addLayout(form);

    auto *actionRow = new QHBoxLayout();
    m_fetchBtn = new QPushButton(tr("Fetch"), pushGroup);
    m_pushBtn = new QPushButton(tr("Push"), pushGroup);
    m_pushBtn->setDefault(false);
    connect(m_fetchBtn, &QPushButton::clicked, this, &GitRemoteDialog::onFetchClicked);
    connect(m_pushBtn, &QPushButton::clicked, this, &GitRemoteDialog::onPushClicked);
    actionRow->addStretch();
    actionRow->addWidget(m_fetchBtn);
    actionRow->addWidget(m_pushBtn);
    pushLayout->addLayout(actionRow);

    m_logEdit = new QPlainTextEdit(pushGroup);
    m_logEdit->setReadOnly(true);
    m_logEdit->setPlaceholderText(tr("Git command output will appear here..."));
    m_logEdit->setMaximumHeight(120);
    pushLayout->addWidget(m_logEdit);

    layout->addWidget(pushGroup);

    // Workspace skip config group
    auto *skipGroup = new QGroupBox(tr("Workspace Clean Skip Config (.config/.workspace-clean.conf)"), this);
    auto *skipLayout = new QVBoxLayout(skipGroup);
    m_skipRepoCheck = new QCheckBox(tr("Skip this repo completely (skip-repo %1)").arg(m_project.relativePath), skipGroup);
    m_skipBranchCheck = new QCheckBox(tr("Skip branch-merge review (skip-branch-review %1)").arg(m_project.relativePath), skipGroup);

    const bool hasWs = !m_workspaceRoot.trimmed().isEmpty() && !m_project.relativePath.trimmed().isEmpty();
    m_skipRepoCheck->setEnabled(hasWs);
    m_skipBranchCheck->setEnabled(hasWs);
    if (hasWs) {
        m_skipRepoCheck->setChecked(GitConfigManager::isRepoSkipped(m_workspaceRoot, m_project.relativePath, WorkspaceSkipRuleType::SkipRepo));
        m_skipBranchCheck->setChecked(GitConfigManager::isRepoSkipped(m_workspaceRoot, m_project.relativePath, WorkspaceSkipRuleType::SkipBranchReview));
    }
    connect(m_skipRepoCheck, &QCheckBox::toggled, this, &GitRemoteDialog::onSkipRepoToggled);
    connect(m_skipBranchCheck, &QCheckBox::toggled, this, &GitRemoteDialog::onSkipBranchReviewToggled);
    skipLayout->addWidget(m_skipRepoCheck);
    skipLayout->addWidget(m_skipBranchCheck);
    layout->addWidget(skipGroup);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    layout->addWidget(buttons);
}

void GitRemoteDialog::reloadRemotes()
{
    const QString prevSelected = m_pushRemoteCombo->currentText();
    m_remotes = GitConfigManager::listRemotes(m_project.path);

    m_remoteTree->clear();
    m_pushRemoteCombo->blockSignals(true);
    m_pushRemoteCombo->clear();

    for (const GitRemoteEntry &entry : m_remotes) {
        auto *item = new QTreeWidgetItem(m_remoteTree);
        item->setText(0, entry.name);
        item->setText(1, entry.fetchUrl);
        item->setText(2, entry.pushUrl.isEmpty() ? entry.fetchUrl : entry.pushUrl);
        m_pushRemoteCombo->addItem(entry.name);
    }

    int restoreIdx = m_pushRemoteCombo->findText(prevSelected);
    if (restoreIdx < 0) {
        restoreIdx = m_pushRemoteCombo->findText(QStringLiteral("origin"));
    }
    if (restoreIdx < 0 && m_pushRemoteCombo->count() > 0) {
        restoreIdx = 0;
    }
    m_pushRemoteCombo->setCurrentIndex(restoreIdx);
    m_pushRemoteCombo->blockSignals(false);

    if (m_remoteTree->topLevelItemCount() > 0) {
        m_remoteTree->setCurrentItem(m_remoteTree->topLevelItem(restoreIdx >= 0 ? restoreIdx : 0));
    }

    const bool hasRemotes = !m_remotes.isEmpty();
    m_editBtn->setEnabled(hasRemotes);
    m_removeBtn->setEnabled(hasRemotes);
    m_fetchBtn->setEnabled(hasRemotes);
    m_pushBtn->setEnabled(hasRemotes);

    updatePushUrlPreview();
}

void GitRemoteDialog::updatePushUrlPreview()
{
    const int idx = m_pushRemoteCombo->currentIndex();
    if (idx < 0 || idx >= m_remotes.size()) {
        m_pushUrlLabel->setText(tr("<i>No remote configured. Add one above before pushing.</i>"));
        m_pushUrlLabel->setStyleSheet(QString());
        return;
    }
    const GitRemoteEntry &entry = m_remotes.at(idx);
    const QString url = entry.pushUrl.isEmpty() ? entry.fetchUrl : entry.pushUrl;
    if (GitConfigManager::urlHasEmbeddedCredentials(url)) {
        m_pushUrlLabel->setText(tr("%1  [WARNING: embedded credentials detected]").arg(url));
        m_pushUrlLabel->setStyleSheet(QStringLiteral("color: #c62828; font-weight: bold;"));
    } else {
        m_pushUrlLabel->setText(url);
        m_pushUrlLabel->setStyleSheet(QString());
    }
}

void GitRemoteDialog::onPushRemoteChanged(int)
{
    updatePushUrlPreview();
}

void GitRemoteDialog::onAddRemote()
{
    bool ok = false;
    const QString defaultName = m_remotes.isEmpty() ? QStringLiteral("origin") : QString();
    const QString name = QInputDialog::getText(this, tr("Add Remote"), tr("Remote name:"), QLineEdit::Normal, defaultName, &ok).trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }

    const QStringList suggestions = {
        QStringLiteral("https://github.com/brucekomike/%1.git").arg(m_project.name),
        QStringLiteral("https://gitlab.motewiki.cn/brucekomike/%1.git").arg(m_project.name),
        QStringLiteral("git@github.com:brucekomike/%1.git").arg(m_project.name),
        QStringLiteral("git@gitlab.motewiki.cn:brucekomike/%1.git").arg(m_project.name),
    };
    const QString url = QInputDialog::getItem(this, tr("Add Remote URL"),
                                              tr("URL for remote '%1':").arg(name),
                                              suggestions, 0, true, &ok)
                            .trimmed();
    if (!ok || url.isEmpty()) {
        return;
    }

    QString err;
    if (!GitConfigManager::addRemote(m_project.path, name, url, &err)) {
        QMessageBox::warning(this, tr("Add Remote Failed"), err);
        return;
    }
    m_changed = true;
    m_logEdit->appendPlainText(tr("Added remote '%1' -> %2").arg(name, url));
    reloadRemotes();
    m_pushRemoteCombo->setCurrentText(name);
}

void GitRemoteDialog::onEditRemote()
{
    QTreeWidgetItem *cur = m_remoteTree->currentItem();
    if (!cur) {
        return;
    }
    const QString name = cur->text(0);
    const QString currentUrl = cur->text(2).isEmpty() ? cur->text(1) : cur->text(2);
    bool ok = false;
    const QString newUrl = QInputDialog::getText(this, tr("Edit Remote URL"),
                                                 tr("New URL for remote '%1':").arg(name),
                                                 QLineEdit::Normal, currentUrl, &ok)
                               .trimmed();
    if (!ok || newUrl.isEmpty() || newUrl == currentUrl) {
        return;
    }

    QString err;
    if (!GitConfigManager::setRemoteUrl(m_project.path, name, newUrl, false, &err)) {
        QMessageBox::warning(this, tr("Update Remote Failed"), err);
        return;
    }
    m_changed = true;
    m_logEdit->appendPlainText(tr("Updated remote '%1' -> %2").arg(name, newUrl));
    reloadRemotes();
}

void GitRemoteDialog::onRemoveRemote()
{
    QTreeWidgetItem *cur = m_remoteTree->currentItem();
    if (!cur) {
        return;
    }
    const QString name = cur->text(0);
    if (QMessageBox::question(this, tr("Remove Remote"),
                              tr("Remove remote '%1' from %2?").arg(name, m_project.name),
                              QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    QString err;
    if (!GitConfigManager::removeRemote(m_project.path, name, &err)) {
        QMessageBox::warning(this, tr("Remove Remote Failed"), err);
        return;
    }
    m_changed = true;
    m_logEdit->appendPlainText(tr("Removed remote '%1'").arg(name));
    reloadRemotes();
}

void GitRemoteDialog::onFetchClicked()
{
    const QString remote = m_pushRemoteCombo->currentText().trimmed();
    if (remote.isEmpty()) {
        return;
    }
    runGitCommand({QStringLiteral("fetch"), remote}, tr("fetch %1").arg(remote));
}

void GitRemoteDialog::onPushClicked()
{
    const int idx = m_pushRemoteCombo->currentIndex();
    if (idx < 0 || idx >= m_remotes.size()) {
        return;
    }
    const GitRemoteEntry &entry = m_remotes.at(idx);
    const QString url = entry.pushUrl.isEmpty() ? entry.fetchUrl : entry.pushUrl;
    if (GitConfigManager::urlHasEmbeddedCredentials(url)) {
        QMessageBox::warning(this, tr("Push Blocked"),
                             tr("Refusing to push to a remote URL that embeds credentials:\n%1").arg(url));
        return;
    }

    const QString localBranch = m_localBranchEdit->text().trimmed();
    const QString targetRef = m_targetRefEdit->text().trimmed();
    if (localBranch.isEmpty() || targetRef.isEmpty()) {
        QMessageBox::warning(this, tr("Invalid Branch"), tr("Local branch and target ref must not be empty."));
        return;
    }

    const QString refspec = QStringLiteral("%1:%2").arg(localBranch, targetRef);
    const QString confirmMsg = tr("Push %1 to %2 (%3)?\n\nCommand: git push %4%2 %1")
                                   .arg(refspec, entry.name, url,
                                        m_setUpstreamCheck->isChecked() ? QStringLiteral("-u ") : QString());
    if (QMessageBox::question(this, tr("Confirm Push"), confirmMsg, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    QStringList args = {QStringLiteral("push")};
    if (m_setUpstreamCheck->isChecked()) {
        args.append(QStringLiteral("-u"));
    }
    args << entry.name << refspec;
    runGitCommand(args, tr("push %1 %2").arg(entry.name, refspec));
}

void GitRemoteDialog::onSkipRepoToggled(bool checked)
{
    QString err;
    if (!GitConfigManager::setRepoSkipEntry(m_workspaceRoot, m_project.relativePath,
                                            WorkspaceSkipRuleType::SkipRepo, checked, &err)) {
        QMessageBox::warning(this, tr("Skip Config Error"), err);
        m_skipRepoCheck->blockSignals(true);
        m_skipRepoCheck->setChecked(!checked);
        m_skipRepoCheck->blockSignals(false);
        return;
    }
    m_changed = true;
    m_logEdit->appendPlainText(checked
                                   ? tr("Added skip-repo %1").arg(m_project.relativePath)
                                   : tr("Removed skip-repo %1").arg(m_project.relativePath));
}

void GitRemoteDialog::onSkipBranchReviewToggled(bool checked)
{
    QString err;
    if (!GitConfigManager::setRepoSkipEntry(m_workspaceRoot, m_project.relativePath,
                                            WorkspaceSkipRuleType::SkipBranchReview, checked, &err)) {
        QMessageBox::warning(this, tr("Skip Config Error"), err);
        m_skipBranchCheck->blockSignals(true);
        m_skipBranchCheck->setChecked(!checked);
        m_skipBranchCheck->blockSignals(false);
        return;
    }
    m_changed = true;
    m_logEdit->appendPlainText(checked
                                   ? tr("Added skip-branch-review %1").arg(m_project.relativePath)
                                   : tr("Removed skip-branch-review %1").arg(m_project.relativePath));
}

void GitRemoteDialog::setControlsEnabled(bool enabled)
{
    m_addBtn->setEnabled(enabled);
    m_editBtn->setEnabled(enabled && m_remoteTree->currentItem() != nullptr);
    m_removeBtn->setEnabled(enabled && m_remoteTree->currentItem() != nullptr);
    m_pushRemoteCombo->setEnabled(enabled);
    m_localBranchEdit->setEnabled(enabled);
    m_targetRefEdit->setEnabled(enabled);
    m_setUpstreamCheck->setEnabled(enabled);
    m_fetchBtn->setEnabled(enabled && !m_remotes.isEmpty());
    m_pushBtn->setEnabled(enabled && !m_remotes.isEmpty());
}

void GitRemoteDialog::runGitCommand(const QStringList &args, const QString &actionLabel)
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        return;
    }
    if (!m_process) {
        m_process = new QProcess(this);
        m_process->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_process, &QProcess::readyReadStandardOutput, this, [this]() {
            m_logEdit->appendPlainText(QString::fromUtf8(m_process->readAllStandardOutput()).trimmed());
        });
        connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this](int exitCode, QProcess::ExitStatus status) {
                    setControlsEnabled(true);
                    if (status == QProcess::NormalExit && exitCode == 0) {
                        m_logEdit->appendPlainText(tr("✓ Completed successfully."));
                        m_changed = true;
                    } else {
                        m_logEdit->appendPlainText(tr("✗ Failed (exit code %1).").arg(exitCode));
                    }
                });
    }

    m_logEdit->appendPlainText(QStringLiteral("$ git %1").arg(args.join(QLatin1Char(' '))));
    setControlsEnabled(false);
    m_process->setWorkingDirectory(m_project.path);
    m_process->start(QStringLiteral("git"), args);
    if (!m_process->waitForStarted(3000)) {
        setControlsEnabled(true);
        m_logEdit->appendPlainText(tr("✗ Failed to start git for %1.").arg(actionLabel));
    }
}
