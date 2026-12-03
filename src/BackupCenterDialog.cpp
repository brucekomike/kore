#include "BackupCenterDialog.h"
#include "ConfigBackupManager.h"
#include "RustDeskBackupManager.h"

#include <QAbstractItemView>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QUrl>
#include <QVBoxLayout>

namespace {

constexpr int kFilePathRole = Qt::UserRole + 1;

void configureReadOnlyTable(QTableWidget *table, const QStringList &headers)
{
    table->setColumnCount(headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
}

void openOrCreateFolder(const QString &dirPath)
{
    QDir().mkpath(dirPath);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dirPath));
}

QString selectedArchivePath(QTableWidget *table)
{
    const int row = table->currentRow();
    if (row < 0) {
        return QString();
    }
    QTableWidgetItem *item = table->item(row, 0);
    return item ? item->data(kFilePathRole).toString() : QString();
}

} // namespace

BackupCenterDialog::BackupCenterDialog(const QString &workspaceRoot,
                                       const ProjectList &projects,
                                       int initialTab,
                                       QWidget *parent)
    : QDialog(parent)
    , m_workspaceRoot(workspaceRoot)
    , m_projects(projects)
{
    setWindowTitle(tr("Backup & Migration Center"));
    resize(880, 580);
    m_repoSummary = RepoBackupManager::collectSummary(m_workspaceRoot, m_projects);
    buildUi(initialTab);
    populateRepoTable();
    refreshSshTab();
    refreshDotfilesTab();
    refreshRustDeskTab();
}

void BackupCenterDialog::setCurrentTab(int index)
{
    if (m_tabs && index >= 0 && index < m_tabs->count()) {
        m_tabs->setCurrentIndex(index);
    }
}

void BackupCenterDialog::buildUi(int initialTab)
{
    auto *root = new QVBoxLayout(this);

    m_tabs = new QTabWidget(this);
    m_tabs->addTab(buildRepoTab(), tr("Repo List (%1)").arg(m_repoSummary.totalRepos));
    m_tabs->addTab(buildSshTab(), tr("SSH (~/.ssh)"));
    m_tabs->addTab(buildDotfilesTab(), tr("Shell & Git Configs"));
    m_tabs->addTab(buildRustDeskTab(), tr("RustDesk"));
    root->addWidget(m_tabs, 1);

    auto *bottomBar = new QHBoxLayout;
    bottomBar->addStretch();
    auto *closeBtn = new QPushButton(tr("Close"), this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    bottomBar->addWidget(closeBtn);
    root->addLayout(bottomBar);

    setCurrentTab(initialTab);
}

QWidget *BackupCenterDialog::buildRepoTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    m_repoHeaderLabel = new QLabel(
        tr("Workspace: <b>%1</b> &nbsp;|&nbsp; Git Repositories: <b>%2</b> (%3 with remote origin)")
            .arg(m_workspaceRoot.toHtmlEscaped())
            .arg(m_repoSummary.totalRepos)
            .arg(m_repoSummary.reposWithRemotes),
        page);
    layout->addWidget(m_repoHeaderLabel);

    m_repoSearchEdit = new QLineEdit(page);
    m_repoSearchEdit->setPlaceholderText(tr("Filter repositories by name, group, branch, or remote URL..."));
    m_repoSearchEdit->setClearButtonEnabled(true);
    connect(m_repoSearchEdit, &QLineEdit::textChanged, this, &BackupCenterDialog::filterRepoTable);
    layout->addWidget(m_repoSearchEdit);

    m_repoTable = new QTableWidget(page);
    configureReadOnlyTable(m_repoTable, {tr("Name"), tr("Group"), tr("Branch"), tr("Commit"), tr("Remote Origin")});
    m_repoTable->setSortingEnabled(true);
    m_repoTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_repoTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_repoTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_repoTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    layout->addWidget(m_repoTable, 1);

    auto *actions = new QHBoxLayout;
    auto *backupBtn = new QPushButton(tr("Backup Now (JSON + clone.sh)"), page);
    backupBtn->setDefault(true);
    backupBtn->setEnabled(m_repoSummary.totalRepos > 0);
    connect(backupBtn, &QPushButton::clicked, this, &BackupCenterDialog::backupReposNow);

    auto *exportBtn = new QPushButton(tr("Export As..."), page);
    exportBtn->setEnabled(m_repoSummary.totalRepos > 0);
    connect(exportBtn, &QPushButton::clicked, this, &BackupCenterDialog::exportReposAs);

    auto *openBtn = new QPushButton(tr("Open Backups Folder"), page);
    connect(openBtn, &QPushButton::clicked, this, &BackupCenterDialog::openReposBackupsFolder);

    actions->addWidget(backupBtn);
    actions->addWidget(exportBtn);
    actions->addWidget(openBtn);
    actions->addStretch();
    layout->addLayout(actions);
    return page;
}

