#include "PendingPushDialog.h"

#include "GitRemoteDialog.h"
#include "ProjectInfo.h"
#include "ProjectScanner.h"

#include <QColor>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr int kIndexRole = Qt::UserRole + 1;
}

PendingPushDialog::PendingPushDialog(const QString &workspaceRoot, QWidget *parent)
    : QDialog(parent)
    , m_workspaceRoot(workspaceRoot)
{
    setWindowTitle(tr("Pending Pushes"));
    resize(820, 560);

    new QShortcut(QKeySequence::Close, this, this, &QDialog::accept);

    buildUi();
    installEventFilter(this);
    m_tree->installEventFilter(this);
    m_detailLog->installEventFilter(this);
    reloadPendings();
}

void PendingPushDialog::buildUi()
{
    auto *layout = new QVBoxLayout(this);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setWordWrap(true);
    layout->addWidget(m_summaryLabel);

    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(6);
    m_tree->setHeaderLabels({
        tr("Project"),
        tr("Branch -> Target"),
        tr("Remote"),
        tr("Ahead"),
        tr("Status"),
        tr("Reason / Source")
    });
    m_tree->setRootIsDecorated(false);
    m_tree->setUniformRowHeights(true);
    m_tree->setAlternatingRowColors(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    QHeaderView *header = m_tree->header();
    header->setSectionResizeMode(0, QHeaderView::Interactive);
    header->resizeSection(0, 180);
    header->setSectionResizeMode(1, QHeaderView::Interactive);
    header->resizeSection(1, 160);
    header->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(4, QHeaderView::Interactive);
    header->resizeSection(4, 150);
    header->setSectionResizeMode(5, QHeaderView::Stretch);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &PendingPushDialog::onSelectionChanged);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *, int) {
        onApproveAndPush();
    });
    layout->addWidget(m_tree, 3);

    auto *detailLabel = new QLabel(tr("Details & Push Log"), this);
    layout->addWidget(detailLabel);

    m_detailLog = new QPlainTextEdit(this);
    m_detailLog->setReadOnly(true);
    m_detailLog->setMaximumHeight(160);
    layout->addWidget(m_detailLog, 2);

    auto *btnRow = new QHBoxLayout();
    m_pushBtn = new QPushButton(tr("Approve && Push"), this);
    m_dismissBtn = new QPushButton(tr("Dismiss"), this);
    m_remoteBtn = new QPushButton(tr("Remote Config (G)..."), this);
    m_refreshBtn = new QPushButton(tr("Refresh (R)"), this);
    connect(m_pushBtn, &QPushButton::clicked, this, &PendingPushDialog::onApproveAndPush);
    connect(m_dismissBtn, &QPushButton::clicked, this, &PendingPushDialog::onDismiss);
    connect(m_remoteBtn, &QPushButton::clicked, this, &PendingPushDialog::onOpenGitRemote);
    connect(m_refreshBtn, &QPushButton::clicked, this, &PendingPushDialog::reloadPendings);

    btnRow->addWidget(m_pushBtn);
    btnRow->addWidget(m_dismissBtn);
    btnRow->addWidget(m_remoteBtn);
    btnRow->addWidget(m_refreshBtn);
    btnRow->addStretch();

    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::accept);
    btnRow->addWidget(buttonBox);
    layout->addLayout(btnRow);

    m_navHintLabel = new QLabel(
        tr("[W/S or Up/Down] Move   •   [Enter/A] Approve && Push   •   [D/Del] Dismiss   •   [G] Remote Config   •   [R] Refresh   •   [P/Esc] Close"),
        this);
    m_navHintLabel->setWordWrap(true);
    m_navHintLabel->setStyleSheet(QStringLiteral("color: gray; font-size: 11px; padding-top: 2px;"));
    layout->addWidget(m_navHintLabel);
}

