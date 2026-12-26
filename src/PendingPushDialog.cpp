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
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPalette>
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
    resize(860, 580);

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
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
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
    m_actionButtons = {m_pushBtn, m_dismissBtn, m_remoteBtn, m_refreshBtn};
    for (QPushButton *btn : m_actionButtons) {
        btn->setAutoDefault(false);
        btn->setDefault(false);
        btn->setFocusPolicy(Qt::NoFocus);
    }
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
    if (QPushButton *closeBtn = buttonBox->button(QDialogButtonBox::Close)) {
        closeBtn->setAutoDefault(false);
        closeBtn->setDefault(false);
        closeBtn->setFocusPolicy(Qt::NoFocus);
    }
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::accept);
    btnRow->addWidget(buttonBox);
    layout->addLayout(btnRow);

    m_navHintLabel = new QLabel(this);
    m_navHintLabel->setWordWrap(false);
    m_navHintLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_navHintLabel->setStyleSheet(QStringLiteral("color: gray; font-size: 11px; padding-top: 4px;"));
    layout->addWidget(m_navHintLabel);
    updateActionHighlight();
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
        updateActionHighlight();
        return;
    }

    m_summaryLabel->setText(
        tr("<b>%1</b> pending push(es) in <code>%2</code>. Select one or more entries to review and act.")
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
    m_tree->setFocus();
    updateButtons();
    updateActionHighlight();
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

QList<int> PendingPushDialog::selectedEntryIndices() const
{
    QList<int> indices;
    const QList<QTreeWidgetItem *> selected = m_tree->selectedItems();
    for (int row = 0; row < m_tree->topLevelItemCount(); ++row) {
        QTreeWidgetItem *item = m_tree->topLevelItem(row);
        if (selected.contains(item)) {
            bool ok = false;
            const int idx = item->data(0, kIndexRole).toInt(&ok);
            if (ok && idx >= 0 && idx < m_entries.size() && !indices.contains(idx)) {
                indices.append(idx);
            }
        }
    }
    if (indices.isEmpty()) {
        const int curIdx = currentEntryIndex();
        if (curIdx >= 0) {
            indices.append(curIdx);
        }
    }
    return indices;
}

void PendingPushDialog::onSelectionChanged()
{
    const QList<int> selected = selectedEntryIndices();
    if (selected.isEmpty()) {
        updateButtons();
        return;
    }

    if (selected.size() > 1) {
        QStringList lines;
        lines << tr("%1 pending repositories selected:").arg(selected.size());
        for (int idx : selected) {
            const PendingPushEntry &e = m_entries.at(idx);
            const QString label = e.relativePath.isEmpty() ? e.id : e.relativePath;
            const QString targetRef = e.targetRef.isEmpty() ? e.branch : e.targetRef;
            QString note;
            if (!e.valid || e.pushBlocked) {
                note = tr(" [BLOCKED]");
            } else if (e.stale) {
                note = tr(" [STALE]");
            }
            lines << QStringLiteral("  • %1 (%2:%3 -> %4)%5")
                         .arg(label, e.branch, targetRef, e.remote, note);
        }
        m_detailLog->setPlainText(lines.join(QLatin1Char('\n')));
        updateButtons();
        return;
    }

    const PendingPushEntry &e = m_entries.at(selected.first());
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
    const QList<int> selected = selectedEntryIndices();
    if (selected.isEmpty()) {
        m_pushBtn->setEnabled(false);
        m_dismissBtn->setEnabled(false);
        m_remoteBtn->setEnabled(false);
        return;
    }
    bool anyPushable = false;
    for (int idx : selected) {
        const PendingPushEntry &e = m_entries.at(idx);
        if (e.valid && !e.pushBlocked) {
            anyPushable = true;
            break;
        }
    }
    const int curIdx = currentEntryIndex();
    const bool curRepoExists = (curIdx >= 0) && m_entries.at(curIdx).repoExists;
    m_pushBtn->setEnabled(anyPushable);
    m_dismissBtn->setEnabled(true);
    m_remoteBtn->setEnabled(curRepoExists);
}

void PendingPushDialog::updateActionHighlight()
{
    const QColor highlight = palette().color(QPalette::Highlight);
    const QString activeStyle = QStringLiteral(
        "QPushButton { border: 2px solid %1; border-radius: 4px; font-weight: bold; padding: 4px 10px; }")
                                    .arg(highlight.name());
    for (int i = 0; i < m_actionButtons.size(); ++i) {
        QPushButton *btn = m_actionButtons.at(i);
        btn->setStyleSheet(i == m_selectedActionIndex ? activeStyle : QString());
    }
    updateNavHintBar();
}

void PendingPushDialog::updateNavHintBar()
{
    if (!m_navHintLabel) {
        return;
    }
    static const QStringList actionNames = {
        tr("Approve & Push"),
        tr("Dismiss"),
        tr("Remote Config"),
        tr("Refresh")
    };
    const QString activeAction = actionNames.value(m_selectedActionIndex, tr("Approve & Push"));
    m_navHintLabel->setText(
        tr("[W/S or Up/Down] Move (Shift: Multi)   •   [Cmd/Ctrl+A] Select All   •   [A/D or Left/Right] Action: %1   •   [Enter/Space] Execute\n"
           "[Del] Dismiss   •   [G] Remote Config   •   [R] Refresh   •   [P/Esc] Close")
            .arg(activeAction));
}

void PendingPushDialog::executeSelectedAction()
{
    switch (m_selectedActionIndex) {
    case 0:
        onApproveAndPush();
        break;
    case 1:
        onDismiss();
        break;
    case 2:
        onOpenGitRemote();
        break;
    case 3:
        reloadPendings();
        break;
    default:
        break;
    }
}

void PendingPushDialog::onApproveAndPush()
{
    const QList<int> selected = selectedEntryIndices();
    if (selected.isEmpty()) {
        return;
    }

    QList<PendingPushEntry> pushable;
    QStringList blockedList;
    QStringList staleWarnings;
    for (int idx : selected) {
        const PendingPushEntry &e = m_entries.at(idx);
        const QString label = e.relativePath.isEmpty() ? e.id : e.relativePath;
        if (!e.valid || e.pushBlocked) {
            blockedList << QStringLiteral("%1 (%2)")
                               .arg(label, e.warnings.isEmpty() ? tr("blocked") : e.warnings.join(QStringLiteral(", ")));
            continue;
        }
        pushable.append(e);
        if (e.stale) {
            staleWarnings << QStringLiteral("%1: %2").arg(label, e.warnings.join(QStringLiteral("; ")));
        }
    }

    if (pushable.isEmpty()) {
        QMessageBox::warning(this, tr("Push Blocked"), blockedList.join(QLatin1Char('\n')));
        return;
    }

    QString confirmMsg;
    if (pushable.size() == 1 && blockedList.isEmpty()) {
        const PendingPushEntry &e = pushable.first();
        const QString targetRef = e.targetRef.isEmpty() ? e.branch : e.targetRef;
        const QString refspec = QStringLiteral("%1:%2").arg(e.branch, targetRef);
        confirmMsg = tr("Push %1 to %2 (%3)?\n\nCommand: git push %2 %1")
                         .arg(refspec, e.remote, e.liveRemoteUrl);
    } else {
        QStringList repoLines;
        for (const PendingPushEntry &e : pushable) {
            const QString label = e.relativePath.isEmpty() ? e.id : e.relativePath;
            const QString targetRef = e.targetRef.isEmpty() ? e.branch : e.targetRef;
            repoLines << QStringLiteral("  • %1: git push %2 %3:%4")
                             .arg(label, e.remote, e.branch, targetRef);
        }
        confirmMsg = tr("Approve & Push %1 repository(s)?\n\n%2")
                         .arg(pushable.size())
                         .arg(repoLines.join(QLatin1Char('\n')));
        if (!blockedList.isEmpty()) {
            confirmMsg += tr("\n\nSkipped (%1 blocked):\n  • %2")
                              .arg(blockedList.size())
                              .arg(blockedList.join(QStringLiteral("\n  • ")));
        }
    }

    if (!staleWarnings.isEmpty()) {
        confirmMsg += tr("\n\nWarning — repository state changed since pending entry was created:\n  • %1")
                          .arg(staleWarnings.join(QStringLiteral("\n  • ")));
    }

    if (QMessageBox::question(this, tr("Confirm Pending Push"), confirmMsg, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    m_pushBtn->setEnabled(false);
    int pushedCount = 0;
    QStringList failures;
    QStringList logChunks;
    for (const PendingPushEntry &e : pushable) {
        const QString label = e.relativePath.isEmpty() ? e.id : e.relativePath;
        const QString targetRef = e.targetRef.isEmpty() ? e.branch : e.targetRef;
        const QString refspec = QStringLiteral("%1:%2").arg(e.branch, targetRef);
        QString output;
        QString error;
        if (PendingPushManager::pushEntry(e, e.stale, &output, &error)) {
            ++pushedCount;
            logChunks << QStringLiteral("[OK] %1 (%2 %3)\n%4")
                             .arg(label, e.remote, refspec, output.isEmpty() ? QStringLiteral("(pushed)") : output);
        } else {
            failures << QStringLiteral("%1: %2").arg(label, error);
            logChunks << QStringLiteral("[FAIL] %1: %2").arg(label, error);
        }
    }

    if (pushedCount > 0) {
        m_changed = true;
    }
    reloadPendings();
    if (!logChunks.isEmpty()) {
        m_detailLog->setPlainText(logChunks.join(QStringLiteral("\n\n")));
    }
    if (!failures.isEmpty()) {
        QMessageBox::warning(this, tr("Some Pushes Failed"), failures.join(QLatin1Char('\n')));
    }
}

void PendingPushDialog::onDismiss()
{
    const QList<int> selected = selectedEntryIndices();
    if (selected.isEmpty()) {
        return;
    }

    QString confirmMsg;
    if (selected.size() == 1) {
        const PendingPushEntry &e = m_entries.at(selected.first());
        const QString label = e.relativePath.isEmpty() ? e.id : e.relativePath;
        confirmMsg = tr("Remove pending push entry for '%1' without pushing?\n\nFile: %2")
                         .arg(label, e.filePath);
    } else {
        QStringList labels;
        for (int idx : selected) {
            const PendingPushEntry &e = m_entries.at(idx);
            labels << QStringLiteral("  • %1").arg(e.relativePath.isEmpty() ? e.id : e.relativePath);
        }
        confirmMsg = tr("Remove %1 selected pending push entries without pushing?\n\n%2")
                         .arg(selected.size())
                         .arg(labels.join(QLatin1Char('\n')));
    }

    if (QMessageBox::question(this, tr("Dismiss Pending Push"), confirmMsg, QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    QStringList errors;
    int removed = 0;
    for (int idx : selected) {
        const PendingPushEntry &e = m_entries.at(idx);
        QString err;
        if (PendingPushManager::dismissEntry(e, &err)) {
            ++removed;
        } else {
            errors << err;
        }
    }
    if (removed > 0) {
        m_changed = true;
    }
    reloadPendings();
    if (!errors.isEmpty()) {
        QMessageBox::warning(this, tr("Dismiss Failed"), errors.join(QLatin1Char('\n')));
    }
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

void PendingPushDialog::moveSelection(int delta, bool extendSelection)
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
    if (extendSelection) {
        if (cur && !cur->isSelected()) {
            m_tree->setCurrentItem(cur, 0, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
        m_tree->setCurrentItem(target, 0, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    } else {
        m_tree->setCurrentItem(target, 0, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
    m_tree->scrollToItem(target);
}

bool PendingPushDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::KeyPress) {
        return QDialog::eventFilter(watched, event);
    }

    auto *keyEvent = static_cast<QKeyEvent *>(event);
    const int key = keyEvent->key();
    const Qt::KeyboardModifiers mods = keyEvent->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);

    if (keyEvent->matches(QKeySequence::SelectAll)) {
        m_tree->selectAll();
        return true;
    }

    if ((mods == Qt::NoModifier) && (key == Qt::Key_W || key == Qt::Key_Up || key == Qt::Key_S || key == Qt::Key_Down)) {
        const bool extend = (keyEvent->modifiers() & Qt::ShiftModifier) != 0;
        const int delta = (key == Qt::Key_W || key == Qt::Key_Up) ? -1 : 1;
        moveSelection(delta, extend);
        return true;
    }

    if (mods != Qt::NoModifier) {
        return QDialog::eventFilter(watched, event);
    }

    switch (key) {
    case Qt::Key_P:
    case Qt::Key_Escape:
        accept();
        return true;
    case Qt::Key_A:
    case Qt::Key_Left:
        m_selectedActionIndex = (m_selectedActionIndex + m_actionButtons.size() - 1) % m_actionButtons.size();
        updateActionHighlight();
        return true;
    case Qt::Key_D:
    case Qt::Key_Right:
        m_selectedActionIndex = (m_selectedActionIndex + 1) % m_actionButtons.size();
        updateActionHighlight();
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        executeSelectedAction();
        return true;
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
