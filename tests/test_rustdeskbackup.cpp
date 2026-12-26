#include "RustDeskBackupManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

class TestRustDeskBackup : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void detectsDefaultConfigDir();
    void inspectsConfigMetadata();
    void createsValidBackupArchive();
    void restoresBackupCleanly();
    void createsPeersOnlyBackupArchive();
    void syncsPeersWithoutOverwritingIdentity();
    void handlesMissingSourceGracefully();
    void listsAndParsesBackups();
    void inspectsLiveClientIfPresent();

private:
    void createMockRustDeskDir(const QString &path);
    QTemporaryDir m_workDir;
};

void TestRustDeskBackup::initTestCase()
{
    QVERIFY(m_workDir.isValid());
}

void TestRustDeskBackup::cleanupTestCase()
{
}

void TestRustDeskBackup::createMockRustDeskDir(const QString &path)
{
    QDir dir(path);
    dir.mkpath(QStringLiteral("."));
    dir.mkpath(QStringLiteral("peers"));

    // Write mock RustDesk.toml
    QFile toml1(dir.filePath(QStringLiteral("RustDesk.toml")));
    QVERIFY(toml1.open(QIODevice::WriteOnly | QIODevice::Text));
    toml1.write(
        "enc_id = 'test_enc_id_12345'\n"
        "custom-rendezvous-server = 'relay.example.com'\n"
        "relay-server = 'relay.example.com:21117'\n"
        "api-server = 'https://api.example.com'\n"
        "key = 'test_server_public_key'\n"
    );
    toml1.close();

    // Write mock RustDesk2.toml
    QFile toml2(dir.filePath(QStringLiteral("RustDesk2.toml")));
    QVERIFY(toml2.open(QIODevice::WriteOnly | QIODevice::Text));
    toml2.write(
        "rendezvous_server = 'relay.example.com:21116'\n"
        "serial = 42\n"
        "[options]\n"
        "custom-rendezvous-server = 'relay.example.com'\n"
    );
    toml2.close();

    // Write mock peers
    QFile peer1(dir.filePath(QStringLiteral("peers/1001.toml")));
    QVERIFY(peer1.open(QIODevice::WriteOnly | QIODevice::Text));
    peer1.write("alias = 'Office Mac'\nusername = 'admin'\n");
    peer1.close();

    QFile peer2(dir.filePath(QStringLiteral("peers/1002.toml")));
    QVERIFY(peer2.open(QIODevice::WriteOnly | QIODevice::Text));
    peer2.write("alias = 'Lab Server'\nusername = 'root'\n");
    peer2.close();

    // Mock address book file
    QFile ab(dir.filePath(QStringLiteral("RustDesk_ab")));
    QVERIFY(ab.open(QIODevice::WriteOnly));
    ab.write("binary_tag_address_book_data");
    ab.close();
}

void TestRustDeskBackup::detectsDefaultConfigDir()
{
    const QString configDir = RustDeskBackupManager::defaultRustDeskConfigDir();
    QVERIFY(!configDir.isEmpty());
#if defined(Q_OS_MACOS)
    QVERIFY(configDir.contains(QStringLiteral("com.carriez.RustDesk")));
#elif defined(Q_OS_WIN)
    QVERIFY(configDir.contains(QStringLiteral("RustDesk")));
#elif defined(Q_OS_LINUX)
    QVERIFY(configDir.contains(QStringLiteral("rustdesk")));
#endif
}

void TestRustDeskBackup::inspectsConfigMetadata()
{
    const QString mockDir = m_workDir.filePath(QStringLiteral("mock_rustdesk"));
    createMockRustDeskDir(mockDir);

    RustDeskClientInfo info = RustDeskBackupManager::inspectConfig(mockDir);
    QVERIFY(info.isInstalled);
    QCOMPARE(info.rendezvousServer, QStringLiteral("relay.example.com:21116"));
    QCOMPARE(info.relayServer, QStringLiteral("relay.example.com:21117"));
    QCOMPARE(info.apiServer, QStringLiteral("https://api.example.com"));
    QCOMPARE(info.serverKey, QStringLiteral("test_server_public_key"));
    QCOMPARE(info.peerCount, 2);
    QVERIFY(info.peerIds.contains(QStringLiteral("1001")));
    QVERIFY(info.peerIds.contains(QStringLiteral("1002")));
}