QWidget *BackupCenterDialog::buildSshTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *statusBox = new QGroupBox(tr("Local SSH Configuration (~/.ssh)"), page);
    auto *statusLayout = new QVBoxLayout(statusBox);
    m_sshStatusLabel = new QLabel(statusBox);
    m_sshStatusLabel->setWordWrap(true);
    statusLayout->addWidget(m_sshStatusLabel);
    layout->addWidget(statusBox);

    auto *createRow = new QHBoxLayout;
    m_sshDescEdit = new QLineEdit(page);
    m_sshDescEdit->setPlaceholderText(tr("Optional backup note (e.g. 'Work laptop keys')"));
    m_sshBackupBtn = new QPushButton(tr("Create SSH Backup"), page);
    connect(m_sshBackupBtn, &QPushButton::clicked, this, &BackupCenterDialog::createSshBackup);
    createRow->addWidget(m_sshDescEdit, 1);
    createRow->addWidget(m_sshBackupBtn);
    layout->addLayout(createRow);

    m_sshTable = new QTableWidget(page);
    configureReadOnlyTable(m_sshTable, {tr("Created"), tr("Size"), tr("Files"), tr("Platform"), tr("Description")});
    m_sshTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_sshTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_sshTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_sshTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    connect(m_sshTable, &QTableWidget::itemSelectionChanged, this, [this]() {
        m_sshRestoreBtn->setEnabled(m_sshTable->currentRow() >= 0);
    });
    layout->addWidget(m_sshTable, 1);

    auto *actions = new QHBoxLayout;
    m_sshRestoreBtn = new QPushButton(tr("Restore Selected"), page);
    m_sshRestoreBtn->setEnabled(false);
    connect(m_sshRestoreBtn, &QPushButton::clicked, this, &BackupCenterDialog::restoreSelectedSshBackup);

    auto *importBtn = new QPushButton(tr("Import Archive..."), page);
    connect(importBtn, &QPushButton::clicked, this, &BackupCenterDialog::importSshBackup);

    auto *openBtn = new QPushButton(tr("Open Backups Folder"), page);
    connect(openBtn, &QPushButton::clicked, this, &BackupCenterDialog::openSshBackupsFolder);

    auto *refreshBtn = new QPushButton(tr("Refresh"), page);
    connect(refreshBtn, &QPushButton::clicked, this, &BackupCenterDialog::refreshSshTab);

    actions->addWidget(m_sshRestoreBtn);
    actions->addWidget(importBtn);
    actions->addWidget(openBtn);
    actions->addStretch();
    actions->addWidget(refreshBtn);
    layout->addLayout(actions);
    return page;
}