void PendingPushDialog::reloadPendings()
{
    m_tree->clear();
    m_entries = PendingPushManager::loadPendings(m_workspaceRoot, true);

    const QString pendingsDir = PendingPushManager::pendingsDirPath(m_workspaceRoot);
    if (m_entries.isEmpty()) {
        m_summaryLabel->setText(tr("No pending pushes in <code>%1</code>.").arg(pendingsDir.toHtmlEscaped()));
        m_detailLog->setPlainText(tr("Queue is empty."));
        updateButtons();
        return;
    }

    m_summaryLabel->setText(
        tr("<b>%1</b> pending push(es) in <code>%2</code>. Select an entry to review and approve.")
            .arg(m_entries.size())
            .arg(pendingsDir.toHtmlEscaped()));

    for (int i = 0; i < m_entries.size(); ++i) {
        const PendingPushEntry &e = m_entries.at(i);
        auto *item = new QTreeWidgetItem(m_tree);
        item->setData(0, kIndexRole, i);

        const QString projectLabel = e.relativePath.isEmpty() ? e.id : e.relativePath;
        item->setText(0, projectLabel);

        const QString branchLabel = e.branch.isEmpty()
                                        ? QStringLiteral("?")
                                        : (e.targetRef.isEmpty() || e.targetRef == e.branch
                                               ? e.branch
                                               : QStringLiteral("%1 -> %2").arg(e.branch, e.targetRef));
        item->setText(1, branchLabel);
        item->setText(2, e.remote.isEmpty() ? QStringLiteral("origin") : e.remote);

        const int ahead = e.repoExists ? e.liveAheadCount : e.aheadCount;
        item->setText(3, QString::number(ahead));

        QString statusText;
        QColor statusColor;
        if (!e.valid) {
            statusText = tr("Invalid JSON");
            statusColor = QColor(200, 60, 60);
        } else if (e.pushBlocked) {
            statusText = e.hasEmbeddedCredentials ? tr("Blocked (Credentials)") : tr("Blocked");
            statusColor = QColor(200, 60, 60);
        } else if (e.stale) {
            statusText = tr("Stale (Warnings)");
            statusColor = QColor(210, 120, 20);
        } else if (!e.warnings.isEmpty()) {
            statusText = tr("Ready (Dirty)");
            statusColor = QColor(180, 130, 30);
        } else {
            statusText = tr("Ready");
            statusColor = QColor(40, 150, 75);
        }
        item->setText(4, statusText);
        item->setForeground(4, statusColor);

        QStringList meta;
        if (!e.reason.isEmpty()) {
            meta.append(e.reason);
        }
        if (!e.source.isEmpty()) {
            meta.append(QStringLiteral("[%1]").arg(e.source));
        }
        item->setText(5, meta.join(QLatin1Char(' ')));
    }

    if (m_tree->topLevelItemCount() > 0) {
        m_tree->setCurrentItem(m_tree->topLevelItem(0));
    }
    updateButtons();
}

int PendingPushDialog::currentEntryIndex() const
{
    QTreeWidgetItem *cur = m_tree->currentItem();
    if (!cur) {
        return -1;
    }
    bool ok = false;
    const int idx = cur->data(0, kIndexRole).toInt(&ok);
    return (ok && idx >= 0 && idx < m_entries.size()) ? idx : -1;
}

void PendingPushDialog::onSelectionChanged()
{
    const int idx = currentEntryIndex();
    if (idx < 0) {
        updateButtons();
        return;
    }

    const PendingPushEntry &e = m_entries.at(idx);
    QStringList lines;
    lines << QStringLiteral("File: %1").arg(e.filePath);
    if (!e.repoPath.isEmpty()) {
        lines << QStringLiteral("Repo: %1").arg(e.repoPath);
    }
    if (!e.liveRemoteUrl.isEmpty() || !e.remoteUrl.isEmpty()) {
        lines << QStringLiteral("Remote URL (%1): %2")
                     .arg(e.remote, e.liveRemoteUrl.isEmpty() ? e.remoteUrl : e.liveRemoteUrl);
    }
    if (!e.headCommit.isEmpty() || !e.liveHeadCommit.isEmpty()) {
        lines << QStringLiteral("HEAD: expected=%1, live=%2")
                     .arg(e.headCommit.isEmpty() ? QStringLiteral("(none)") : e.headCommit,
                          e.liveHeadCommit.isEmpty() ? QStringLiteral("(unknown)") : e.liveHeadCommit);
    }
    if (!e.createdAt.isEmpty()) {
        lines << QStringLiteral("Created: %1").arg(e.createdAt);
    }
    if (!e.source.isEmpty()) {
        lines << QStringLiteral("Source: %1").arg(e.source);
    }
    if (!e.reason.isEmpty()) {
        lines << QStringLiteral("Reason: %1").arg(e.reason);
    }
    if (!e.warnings.isEmpty()) {
        lines << QStringLiteral("Warnings:");
        for (const QString &w : e.warnings) {
            lines << QStringLiteral("  - %1").arg(w);
        }
    }
    m_detailLog->setPlainText(lines.join(QLatin1Char('\n')));
    updateButtons();
}

void PendingPushDialog::updateButtons()
{
    const int idx = currentEntryIndex();
    if (idx < 0) {
        m_pushBtn->setEnabled(false);
        m_dismissBtn->setEnabled(false);
        m_remoteBtn->setEnabled(false);
        return;
    }
    const PendingPushEntry &e = m_entries.at(idx);
    m_pushBtn->setEnabled(e.valid && !e.pushBlocked);
    m_dismissBtn->setEnabled(true);
    m_remoteBtn->setEnabled(e.repoExists);
}

