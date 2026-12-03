#include "RustDeskBackupDialog.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTextEdit>
#include <QUrl>
#include <QVBoxLayout>

RustDeskBackupDialog::RustDeskBackupDialog(QWidget *parent)
    : QDialog(parent)
{
    buildUi();
    refreshStatusAndBackups();
}

void RustDeskBackupDialog::buildUi()
{
    setWindowTitle(tr("RustDesk Client Backup & Migration"));
    resize(760, 560);

    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(12);

    // 1. Status overview card
    auto *statusGroup = new QGroupBox(tr("Active RustDesk Client"), this);
    auto *statusLayout = new QVBoxLayout(statusGroup);
    statusLayout->setSpacing(6);

    auto *headerRow = new QHBoxLayout;
    m_statusIcon = new QLabel(statusGroup);
    m_statusText = new QLabel(statusGroup);
    QFont statusFont = m_statusText->font();
    statusFont.setBold(true);
    m_statusText->setFont(statusFont);
    headerRow->addWidget(m_statusIcon);
    headerRow->addWidget(m_statusText, 1);

    m_refreshBtn = new QPushButton(tr("Refresh"), statusGroup);
    connect(m_refreshBtn, &QPushButton::clicked, this, &RustDeskBackupDialog::refreshStatusAndBackups);
    headerRow->addWidget(m_refreshBtn);
    statusLayout->addLayout(headerRow);

    // Warning banner (shown when RustDesk is actively running)
    m_warningBanner = new QLabel(statusGroup);
    m_warningBanner->setWordWrap(true);
    m_warningBanner->setStyleSheet(QStringLiteral(
        "QLabel { background: #ffeaa7; color: #d63031; border: 1px solid #fdcb6e; "
        "border-radius: 4px; padding: 6px; font-weight: bold; }"));
    m_warningBanner->hide();
    statusLayout->addWidget(m_warningBanner);

    m_configPathLabel = new QLabel(statusGroup);
    m_configPathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusLayout->addWidget(m_configPathLabel);

    auto *metaRow = new QHBoxLayout;
    m_serverLabel = new QLabel(statusGroup);
    m_serverLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_peersLabel = new QLabel(statusGroup);
    metaRow->addWidget(m_serverLabel);
    metaRow->addSpacing(20);
    metaRow->addWidget(m_peersLabel);
    metaRow->addStretch();
    statusLayout->addLayout(metaRow);

    mainLayout->addWidget(statusGroup);

    // 2. Backups table and details splitter
    auto *backupsGroup = new QGroupBox(tr("Available Backups"), this);
    auto *backupsLayout = new QVBoxLayout(backupsGroup);

    auto *splitter = new QSplitter(Qt::Vertical, backupsGroup);

    m_table = new QTableWidget(splitter);
    m_table->setColumnCount(5);
    m_table->setHorizontalHeaderLabels({tr("Date"), tr("Archive / Name"), tr("Peers"), tr("Server"), tr("Size")});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &RustDeskBackupDialog::onSelectionChanged);
    splitter->addWidget(m_table);

    m_detailsView = new QTextEdit(splitter);
    m_detailsView->setReadOnly(true);
    m_detailsView->setMaximumHeight(110);
    m_detailsView->setPlaceholderText(tr("Select a backup to view manifest details."));
    splitter->addWidget(m_detailsView);
    splitter->setSizes({260, 90});

    backupsLayout->addWidget(splitter);
    mainLayout->addWidget(backupsGroup, 1);

    // 3. Actions toolbar
    auto *actionRow = new QHBoxLayout;
    m_backupBtn = new QPushButton(tr("Backup Now..."), this);
    m_backupBtn->setStyleSheet(QStringLiteral("font-weight: bold;"));
    connect(m_backupBtn, &QPushButton::clicked, this, &RustDeskBackupDialog::createBackup);
    actionRow->addWidget(m_backupBtn);

    m_restoreBtn = new QPushButton(tr("Restore Selected"), this);
    m_restoreBtn->setEnabled(false);
    connect(m_restoreBtn, &QPushButton::clicked, this, &RustDeskBackupDialog::restoreSelectedBackup);
    actionRow->addWidget(m_restoreBtn);

    m_importBtn = new QPushButton(tr("Import Archive..."), this);
    connect(m_importBtn, &QPushButton::clicked, this, &RustDeskBackupDialog::importAndRestoreBackup);
    actionRow->addWidget(m_importBtn);

    m_deleteBtn = new QPushButton(tr("Delete"), this);
    m_deleteBtn->setEnabled(false);
    connect(m_deleteBtn, &QPushButton::clicked, this, &RustDeskBackupDialog::deleteSelectedBackup);
    actionRow->addWidget(m_deleteBtn);

    actionRow->addStretch();

    m_openFolderBtn = new QPushButton(tr("Open Backups Folder"), this);
    connect(m_openFolderBtn, &QPushButton::clicked, this, &RustDeskBackupDialog::openBackupsFolder);
    actionRow->addWidget(m_openFolderBtn);

    auto *closeBtn = new QPushButton(tr("Close"), this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    actionRow->addWidget(closeBtn);

    mainLayout->addLayout(actionRow);
}