QWidget *BackupCenterDialog::buildDotfilesTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *filesBox = new QGroupBox(tr("Tracked Shell & Git Configs (%1)").arg(QDir::homePath()), page);
    auto *filesLayout = new QVBoxLayout(filesBox);

    m_dotfileStatusTable = new QTableWidget(filesBox);
    configureReadOnlyTable(m_dotfileStatusTable, {tr("File"), tr("Status"), tr("Size"), tr("Last Modified"), tr("Path")});
    m_dotfileStatusTable->setMaximumHeight(140);
    m_dotfileStatusTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_dotfileStatusTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_dotfileStatusTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_dotfileStatusTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    filesLayout->addWidget(m_dotfileStatusTable);

    auto *previewRow = new QHBoxLayout;
    auto *previewBtn = new QPushButton(tr("Preview Selected File"), filesBox);
    connect(previewBtn, &QPushButton::clicked, this, &BackupCenterDialog::previewSelectedDotfile);
    previewRow->addWidget(previewBtn);
    previewRow->addStretch();
    filesLayout->addLayout(previewRow);
    layout->addWidget(filesBox);

    auto *createRow = new QHBoxLayout;
    m_dotfileDescEdit = new QLineEdit(page);
    m_dotfileDescEdit->setPlaceholderText(tr("Optional backup note (e.g. 'Before zsh refactor')"));
    auto *backupBtn = new QPushButton(tr("Backup Checked Configs"), page);
    connect(backupBtn, &QPushButton::clicked, this, &BackupCenterDialog::createDotfilesBackup);
    createRow->addWidget(m_dotfileDescEdit, 1);
    createRow->addWidget(backupBtn);
    layout->addLayout(createRow);

    m_dotfileBackupsTable = new QTableWidget(page);
    configureReadOnlyTable(m_dotfileBackupsTable, {tr("Created"), tr("Size"), tr("Included Files"), tr("Platform"), tr("Description")});
    m_dotfileBackupsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_dotfileBackupsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_dotfileBackupsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_dotfileBackupsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    connect(m_dotfileBackupsTable, &QTableWidget::itemSelectionChanged, this, [this]() {
        m_dotfileRestoreBtn->setEnabled(m_dotfileBackupsTable->currentRow() >= 0);
    });
    layout->addWidget(m_dotfileBackupsTable, 1);

    auto *actions = new QHBoxLayout;
    m_dotfileRestoreBtn = new QPushButton(tr("Restore Selected"), page);
    m_dotfileRestoreBtn->setEnabled(false);
    connect(m_dotfileRestoreBtn, &QPushButton::clicked, this, &BackupCenterDialog::restoreSelectedDotfilesBackup);

    auto *importBtn = new QPushButton(tr("Import Archive..."), page);
    connect(importBtn, &QPushButton::clicked, this, &BackupCenterDialog::importDotfilesBackup);

    auto *openBtn = new QPushButton(tr("Open Backups Folder"), page);
    connect(openBtn, &QPushButton::clicked, this, &BackupCenterDialog::openDotfilesBackupsFolder);

    auto *refreshBtn = new QPushButton(tr("Refresh"), page);
    connect(refreshBtn, &QPushButton::clicked, this, &BackupCenterDialog::refreshDotfilesTab);

    actions->addWidget(m_dotfileRestoreBtn);
    actions->addWidget(importBtn);
    actions->addWidget(openBtn);
    actions->addStretch();
    actions->addWidget(refreshBtn);
    layout->addLayout(actions);
    return page;
}

QWidget *BackupCenterDialog::buildRustDeskTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *statusBox = new QGroupBox(tr("Local RustDesk Client Status"), page);
    auto *statusLayout = new QVBoxLayout(statusBox);
    m_rustDeskStatusLabel = new QLabel(statusBox);
    m_rustDeskStatusLabel->setWordWrap(true);
    statusLayout->addWidget(m_rustDeskStatusLabel);
    layout->addWidget(statusBox);

    auto *createRow = new QHBoxLayout;
    m_rustDeskDescEdit = new QLineEdit(page);
    m_rustDeskDescEdit->setPlaceholderText(tr("Optional backup note (e.g. 'Home relay setup')"));
    m_rustDeskBackupBtn = new QPushButton(tr("Create RustDesk Backup"), page);
    connect(m_rustDeskBackupBtn, &QPushButton::clicked, this, &BackupCenterDialog::createRustDeskBackup);
    createRow->addWidget(m_rustDeskDescEdit, 1);
    createRow->addWidget(m_rustDeskBackupBtn);
    layout->addLayout(createRow);

    m_rustDeskTable = new QTableWidget(page);
    configureReadOnlyTable(m_rustDeskTable, {tr("Created"), tr("Size"), tr("Peers"), tr("Server"), tr("Description")});
    m_rustDeskTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_rustDeskTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_rustDeskTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_rustDeskTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    connect(m_rustDeskTable, &QTableWidget::itemSelectionChanged, this, [this]() {
        m_rustDeskRestoreBtn->setEnabled(m_rustDeskTable->currentRow() >= 0);
    });
    layout->addWidget(m_rustDeskTable, 1);

    auto *actions = new QHBoxLayout;
    m_rustDeskRestoreBtn = new QPushButton(tr("Restore Selected"), page);
    m_rustDeskRestoreBtn->setEnabled(false);
    connect(m_rustDeskRestoreBtn, &QPushButton::clicked, this, &BackupCenterDialog::restoreSelectedRustDeskBackup);

    auto *importBtn = new QPushButton(tr("Import Archive..."), page);
    connect(importBtn, &QPushButton::clicked, this, &BackupCenterDialog::importRustDeskBackup);

    auto *openBtn = new QPushButton(tr("Open Backups Folder"), page);
    connect(openBtn, &QPushButton::clicked, this, &BackupCenterDialog::openRustDeskBackupsFolder);

    auto *refreshBtn = new QPushButton(tr("Refresh"), page);
    connect(refreshBtn, &QPushButton::clicked, this, &BackupCenterDialog::refreshRustDeskTab);

    actions->addWidget(m_rustDeskRestoreBtn);
    actions->addWidget(importBtn);
    actions->addWidget(openBtn);
    actions->addStretch();
    actions->addWidget(refreshBtn);
    layout->addLayout(actions);
    return page;
}

