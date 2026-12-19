#pragma once

#include "GitConfigManager.h"
#include "ProjectInfo.h"

#include <QDialog>
#include <QList>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QTreeWidget;
QT_END_NAMESPACE

// Popup dialog (opened via 'G' key or context menu) to manage git remotes,
// select a remote target for push, and toggle workspace-clean skip rules.
class GitRemoteDialog : public QDialog
{
    Q_OBJECT

public:
    explicit GitRemoteDialog(const QString &workspaceRoot, const ProjectInfo &project, QWidget *parent = nullptr);
    ~GitRemoteDialog() override;

    bool hasChanges() const { return m_changed; }

private slots:
    void reloadRemotes();
    void onAddRemote();
    void onEditRemote();
    void onRemoveRemote();
    void onPushRemoteChanged(int index);
    void onFetchClicked();
    void onPushClicked();
    void onSkipRepoToggled(bool checked);
    void onSkipBranchReviewToggled(bool checked);

private:
    void buildUi();
    void updatePushUrlPreview();
    void runGitCommand(const QStringList &args, const QString &actionLabel);
    void setControlsEnabled(bool enabled);

    QString m_workspaceRoot;
    ProjectInfo m_project;
    QList<GitRemoteEntry> m_remotes;
    bool m_changed = false;

    QTreeWidget *m_remoteTree = nullptr;
    QPushButton *m_addBtn = nullptr;
    QPushButton *m_editBtn = nullptr;
    QPushButton *m_removeBtn = nullptr;

    QComboBox *m_pushRemoteCombo = nullptr;
    QLabel *m_pushUrlLabel = nullptr;
    QLineEdit *m_localBranchEdit = nullptr;
    QLineEdit *m_targetRefEdit = nullptr;
    QCheckBox *m_setUpstreamCheck = nullptr;
    QPushButton *m_fetchBtn = nullptr;
    QPushButton *m_pushBtn = nullptr;
    QPlainTextEdit *m_logEdit = nullptr;

    QCheckBox *m_skipRepoCheck = nullptr;
    QCheckBox *m_skipBranchCheck = nullptr;

    QProcess *m_process = nullptr;
};
