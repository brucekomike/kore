#include "RepoBackupDialog.h"

#include <QDesktopServices>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QUrl>
#include <QVBoxLayout>

RepoBackupDialog::RepoBackupDialog(const QString &workspaceRoot,
                                   const ProjectList &projects,
                                   QWidget *parent)
    : QDialog(parent)
    , m_workspaceRoot(workspaceRoot)
    , m_projects(projects)
{
    m_summary = RepoBackupManager::collectSummary(m_workspaceRoot, m_projects);
    buildUi();
    populateTable();
}

void RepoBackupDialog::buildUi()
{
    setWindowTitle(tr("Backup Workspace Repository Links"));
    resize(840, 540);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(10);

    // Summary header
    auto *summaryGroup = new QGroupBox(tr("Workspace Repository Overview"), this);
    auto *summaryLayout = new QVBoxLayout(summaryGroup);

    const QString headerText = tr("<b>Workspace:</b> %1<br>"
                                  "<b>Discovered Repositories:</b> %2 &nbsp;&nbsp;|&nbsp;&nbsp; "
                                  "<b>With Remotes:</b> %3 &nbsp;&nbsp;|&nbsp;&nbsp; "
                                  "<b>Local Only:</b> %4")
                                   .arg(m_summary.workspaceRoot)
                                   .arg(m_summary.totalRepos)
                                   .arg(m_summary.reposWithRemotes)
                                   .arg(m_summary.totalRepos - m_summary.reposWithRemotes);

    m_headerLabel = new QLabel(headerText, summaryGroup);
    m_headerLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    summaryLayout->addWidget(m_headerLabel);
    mainLayout->addWidget(summaryGroup);

    // Filter bar
    auto *filterRow = new QHBoxLayout;
    filterRow->addWidget(new QLabel(tr("Filter:"), this));
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Search by folder, repository name, or remote URL..."));
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &RepoBackupDialog::filterTable);
    filterRow->addWidget(m_searchEdit, 1);
    mainLayout->addLayout(filterRow);

    // Table of repositories
    m_table = new QTableWidget(this);
    m_table->setColumnCount(5);
    m_table->setHorizontalHeaderLabels({tr("Folder / Group"), tr("Repository"), tr("Branch"), tr("Remote Origin URL"), tr("Commit")});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    mainLayout->addWidget(m_table, 1);

    // Bottom action buttons
    auto *actionRow = new QHBoxLayout;
    m_backupBtn = new QPushButton(tr("Backup Now..."), this);
    m_backupBtn->setStyleSheet(QStringLiteral("font-weight: bold;"));
    connect(m_backupBtn, &QPushButton::clicked, this, &RepoBackupDialog::backupNow);
    actionRow->addWidget(m_backupBtn);

    m_exportBtn = new QPushButton(tr("Export As..."), this);
    connect(m_exportBtn, &QPushButton::clicked, this, &RepoBackupDialog::exportAs);
    actionRow->addWidget(m_exportBtn);

    m_openFolderBtn = new QPushButton(tr("Open Backups Folder"), this);
    connect(m_openFolderBtn, &QPushButton::clicked, this, &RepoBackupDialog::openBackupsFolder);
    actionRow->addWidget(m_openFolderBtn);

    actionRow->addStretch();

    auto *closeBtn = new QPushButton(tr("Close"), this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    actionRow->addWidget(closeBtn);

    mainLayout->addLayout(actionRow);
}

void RepoBackupDialog::populateTable()
{
    m_table->setRowCount(m_summary.items.size());

    for (int i = 0; i < m_summary.items.size(); ++i) {
        const RepoBackupItem &item = m_summary.items.at(i);

        auto *groupItem = new QTableWidgetItem(item.group);
        auto *nameItem = new QTableWidgetItem(item.name);
        nameItem->setToolTip(item.path);

        auto *branchItem = new QTableWidgetItem(item.branch);
        auto *urlItem = new QTableWidgetItem(item.remoteUrl.isEmpty() ? tr("(local only)") : item.remoteUrl);
        urlItem->setToolTip(item.remoteUrl);

        auto *commitItem = new QTableWidgetItem(item.commit.isEmpty() ? QStringLiteral("-") : item.commit);
        commitItem->setTextAlignment(Qt::AlignCenter);

        m_table->setItem(i, 0, groupItem);
        m_table->setItem(i, 1, nameItem);
        m_table->setItem(i, 2, branchItem);
        m_table->setItem(i, 3, urlItem);
        m_table->setItem(i, 4, commitItem);
    }
}

void RepoBackupDialog::filterTable(const QString &query)
{
    const QString q = query.trimmed().toLower();
    for (int i = 0; i < m_table->rowCount(); ++i) {
        if (q.isEmpty()) {
            m_table->setRowHidden(i, false);
            continue;
        }

        const QString group = m_table->item(i, 0)->text().toLower();
        const QString name = m_table->item(i, 1)->text().toLower();
        const QString url = m_table->item(i, 3)->text().toLower();

        const bool match = group.contains(q) || name.contains(q) || url.contains(q);
        m_table->setRowHidden(i, !match);
    }
}

void RepoBackupDialog::backupNow()
{
    QString savedPath;
    QString errorMessage;

    if (!RepoBackupManager::saveBackup(m_summary, QString(), &savedPath, &errorMessage)) {
        QMessageBox::critical(this, tr("Backup Failed"), errorMessage);
        return;
    }

    QMessageBox::information(
        this,
        tr("Backup Succeeded"),
        tr("Successfully backed up %1 repository links to:\n%2\n\n"
           "A companion clone script was also generated in the same directory.")
            .arg(m_summary.totalRepos)
            .arg(savedPath));
}

void RepoBackupDialog::exportAs()
{
    const QString filter = tr("JSON Backup (*.json);;Clone Script (*.sh);;Markdown Table (*.md);;All Files (*)");
    const QString defaultFileName = QStringLiteral("workspace-repos-%1.json")
                                        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss")));
    const QString targetPath = QFileDialog::getSaveFileName(
        this,
        tr("Export Workspace Repository Links"),
        QDir::homePath() + QStringLiteral("/") + defaultFileName,
        filter);

    if (targetPath.isEmpty()) {
        return;
    }

    QString errorMessage;
    if (!RepoBackupManager::exportToFile(m_summary, targetPath, &errorMessage)) {
        QMessageBox::critical(this, tr("Export Failed"), errorMessage);
        return;
    }

    QMessageBox::information(this, tr("Export Successful"),
                            tr("Successfully exported repository links to:\n%1").arg(targetPath));
}

void RepoBackupDialog::openBackupsFolder()
{
    const QString folder = RepoBackupManager::defaultBackupsDir();
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}
