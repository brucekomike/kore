#pragma once

#include "ProjectInfo.h"
#include "RepoBackupManager.h"

#include <QDialog>

QT_BEGIN_NAMESPACE
class QLabel;
class QPushButton;
class QTableWidget;
class QLineEdit;
QT_END_NAMESPACE

// Dialog allowing users to inspect discovered Git repository links,
// trigger a fast backup to ~/.kore/backups/repos/, or export as JSON,
// Bash clone script, or Markdown documentation.
class RepoBackupDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RepoBackupDialog(const QString &workspaceRoot,
                              const ProjectList &projects,
                              QWidget *parent = nullptr);

private slots:
    void backupNow();
    void exportAs();
    void openBackupsFolder();
    void filterTable(const QString &query);

private:
    void buildUi();
    void populateTable();

    QString m_workspaceRoot;
    ProjectList m_projects;
    RepoBackupSummary m_summary;

    QLabel *m_headerLabel = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton *m_backupBtn = nullptr;
    QPushButton *m_exportBtn = nullptr;
    QPushButton *m_openFolderBtn = nullptr;
};