void TestRustDeskBackup::createsValidBackupArchive()
{
    const QString mockDir = m_workDir.filePath(QStringLiteral("mock_rustdesk"));
    const QString archivePath = m_workDir.filePath(QStringLiteral("backups/backup_test.tar.gz"));

    QString errorMsg;
    bool ok = RustDeskBackupManager::createBackup(mockDir, archivePath, &errorMsg, QStringLiteral("Test backup"));
    QVERIFY2(ok, qPrintable(errorMsg));
    QVERIFY(QFile::exists(archivePath));

    QJsonObject manifest;
    ok = RustDeskBackupManager::readManifest(archivePath, manifest, &errorMsg);
    QVERIFY2(ok, qPrintable(errorMsg));
    QCOMPARE(manifest[QStringLiteral("app")].toString(), QStringLiteral("kore"));
    QCOMPARE(manifest[QStringLiteral("type")].toString(), QStringLiteral("rustdesk_client_backup"));
    QCOMPARE(manifest[QStringLiteral("peer_count")].toInt(), 2);
    QCOMPARE(manifest[QStringLiteral("description")].toString(), QStringLiteral("Test backup"));
}

void TestRustDeskBackup::restoresBackupCleanly()
{
    const QString archivePath = m_workDir.filePath(QStringLiteral("backups/backup_test.tar.gz"));
    const QString restoreTarget = m_workDir.filePath(QStringLiteral("restored_client"));

    QString errorMsg;
    bool ok = RustDeskBackupManager::restoreBackup(archivePath, restoreTarget, false, &errorMsg);
    QVERIFY2(ok, qPrintable(errorMsg));

    QDir target(restoreTarget);
    QVERIFY(target.exists(QStringLiteral("RustDesk.toml")));
    QVERIFY(target.exists(QStringLiteral("RustDesk2.toml")));
    QVERIFY(target.exists(QStringLiteral("RustDesk_ab")));
    QVERIFY(target.exists(QStringLiteral("peers/1001.toml")));
    QVERIFY(target.exists(QStringLiteral("peers/1002.toml")));

    // Manifest should not be restored into the operational RustDesk folder
    QVERIFY(!target.exists(QStringLiteral("manifest.json")));

    // Content check
    QFile peerFile(target.filePath(QStringLiteral("peers/1001.toml")));
    QVERIFY(peerFile.open(QIODevice::ReadOnly));
    const QString content = QString::fromUtf8(peerFile.readAll());
    QVERIFY(content.contains(QStringLiteral("Office Mac")));
}

void TestRustDeskBackup::createsPeersOnlyBackupArchive()
{
    const QString mockDir = m_workDir.filePath(QStringLiteral("mock_rustdesk"));
    const QString archivePath = m_workDir.filePath(QStringLiteral("backups/peers_test.tar.gz"));

    QString errorMsg;
    bool ok = RustDeskBackupManager::createBackup(
        mockDir, archivePath, &errorMsg, QStringLiteral("Peers only"), RustDeskBackupScope::PeersOnly);
    QVERIFY2(ok, qPrintable(errorMsg));
    QVERIFY(QFile::exists(archivePath));

    QJsonObject manifest;
    ok = RustDeskBackupManager::readManifest(archivePath, manifest, &errorMsg);
    QVERIFY2(ok, qPrintable(errorMsg));
    QCOMPARE(manifest[QStringLiteral("scope")].toString(), QStringLiteral("peers"));
    QCOMPARE(manifest[QStringLiteral("peer_count")].toInt(), 2);

    const QString files = QString::fromUtf8(QJsonDocument(manifest[QStringLiteral("files")].toArray()).toJson());
    QVERIFY(files.contains(QStringLiteral("peers/1001.toml")));
    QVERIFY(files.contains(QStringLiteral("RustDesk_ab")));
    QVERIFY(!files.contains(QStringLiteral("RustDesk.toml")));
    QVERIFY(!files.contains(QStringLiteral("RustDesk2.toml")));
}