void BackupCenterDialog::populateRepoTable()
{
    m_repoTable->setSortingEnabled(false);
    m_repoTable->setRowCount(m_repoSummary.items.size());

    for (int i = 0; i < m_repoSummary.items.size(); ++i) {
        const RepoBackupItem &item = m_repoSummary.items.at(i);
        auto *nameItem = new QTableWidgetItem(item.name);
        nameItem->setToolTip(item.path);
        m_repoTable->setItem(i, 0, nameItem);
        m_repoTable->setItem(i, 1, new QTableWidgetItem(item.group.isEmpty() ? tr("(root)") : item.group));
        m_repoTable->setItem(i, 2, new QTableWidgetItem(item.branch));
        m_repoTable->setItem(i, 3, new QTableWidgetItem(item.commit));

        auto *remoteItem = new QTableWidgetItem(item.remoteUrl.isEmpty() ? tr("(no remote)") : item.remoteUrl);
        if (item.remoteUrl.isEmpty()) {
            remoteItem->setForeground(Qt::gray);
        }
        m_repoTable->setItem(i, 4, remoteItem);
    }

    m_repoTable->setSortingEnabled(true);
    m_repoTable->sortByColumn(0, Qt::AscendingOrder);
}

void BackupCenterDialog::filterRepoTable(const QString &query)
{
    const QString needle = query.trimmed().toLower();
    for (int r = 0; r < m_repoTable->rowCount(); ++r) {
        if (needle.isEmpty()) {
            m_repoTable->setRowHidden(r, false);
            continue;
        }
        bool match = false;
        for (int c = 0; c < m_repoTable->columnCount(); ++c) {
            if (QTableWidgetItem *it = m_repoTable->item(r, c)) {
                if (it->text().toLower().contains(needle)) {
                    match = true;
                    break;
                }
            }
        }
        m_repoTable->setRowHidden(r, !match);
    }
}

void BackupCenterDialog::backupReposNow()
{
    QString savedPath;
    QString err;
    if (RepoBackupManager::saveBackup(m_repoSummary, QString(), &savedPath, &err)) {
        QMessageBox::information(this, tr("Backup Complete"),
                                 tr("Saved repository list (%1 repos) to:\n%2\n\nCompanion clone script (.sh) was also generated.")
                                     .arg(m_repoSummary.totalRepos)
                                     .arg(savedPath));
    } else {
        QMessageBox::warning(this, tr("Backup Failed"), err);
    }
}

