#pragma once

#include "ProjectInfo.h"
#include "RepoBackupManager.h"

#include <QDialog>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTabWidget;
QT_END_NAMESPACE

// Unified Backup & Migration Center dialog covering:
// - Repository list & clone script backups
// - SSH (~/.ssh) backups & restores
// - Shell & Git dotfiles (.bashrc, .zshrc, .gitconfig)
// - RustDesk client configuration & address book
class BackupCenterDialog : public QDialog
{
    Q_OBJECT

public:
    enum TabIndex {
        TabRepos = 0,
        TabSsh = 1,
        TabDotfiles = 2,
        TabRustDesk = 3
    };

    explicit BackupCenterDialog(const QString &workspaceRoot,
                                const ProjectList &projects,
                                int initialTab = TabRepos,
                                QWidget *parent = nullptr);

    void setCurrentTab(int index);

private slots:
    // Repo tab
    void backupReposNow();
    void exportReposAs();
    void openReposBackupsFolder();
    void filterRepoTable(const QString &query);

    // SSH tab
    void refreshSshTab();
    void createSshBackup();
    void restoreSelectedSshBackup();
    void importSshBackup();
    void openSshBackupsFolder();

    // Dotfiles tab
    void refreshDotfilesTab();
    void previewSelectedDotfile();
    void createDotfilesBackup();
    void restoreSelectedDotfilesBackup();
    void importDotfilesBackup();
    void openDotfilesBackupsFolder();

    // RustDesk tab
    void refreshRustDeskTab();
    void createRustDeskBackup();
    void restoreSelectedRustDeskBackup();
    void importRustDeskBackup();
    void openRustDeskBackupsFolder();

private:
    void buildUi(int initialTab);
    QWidget *buildRepoTab();
    QWidget *buildSshTab();
    QWidget *buildDotfilesTab();
    QWidget *buildRustDeskTab();

    void populateRepoTable();

    QString m_workspaceRoot;
    ProjectList m_projects;
    RepoBackupSummary m_repoSummary;

    QTabWidget *m_tabs = nullptr;

    // Repo tab widgets
    QLabel *m_repoHeaderLabel = nullptr;
    QLineEdit *m_repoSearchEdit = nullptr;
    QTableWidget *m_repoTable = nullptr;

    // SSH tab widgets
    QLabel *m_sshStatusLabel = nullptr;
    QLineEdit *m_sshDescEdit = nullptr;
    QTableWidget *m_sshTable = nullptr;
    QPushButton *m_sshBackupBtn = nullptr;
    QPushButton *m_sshRestoreBtn = nullptr;

    // Dotfiles tab widgets
    QTableWidget *m_dotfileStatusTable = nullptr;
    QLineEdit *m_dotfileDescEdit = nullptr;
    QTableWidget *m_dotfileBackupsTable = nullptr;
    QPushButton *m_dotfileRestoreBtn = nullptr;

    // RustDesk tab widgets
    QLabel *m_rustDeskStatusLabel = nullptr;
    QLineEdit *m_rustDeskDescEdit = nullptr;
    QTableWidget *m_rustDeskTable = nullptr;
    QPushButton *m_rustDeskBackupBtn = nullptr;
    QPushButton *m_rustDeskRestoreBtn = nullptr;
};
