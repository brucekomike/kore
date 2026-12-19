#pragma once

#include "RustDeskBackupManager.h"

#include <QDialog>

QT_BEGIN_NAMESPACE
class QLabel;
class QPushButton;
class QTableWidget;
class QTextEdit;
class QProgressBar;
QT_END_NAMESPACE

// Dialog interface allowing users to view detected RustDesk status, create
// full configuration backups, restore from an archive, and manage saved backups.
class RustDeskBackupDialog : public QDialog
{
    Q_OBJECT

public:
    explicit RustDeskBackupDialog(QWidget *parent = nullptr);

private slots:
    void refreshStatusAndBackups();
    void createBackup();
    void createPeersBackup();
    void restoreSelectedBackup();
    void syncSelectedPeers();
    void importAndRestoreBackup();
    void openBackupsFolder();
    void deleteSelectedBackup();
    void onSelectionChanged();

private:
    void buildUi();
    void updateStatusCard();
    void populateBackupsTable();
    void performBackup(RustDeskBackupScope scope);
    void performRestore(const RustDeskBackupEntry &entry, RustDeskBackupScope scope);

    RustDeskClientInfo m_clientInfo;
    QList<RustDeskBackupEntry> m_backups;

    QLabel *m_statusIcon = nullptr;
    QLabel *m_statusText = nullptr;
    QLabel *m_warningBanner = nullptr;
    QLabel *m_configPathLabel = nullptr;
    QLabel *m_serverLabel = nullptr;
    QLabel *m_peersLabel = nullptr;

    QTableWidget *m_table = nullptr;
    QTextEdit *m_detailsView = nullptr;

    QPushButton *m_backupBtn = nullptr;
    QPushButton *m_backupPeersBtn = nullptr;
    QPushButton *m_restoreBtn = nullptr;
    QPushButton *m_syncPeersBtn = nullptr;
    QPushButton *m_importBtn = nullptr;
    QPushButton *m_deleteBtn = nullptr;
    QPushButton *m_openFolderBtn = nullptr;
    QPushButton *m_refreshBtn = nullptr;
};