void BackupCenterDialog::exportReposAs()
{
    const QString defaultName = QStringLiteral("kore-repos-%1.sh")
                                    .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd")));
    const QString filePath = QFileDialog::getSaveFileName(
        this,
        tr("Export Repository List"),
        QDir::home().filePath(defaultName),
        tr("Shell Clone Script (*.sh);;JSON Manifest (*.json);;Markdown Summary (*.md)"));
    if (filePath.isEmpty()) {
        return;
    }

    QString err;
    if (RepoBackupManager::exportToFile(m_repoSummary, filePath, &err)) {
        QMessageBox::information(this, tr("Export Complete"),
                                 tr("Exported repository list to:\n%1").arg(filePath));
    } else {
        QMessageBox::warning(this, tr("Export Failed"), err);
    }
}

void BackupCenterDialog::openReposBackupsFolder()
{
    openOrCreateFolder(RepoBackupManager::defaultBackupsDir());
}

void BackupCenterDialog::refreshSshTab()
{
    const SshInspectionInfo info = ConfigBackupManager::inspectSsh();
    if (!info.exists) {
        m_sshStatusLabel->setText(tr("<b>Status:</b> ~/.ssh directory not found at <code>%1</code>.")
                                      .arg(info.sshDir.toHtmlEscaped()));
        m_sshBackupBtn->setEnabled(false);
    } else {
        QString text = tr("<b>Location:</b> <code>%1</code> &nbsp;|&nbsp; <b>Files:</b> %2 (%3)")
                           .arg(info.sshDir.toHtmlEscaped())
                           .arg(info.files.size())
                           .arg(ConfigBackupManager::formatSize(info.totalSizeBytes));
        if (!info.keyPairs.isEmpty()) {
            text += tr("<br><b>Key Pairs:</b> %1").arg(info.keyPairs.join(QStringLiteral(", ")).toHtmlEscaped());
        }
        if (!info.permissionsOk) {
            text += tr("<br><span style='color:#d97706;'><b>Warning:</b> %1</span>")
                        .arg(info.permissionWarning.toHtmlEscaped());
        }
        m_sshStatusLabel->setText(text);
        m_sshBackupBtn->setEnabled(true);
    }

    const QList<ConfigBackupEntry> entries = ConfigBackupManager::listSshBackups();
    m_sshTable->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        const ConfigBackupEntry &e = entries.at(i);
        auto *createdItem = new QTableWidgetItem(e.created.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
        createdItem->setData(kFilePathRole, e.filePath);
        createdItem->setToolTip(e.filePath);
        m_sshTable->setItem(i, 0, createdItem);
        m_sshTable->setItem(i, 1, new QTableWidgetItem(ConfigBackupManager::formatSize(e.sizeBytes)));
        m_sshTable->setItem(i, 2, new QTableWidgetItem(QString::number(e.files.size())));
        m_sshTable->setItem(i, 3, new QTableWidgetItem(e.platform));
        m_sshTable->setItem(i, 4, new QTableWidgetItem(e.description));
    }
    m_sshRestoreBtn->setEnabled(m_sshTable->currentRow() >= 0);
}

void BackupCenterDialog::createSshBackup()
{
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString dest = QDir(ConfigBackupManager::defaultSshBackupsDir())
                             .filePath(QStringLiteral("ssh-backup-%1.tar.gz").arg(ts));
    QString err;
    if (ConfigBackupManager::createSshBackup(QString(), dest, &err, m_sshDescEdit->text().trimmed())) {
        m_sshDescEdit->clear();
        refreshSshTab();
        QMessageBox::information(this, tr("SSH Backup Created"), tr("Saved SSH backup to:\n%1").arg(dest));
    } else {
        QMessageBox::warning(this, tr("SSH Backup Failed"), err);
    }
}

void BackupCenterDialog::restoreSelectedSshBackup()
{
    const QString archive = selectedArchivePath(m_sshTable);
    if (archive.isEmpty()) {
        return;
    }
    const auto answer = QMessageBox::question(
        this,
        tr("Restore SSH Configuration"),
        tr("Restore SSH files from:\n%1\n\nA rollback snapshot of your current ~/.ssh will be saved first, and strict POSIX permissions (0700/0600) will be applied.")
            .arg(archive));
    if (answer != QMessageBox::Yes) {
        return;
    }

    QString err;
    if (ConfigBackupManager::restoreSshBackup(archive, QString(), true, &err)) {
        refreshSshTab();
        QMessageBox::information(this, tr("SSH Restore Complete"), tr("SSH configuration restored successfully."));
    } else {
        QMessageBox::warning(this, tr("SSH Restore Failed"), err);
    }
}

