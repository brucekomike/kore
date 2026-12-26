#pragma once

#include "PendingPushManager.h"

#include <QDialog>
#include <QList>

QT_BEGIN_NAMESPACE
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTreeWidget;
QT_END_NAMESPACE

// Popup dialog (toggled via 'P' key or toolbar button) to review and approve
// pending git pushes stored under <workspaceRoot>/.local/pendings/*.json.
class PendingPushDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PendingPushDialog(const QString &workspaceRoot, QWidget *parent = nullptr);
    ~PendingPushDialog() override = default;

    bool hasChanges() const { return m_changed; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void reloadPendings();
    void onSelectionChanged();
    void onApproveAndPush();
    void onDismiss();
    void onOpenGitRemote();

private:
    void buildUi();
    void updateButtons();
    void updateActionHighlight();
    void updateNavHintBar();
    void executeSelectedAction();
    void moveSelection(int delta, bool extendSelection);
    int currentEntryIndex() const;
    QList<int> selectedEntryIndices() const;

    QString m_workspaceRoot;
    QList<PendingPushEntry> m_entries;
    bool m_changed = false;
    int m_selectedActionIndex = 0; // 0=Approve & Push, 1=Dismiss, 2=Remote Config, 3=Refresh

    QLabel *m_summaryLabel = nullptr;
    QLabel *m_navHintLabel = nullptr;
    QTreeWidget *m_tree = nullptr;
    QPlainTextEdit *m_detailLog = nullptr;
    QPushButton *m_pushBtn = nullptr;
    QPushButton *m_dismissBtn = nullptr;
    QPushButton *m_remoteBtn = nullptr;
    QPushButton *m_refreshBtn = nullptr;
    QList<QPushButton *> m_actionButtons;
};