void PendingPushDialog::onApproveAndPush()
{
    const int idx = currentEntryIndex();
    if (idx < 0) {
        return;
    }
    const PendingPushEntry &e = m_entries.at(idx);
    if (!e.valid || e.pushBlocked) {
        QMessageBox::warning(this, tr("Push Blocked"),
                             e.warnings.isEmpty() ? tr("This pending entry cannot be pushed.")
                                                  : e.warnings.join(QLatin1Char('\n')));
        return;
    }

    const QString targetRef = e.targetRef.isEmpty() ? e.branch : e.targetRef;
    const QString refspec = QStringLiteral("%1:%2").arg(e.branch, targetRef);
    QString msg = tr("Push %1 to %2 (%3)?\n\nCommand: git push %2 %1")
                      .arg(refspec, e.remote, e.liveRemoteUrl);
    if (e.stale) {
        msg += tr("\n\nWarning: repository state has changed since this pending entry was created:\n- %1")
                   .arg(e.warnings.join(QStringLiteral("\n- ")));
    }
    if (QMessageBox::question(this, tr("Confirm Pending Push"), msg, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    QString output;
    QString error;
    m_pushBtn->setEnabled(false);
    const bool ok = PendingPushManager::pushEntry(e, e.stale, &output, &error);
    if (!ok) {
        QMessageBox::warning(this, tr("Push Failed"), error);
        if (!output.isEmpty()) {
            m_detailLog->appendPlainText(QStringLiteral("\n--- Push Output ---\n%1").arg(output));
        }
        updateButtons();
        return;
    }

    m_changed = true;
    m_detailLog->appendPlainText(QStringLiteral("\n--- Pushed %1 %2 ---\n%3")
                                     .arg(e.remote, refspec, output.isEmpty() ? QStringLiteral("(ok)") : output));
    reloadPendings();
}

void PendingPushDialog::onDismiss()
{
    const int idx = currentEntryIndex();
    if (idx < 0) {
        return;
    }
    const PendingPushEntry &e = m_entries.at(idx);
    const QString label = e.relativePath.isEmpty() ? e.id : e.relativePath;
    if (QMessageBox::question(this, tr("Dismiss Pending Push"),
                              tr("Remove pending push entry for '%1' without pushing?\n\nFile: %2")
                                  .arg(label, e.filePath),
                              QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    QString err;
    if (!PendingPushManager::dismissEntry(e, &err)) {
        QMessageBox::warning(this, tr("Dismiss Failed"), err);
        return;
    }
    m_changed = true;
    reloadPendings();
}

void PendingPushDialog::onOpenGitRemote()
{
    const int idx = currentEntryIndex();
    if (idx < 0) {
        return;
    }
    const PendingPushEntry &e = m_entries.at(idx);
    if (!e.repoExists) {
        return;
    }

    ProjectInfo info;
    info.name = QFileInfo(e.repoPath).fileName();
    info.path = e.repoPath;
    info.relativePath = e.relativePath;
    info.isGitRepo = true;
    ProjectScanner::populateProjectDetails(info);

    GitRemoteDialog dlg(m_workspaceRoot, info, this);
    dlg.exec();
    if (dlg.hasChanges()) {
        m_changed = true;
        reloadPendings();
    }
}

void PendingPushDialog::moveSelection(int delta)
{
    const int count = m_tree->topLevelItemCount();
    if (count == 0) {
        return;
    }
    QTreeWidgetItem *cur = m_tree->currentItem();
    int row = cur ? m_tree->indexOfTopLevelItem(cur) : -1;
    if (row < 0) {
        row = (delta >= 0) ? 0 : (count - 1);
    } else {
        row = qBound(0, row + delta, count - 1);
    }
    QTreeWidgetItem *target = m_tree->topLevelItem(row);
    m_tree->setCurrentItem(target);
    m_tree->scrollToItem(target);
}

bool PendingPushDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::KeyPress) {
        return QDialog::eventFilter(watched, event);
    }

    auto *keyEvent = static_cast<QKeyEvent *>(event);
    const Qt::KeyboardModifiers mods = keyEvent->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    if (mods != Qt::NoModifier) {
        return QDialog::eventFilter(watched, event);
    }

    switch (keyEvent->key()) {
    case Qt::Key_P:
    case Qt::Key_Escape:
        accept();
        return true;
    case Qt::Key_W:
    case Qt::Key_Up:
        moveSelection(-1);
        return true;
    case Qt::Key_S:
    case Qt::Key_Down:
        moveSelection(1);
        return true;
    case Qt::Key_A:
    case Qt::Key_Return:
    case Qt::Key_Enter:
        onApproveAndPush();
        return true;
    case Qt::Key_D:
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        onDismiss();
        return true;
    case Qt::Key_G:
        onOpenGitRemote();
        return true;
    case Qt::Key_R:
    case Qt::Key_F5:
        reloadPendings();
        return true;
    default:
        break;
    }

    return QDialog::eventFilter(watched, event);
}