void TestRustDeskBackup::syncsPeersWithoutOverwritingIdentity()
{
    const QString targetPath = m_workDir.filePath(QStringLiteral("target_machine"));
    QDir target(targetPath);
    target.mkpath(QStringLiteral("peers"));

    // Create target machine identity and an existing local peer
    QFile targetToml(target.filePath(QStringLiteral("RustDesk.toml")));
    QVERIFY(targetToml.open(QIODevice::WriteOnly | QIODevice::Text));
    targetToml.write("enc_id = 'target_unique_id'\n");
    targetToml.close();

    QFile localPeer(target.filePath(QStringLiteral("peers/9999.toml")));
    QVERIFY(localPeer.open(QIODevice::WriteOnly | QIODevice::Text));
    localPeer.write("alias = 'Local Only'\n");
    localPeer.close();

    // Sync peers from a FULL backup archive — must NOT overwrite RustDesk.toml or remove 9999.toml
    const QString fullArchive = m_workDir.filePath(QStringLiteral("backups/backup_test.tar.gz"));
    QString errorMsg;
    bool ok = RustDeskBackupManager::restoreBackup(
        fullArchive, targetPath, false, &errorMsg, RustDeskBackupScope::PeersOnly);
    QVERIFY2(ok, qPrintable(errorMsg));

    QVERIFY(target.exists(QStringLiteral("peers/1001.toml")));
    QVERIFY(target.exists(QStringLiteral("peers/1002.toml")));
    QVERIFY(target.exists(QStringLiteral("peers/9999.toml")));
    QVERIFY(target.exists(QStringLiteral("RustDesk_ab")));
    QVERIFY(!target.exists(QStringLiteral("RustDesk2.toml")));

    QVERIFY(targetToml.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString idContent = QString::fromUtf8(targetToml.readAll());
    targetToml.close();
    QVERIFY(idContent.contains(QStringLiteral("target_unique_id")));
    QVERIFY(!idContent.contains(QStringLiteral("test_enc_id_12345")));
}

void TestRustDeskBackup::handlesMissingSourceGracefully()
{
    QString err;
    bool ok = RustDeskBackupManager::createBackup(QStringLiteral("/path/does/not/exist/12345"),
                                                 m_workDir.filePath(QStringLiteral("fail.tar.gz")),
                                                 &err);
    QVERIFY(!ok);
    QVERIFY(!err.isEmpty());
}

void TestRustDeskBackup::listsAndParsesBackups()
{
    const QString backupsDir = m_workDir.filePath(QStringLiteral("backups"));
    QList<RustDeskBackupEntry> list = RustDeskBackupManager::listBackups(backupsDir);
    QVERIFY(list.size() >= 2);

    bool foundFull = false;
    bool foundPeers = false;
    for (const RustDeskBackupEntry &entry : list) {
        if (entry.fileName == QStringLiteral("backup_test.tar.gz")) {
            foundFull = true;
            QVERIFY(entry.isValid);
            QCOMPARE(entry.scope, QStringLiteral("full"));
            QCOMPARE(entry.peerCount, 2);
            QCOMPARE(entry.description, QStringLiteral("Test backup"));
            QVERIFY(entry.sizeBytes > 0);
        } else if (entry.fileName == QStringLiteral("peers_test.tar.gz")) {
            foundPeers = true;
            QVERIFY(entry.isValid);
            QCOMPARE(entry.scope, QStringLiteral("peers"));
            QCOMPARE(entry.peerCount, 2);
        }
    }
    QVERIFY(foundFull);
    QVERIFY(foundPeers);
}

void TestRustDeskBackup::inspectsLiveClientIfPresent()
{
    const QString realDir = RustDeskBackupManager::defaultRustDeskConfigDir();
    if (QDir(realDir).exists()) {
        RustDeskClientInfo realInfo = RustDeskBackupManager::inspectConfig(realDir);
        QVERIFY(realInfo.isInstalled);
        // Ensure peer detection matches files on disk
        QDir peersDir(QDir(realDir).filePath(QStringLiteral("peers")));
        if (peersDir.exists()) {
            const int fileCount = peersDir.entryList({QStringLiteral("*.toml")}, QDir::Files).size();
            QCOMPARE(realInfo.peerCount, fileCount);
        }
    }
}

QTEST_MAIN(TestRustDeskBackup)
#include "test_rustdeskbackup.moc"