void BackupCenterDialog::importSshBackup()
{
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Import SSH Backup Archive"), QDir::homePath(), tr("Backup Archives (*.tar.gz *.tgz)"));
    if (file.isEmpty()) {
        return;
    }
    const auto answer = QMessageBox::question(
        this, tr("Restore Imported SSH Archive"),
        tr("Restore SSH configuration from:\n%1\n\nA rollback snapshot of your current ~/.ssh will be saved first.").arg(file));
    if (answer != QMessageBox::Yes) {
        return;
    }
    QString err;
    if (ConfigBackupManager::restoreSshBackup(file, QString(), true, &err)) {
        refreshSshTab();
        QMessageBox::information(this, tr("SSH Restore Complete"), tr("SSH configuration restored successfully."));
    } else {
        QMessageBox::warning(this, tr("SSH Restore Failed"), err);
    }
}

void BackupCenterDialog::openSshBackupsFolder()
{
    openOrCreateFolder(ConfigBackupManager::defaultSshBackupsDir());
}

void BackupCenterDialog::refreshDotfilesTab()
{
    const QList<DotfileItemInfo> items = ConfigBackupManager::inspectDotfiles();
    m_dotfileStatusTable->setRowCount(items.size());
    for (int i = 0; i < items.size(); ++i) {
        const DotfileItemInfo &item = items.at(i);
        auto *nameItem = new QTableWidgetItem(item.name);
        nameItem->setData(kFilePathRole, item.fullPath);
        nameItem->setFlags(nameItem->flags() | Qt::ItemIsUserCheckable);
        nameItem->setCheckState(item.exists ? Qt::Checked : Qt::Unchecked);
        m_dotfileStatusTable->setItem(i, 0, nameItem);

        auto *statusItem = new QTableWidgetItem(item.exists ? tr("Found") : tr("Missing"));
        statusItem->setForeground(item.exists ? QColor(22, 163, 74) : Qt::gray);
        m_dotfileStatusTable->setItem(i, 1, statusItem);
        m_dotfileStatusTable->setItem(i, 2, new QTableWidgetItem(item.exists ? ConfigBackupManager::formatSize(item.sizeBytes) : QStringLiteral("-")));
        m_dotfileStatusTable->setItem(i, 3, new QTableWidgetItem(item.lastModified.isValid() ? item.lastModified.toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QStringLiteral("-")));
        m_dotfileStatusTable->setItem(i, 4, new QTableWidgetItem(item.fullPath));
    }

    const QList<ConfigBackupEntry> entries = ConfigBackupManager::listDotfilesBackups();
    m_dotfileBackupsTable->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        const ConfigBackupEntry &e = entries.at(i);
        auto *createdItem = new QTableWidgetItem(e.created.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
        createdItem->setData(kFilePathRole, e.filePath);
        createdItem->setToolTip(e.filePath);
        m_dotfileBackupsTable->setItem(i, 0, createdItem);
        m_dotfileBackupsTable->setItem(i, 1, new QTableWidgetItem(ConfigBackupManager::formatSize(e.sizeBytes)));
        m_dotfileBackupsTable->setItem(i, 2, new QTableWidgetItem(e.files.join(QStringLiteral(", "))));
        m_dotfileBackupsTable->setItem(i, 3, new QTableWidgetItem(e.platform));
        m_dotfileBackupsTable->setItem(i, 4, new QTableWidgetItem(e.description));
    }
    m_dotfileRestoreBtn->setEnabled(m_dotfileBackupsTable->currentRow() >= 0);
}