void RustDeskBackupDialog::refreshStatusAndBackups()
{
    m_clientInfo = RustDeskBackupManager::inspectConfig();
    updateStatusCard();
    populateBackupsTable();
}

void RustDeskBackupDialog::updateStatusCard()
{
    if (!m_clientInfo.isInstalled) {
        m_statusText->setText(tr("RustDesk client configuration not detected."));
        m_statusText->setStyleSheet(QStringLiteral("color: #e67e22;"));
        m_configPathLabel->setText(tr("Expected location: %1").arg(m_clientInfo.configDir));
        m_serverLabel->setText(QString());
        m_peersLabel->setText(QString());
        m_warningBanner->hide();
        m_backupBtn->setEnabled(false);
        return;
    }

    m_backupBtn->setEnabled(true);
    m_statusText->setText(tr("RustDesk client detected"));
    m_statusText->setStyleSheet(QStringLiteral("color: #27ae60;"));
    m_configPathLabel->setText(tr("Location: %1").arg(m_clientInfo.configDir));

    const QString srv = m_clientInfo.rendezvousServer.isEmpty() ? tr("Default / Official") : m_clientInfo.rendezvousServer;
    m_serverLabel->setText(tr("Server: %1").arg(srv));
    m_peersLabel->setText(tr("Known Peers: %1").arg(m_clientInfo.peerCount));

    if (m_clientInfo.isRunning) {
        m_warningBanner->setText(tr("⚠️ Warning: RustDesk is currently running (PID %1). Close RustDesk before restoring a backup to ensure configuration changes apply cleanly.")
                                .arg(m_clientInfo.runningPid));
        m_warningBanner->show();
    } else {
        m_warningBanner->hide();
    }
}

void RustDeskBackupDialog::populateBackupsTable()
{
    m_backups = RustDeskBackupManager::listBackups();
    m_table->setRowCount(m_backups.size());

    for (int i = 0; i < m_backups.size(); ++i) {
        const RustDeskBackupEntry &entry = m_backups.at(i);

        auto *dateItem = new QTableWidgetItem(entry.created.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
        auto *nameItem = new QTableWidgetItem(entry.fileName);
        nameItem->setToolTip(entry.filePath);

        auto *peersItem = new QTableWidgetItem(entry.isValid ? QString::number(entry.peerCount) : tr("?"));
        peersItem->setTextAlignment(Qt::AlignCenter);

        const QString srv = entry.rendezvousServer.isEmpty() ? (entry.isValid ? tr("Official") : tr("?")) : entry.rendezvousServer;
        auto *serverItem = new QTableWidgetItem(srv);

        auto *sizeItem = new QTableWidgetItem(RustDeskBackupManager::formatSize(entry.sizeBytes));
        sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);

        m_table->setItem(i, 0, dateItem);
        m_table->setItem(i, 1, nameItem);
        m_table->setItem(i, 2, peersItem);
        m_table->setItem(i, 3, serverItem);
        m_table->setItem(i, 4, sizeItem);
    }

    onSelectionChanged();
}

void RustDeskBackupDialog::onSelectionChanged()
{
    const int row = m_table->currentRow();
    const bool hasSelection = (row >= 0 && row < m_backups.size());

    m_restoreBtn->setEnabled(hasSelection);
    m_deleteBtn->setEnabled(hasSelection);

    if (!hasSelection) {
        m_detailsView->clear();
        return;
    }

    const RustDeskBackupEntry &entry = m_backups.at(row);
    QString text;
    text += tr("File: %1\nPath: %2\nCreated: %3\nSize: %4\nPlatform: %5\n")
            .arg(entry.fileName)
            .arg(entry.filePath)
            .arg(entry.created.toString())
            .arg(RustDeskBackupManager::formatSize(entry.sizeBytes))
            .arg(entry.platform.isEmpty() ? tr("Unknown") : entry.platform);

    if (!entry.description.isEmpty()) {
        text += tr("Description: %1\n").arg(entry.description);
    }

    if (!entry.files.isEmpty()) {
        text += tr("Files (%1): %2").arg(entry.files.size()).arg(entry.files.join(QStringLiteral(", ")));
    }

    m_detailsView->setPlainText(text);
}