void BackupCenterDialog::previewSelectedDotfile()
{
    const int row = m_dotfileStatusTable->currentRow();
    if (row < 0) {
        QMessageBox::information(this, tr("Preview Dotfile"), tr("Select a file row first."));
        return;
    }
    const QString path = m_dotfileStatusTable->item(row, 0)->data(kFilePathRole).toString();
    QFile f(path);
    if (!f.exists() || !f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::information(this, tr("Preview Dotfile"), tr("File does not exist or cannot be read:\n%1").arg(path));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Preview: %1").arg(path));
    dlg.resize(680, 460);
    auto *layout = new QVBoxLayout(&dlg);
    auto *edit = new QPlainTextEdit(&dlg);
    edit->setReadOnly(true);
    edit->setPlainText(QString::fromUtf8(f.readAll()));
    layout->addWidget(edit);
    auto *closeBtn = new QPushButton(tr("Close"), &dlg);
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    layout->addWidget(closeBtn, 0, Qt::AlignRight);
    dlg.exec();
}

void BackupCenterDialog::createDotfilesBackup()
{
    QStringList selected;
    for (int i = 0; i < m_dotfileStatusTable->rowCount(); ++i) {
        QTableWidgetItem *item = m_dotfileStatusTable->item(i, 0);
        if (item && item->checkState() == Qt::Checked) {
            selected.append(item->text());
        }
    }
    if (selected.isEmpty()) {
        QMessageBox::warning(this, tr("No Files Selected"), tr("Check at least one config file to back up."));
        return;
    }

    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString dest = QDir(ConfigBackupManager::defaultDotfilesBackupsDir())
                             .filePath(QStringLiteral("dotfiles-backup-%1.tar.gz").arg(ts));
    QString err;
    if (ConfigBackupManager::createDotfilesBackup(selected, QString(), dest, &err, m_dotfileDescEdit->text().trimmed())) {
        m_dotfileDescEdit->clear();
        refreshDotfilesTab();
        QMessageBox::information(this, tr("Dotfiles Backup Created"), tr("Saved config backup to:\n%1").arg(dest));
    } else {
        QMessageBox::warning(this, tr("Dotfiles Backup Failed"), err);
    }
}

void BackupCenterDialog::restoreSelectedDotfilesBackup()
{
    const QString archive = selectedArchivePath(m_dotfileBackupsTable);
    if (archive.isEmpty()) {
        return;
    }
    const auto answer = QMessageBox::question(
        this,
        tr("Restore Shell & Git Configs"),
        tr("Restore config files from:\n%1\n\nExisting files will be snapshotted into a rollback archive first.").arg(archive));
    if (answer != QMessageBox::Yes) {
        return;
    }
    QString err;
    if (ConfigBackupManager::restoreDotfilesBackup(archive, QString(), QStringList(), true, &err)) {
        refreshDotfilesTab();
        QMessageBox::information(this, tr("Restore Complete"), tr("Shell & Git configs restored successfully."));
    } else {
        QMessageBox::warning(this, tr("Restore Failed"), err);
    }
}

void BackupCenterDialog::importDotfilesBackup()
{
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Import Dotfiles Backup Archive"), QDir::homePath(), tr("Backup Archives (*.tar.gz *.tgz)"));
    if (file.isEmpty()) {
        return;
    }
    const auto answer = QMessageBox::question(
        this, tr("Restore Imported Configs"),
        tr("Restore config files from:\n%1\n\nExisting files will be snapshotted first.").arg(file));
    if (answer != QMessageBox::Yes) {
        return;
    }
    QString err;
    if (ConfigBackupManager::restoreDotfilesBackup(file, QString(), QStringList(), true, &err)) {
        refreshDotfilesTab();
        QMessageBox::information(this, tr("Restore Complete"), tr("Shell & Git configs restored successfully."));
    } else {
        QMessageBox::warning(this, tr("Restore Failed"), err);
    }
}

void BackupCenterDialog::openDotfilesBackupsFolder()
{
    openOrCreateFolder(ConfigBackupManager::defaultDotfilesBackupsDir());
}

void BackupCenterDialog::refreshRustDeskTab()
{
    const RustDeskClientInfo info = RustDeskBackupManager::inspectConfig();
    if (!info.isInstalled) {
        m_rustDeskStatusLabel->setText(tr("<b>Status:</b> RustDesk config directory not found at <code>%1</code>.")
                                           .arg(info.configDir.toHtmlEscaped()));
        m_rustDeskBackupBtn->setEnabled(false);
    } else {
        const QString server = info.rendezvousServer.isEmpty() ? tr("default (public)") : info.rendezvousServer;
        const QString running = info.isRunning ? tr("Running (PID %1)").arg(info.runningPid) : tr("Not running");
        m_rustDeskStatusLabel->setText(
            tr("<b>Config:</b> <code>%1</code> &nbsp;|&nbsp; <b>State:</b> %2<br>"
               "<b>Server:</b> %3 &nbsp;|&nbsp; <b>Saved Peers:</b> %4")
                .arg(info.configDir.toHtmlEscaped(), running, server.toHtmlEscaped())
                .arg(info.peerCount));
        m_rustDeskBackupBtn->setEnabled(true);
    }

    const QList<RustDeskBackupEntry> entries = RustDeskBackupManager::listBackups();
    m_rustDeskTable->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        const RustDeskBackupEntry &e = entries.at(i);
        auto *createdItem = new QTableWidgetItem(e.created.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
        createdItem->setData(kFilePathRole, e.filePath);
        createdItem->setToolTip(e.filePath);
        m_rustDeskTable->setItem(i, 0, createdItem);
        m_rustDeskTable->setItem(i, 1, new QTableWidgetItem(RustDeskBackupManager::formatSize(e.sizeBytes)));
        m_rustDeskTable->setItem(i, 2, new QTableWidgetItem(QString::number(e.peerCount)));
        m_rustDeskTable->setItem(i, 3, new QTableWidgetItem(e.rendezvousServer.isEmpty() ? tr("default") : e.rendezvousServer));
        m_rustDeskTable->setItem(i, 4, new QTableWidgetItem(e.description));
    }
    m_rustDeskRestoreBtn->setEnabled(m_rustDeskTable->currentRow() >= 0);
}

void BackupCenterDialog::createRustDeskBackup()
{
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString dest = QDir(RustDeskBackupManager::defaultBackupsDir())
                             .filePath(QStringLiteral("rustdesk-backup-%1.tar.gz").arg(ts));
    QString err;
    if (RustDeskBackupManager::createBackup(QString(), dest, &err, m_rustDeskDescEdit->text().trimmed())) {
        m_rustDeskDescEdit->clear();
        refreshRustDeskTab();
        QMessageBox::information(this, tr("RustDesk Backup Created"), tr("Saved RustDesk backup to:\n%1").arg(dest));
    } else {
        QMessageBox::warning(this, tr("RustDesk Backup Failed"), err);
    }
}

void BackupCenterDialog::restoreSelectedRustDeskBackup()
{
    const QString archive = selectedArchivePath(m_rustDeskTable);
    if (archive.isEmpty()) {
        return;
    }
    const auto answer = QMessageBox::question(
        this,
        tr("Restore RustDesk Configuration"),
        tr("Restore RustDesk configuration from:\n%1\n\nA rollback snapshot will be saved first.").arg(archive));
    if (answer != QMessageBox::Yes) {
        return;
    }
    QString err;
    if (RustDeskBackupManager::restoreBackup(archive, QString(), true, &err)) {
        refreshRustDeskTab();
        QMessageBox::information(this, tr("RustDesk Restore Complete"), tr("RustDesk configuration restored successfully."));
    } else {
        QMessageBox::warning(this, tr("RustDesk Restore Failed"), err);
    }
}

void BackupCenterDialog::importRustDeskBackup()
{
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Import RustDesk Backup Archive"), QDir::homePath(), tr("Backup Archives (*.tar.gz *.tgz)"));
    if (file.isEmpty()) {
        return;
    }
    const auto answer = QMessageBox::question(
        this, tr("Restore Imported RustDesk Archive"),
        tr("Restore RustDesk configuration from:\n%1\n\nA rollback snapshot will be saved first.").arg(file));
    if (answer != QMessageBox::Yes) {
        return;
    }
    QString err;
    if (RustDeskBackupManager::restoreBackup(file, QString(), true, &err)) {
        refreshRustDeskTab();
        QMessageBox::information(this, tr("RustDesk Restore Complete"), tr("RustDesk configuration restored successfully."));
    } else {
        QMessageBox::warning(this, tr("RustDesk Restore Failed"), err);
    }
}

void BackupCenterDialog::openRustDeskBackupsFolder()
{
    openOrCreateFolder(RustDeskBackupManager::defaultBackupsDir());
}