void RustDeskBackupDialog::createBackup()
{
    bool ok = false;
    const QString desc = QInputDialog::getText(
        this,
        tr("Create RustDesk Backup"),
        tr("Backup note or description (optional):"),
        QLineEdit::Normal,
        QString(),
        &ok);

    if (!ok) {
        return;
    }

    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss"));
    const QString destArchive = RustDeskBackupManager::defaultBackupsDir() +
                               QStringLiteral("/rustdesk-backup-%1.tar.gz").arg(timestamp);

    QString errorMessage;
    if (!RustDeskBackupManager::createBackup(m_clientInfo.configDir, destArchive, &errorMessage, desc)) {
        QMessageBox::critical(this, tr("Backup Failed"), errorMessage);
        return;
    }

    QMessageBox::information(
        this,
        tr("Backup Succeeded"),
        tr("Successfully saved RustDesk backup to:\n%1").arg(destArchive));

    populateBackupsTable();
}

void RustDeskBackupDialog::restoreSelectedBackup()
{
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_backups.size()) {
        return;
    }

    const RustDeskBackupEntry &entry = m_backups.at(row);

    // Check if RustDesk is running
    qint64 pid = 0;
    if (RustDeskBackupManager::isRustDeskRunning(&pid)) {
        const auto reply = QMessageBox::warning(
            this,
            tr("RustDesk Is Running"),
            tr("RustDesk process is currently running (PID %1).\n\n"
               "Restoring now may cause configuration conflicts or files being overwritten on RustDesk exit.\n\n"
               "Do you still want to proceed with the restore?").arg(pid),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);

        if (reply != QMessageBox::Yes) {
            return;
        }
    }

    const auto confirm = QMessageBox::question(
        this,
        tr("Confirm Restore"),
        tr("Are you sure you want to restore '%1'?\n\n"
           "Your active client configuration will be replaced with this backup. "
           "A safety rollback snapshot of your current settings will be created automatically.").arg(entry.fileName),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);

    if (confirm != QMessageBox::Yes) {
        return;
    }

    QString errorMessage;
    if (!RustDeskBackupManager::restoreBackup(entry.filePath, m_clientInfo.configDir, true, &errorMessage)) {
        QMessageBox::critical(this, tr("Restore Failed"), errorMessage);
        return;
    }

    QMessageBox::information(
        this,
        tr("Restore Complete"),
        tr("RustDesk client configuration restored successfully from:\n%1").arg(entry.fileName));

    refreshStatusAndBackups();
}

void RustDeskBackupDialog::importAndRestoreBackup()
{
    const QString archivePath = QFileDialog::getOpenFileName(
        this,
        tr("Import and Restore RustDesk Backup"),
        QDir::homePath(),
        tr("RustDesk Backups (*.tar.gz *.tgz);;All Files (*)"));

    if (archivePath.isEmpty()) {
        return;
    }

    QJsonObject manifest;
    QString err;
    if (!RustDeskBackupManager::readManifest(archivePath, manifest, &err)) {
        QMessageBox::critical(this, tr("Invalid Backup File"),
                              tr("Could not read backup manifest: %1").arg(err));
        return;
    }

    const int peerCount = manifest[QStringLiteral("peer_count")].toInt();
    const QString server = manifest[QStringLiteral("rendezvous_server")].toString();

    const auto reply = QMessageBox::question(
        this,
        tr("Import Backup"),
        tr("Backup details:\n"
           "• Peers: %1\n"
           "• Server: %2\n\n"
           "Restore this backup now?").arg(peerCount).arg(server.isEmpty() ? tr("Official") : server),
        QMessageBox::Yes | QMessageBox::No);

    if (reply != QMessageBox::Yes) {
        return;
    }

    if (!RustDeskBackupManager::restoreBackup(archivePath, m_clientInfo.configDir, true, &err)) {
        QMessageBox::critical(this, tr("Restore Failed"), err);
        return;
    }

    // Also copy archive into local backups folder if not already there
    const QString baseName = QFileInfo(archivePath).fileName();
    const QString localCopy = RustDeskBackupManager::defaultBackupsDir() + QStringLiteral("/") + baseName;
    if (!QFile::exists(localCopy) && archivePath != localCopy) {
        QFile::copy(archivePath, localCopy);
    }

    QMessageBox::information(this, tr("Restore Complete"), tr("Backup imported and restored successfully."));
    refreshStatusAndBackups();
}

void RustDeskBackupDialog::openBackupsFolder()
{
    const QString folder = RustDeskBackupManager::defaultBackupsDir();
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void RustDeskBackupDialog::deleteSelectedBackup()
{
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_backups.size()) {
        return;
    }

    const RustDeskBackupEntry &entry = m_backups.at(row);
    const auto confirm = QMessageBox::question(
        this,
        tr("Delete Backup"),
        tr("Delete backup archive '%1'? This cannot be undone.").arg(entry.fileName),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);

    if (confirm == QMessageBox::Yes) {
        QFile::remove(entry.filePath);
        populateBackupsTable();
    }
}
