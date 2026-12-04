#include "ConfigBackupManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

class TestConfigBackup : public QObject
{
    Q_OBJECT

private slots:
    void inspectsSshDirectory();
    void createsAndRestoresSshBackup();
    void inspectsDotfiles();
    void createsAndRestoresDotfilesBackup();
    void parsesSshConfigAndConfigDHosts();

private:
    static void writeFile(const QString &path, const QByteArray &content);
    static QByteArray readFile(const QString &path);
};

void TestConfigBackup::writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
    file.close();
}

QByteArray TestConfigBackup::readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QByteArray();
    }
    return file.readAll();
}

void TestConfigBackup::inspectsSshDirectory()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString sshDir = tmp.path() + QStringLiteral("/.ssh");
    const SshInspectionInfo missing = ConfigBackupManager::inspectSsh(sshDir);
    QVERIFY(!missing.exists);

    writeFile(sshDir + QStringLiteral("/id_ed25519"), "PRIVATE_KEY");
    writeFile(sshDir + QStringLiteral("/id_ed25519.pub"), "ssh-ed25519 AAAA test@host\n");
    writeFile(sshDir + QStringLiteral("/config"), "Host example\n  HostName example.com\n");

    const SshInspectionInfo present = ConfigBackupManager::inspectSsh(sshDir);
    QVERIFY(present.exists);
    QCOMPARE(present.files.size(), 3);
    QCOMPARE(present.keyPairs, QStringList{QStringLiteral("id_ed25519")});
    QVERIFY(present.totalSizeBytes > 0);
}

void TestConfigBackup::createsAndRestoresSshBackup()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString srcSsh = tmp.path() + QStringLiteral("/src_ssh");
    const QString dstSsh = tmp.path() + QStringLiteral("/dst_ssh");
    const QString archive = tmp.path() + QStringLiteral("/ssh-backup.tar.gz");

    writeFile(srcSsh + QStringLiteral("/id_rsa"), "SECRET");
    writeFile(srcSsh + QStringLiteral("/id_rsa.pub"), "PUBLIC");
    writeFile(srcSsh + QStringLiteral("/config"), "Host *\n  AddKeysToAgent yes\n");

    QString err;
    QVERIFY2(ConfigBackupManager::createSshBackup(srcSsh, archive, &err, QStringLiteral("unit test")),
             qPrintable(err));
    QVERIFY(QFileInfo::exists(archive));

    QJsonObject manifest;
    QVERIFY2(ConfigBackupManager::readManifest(archive, manifest, &err), qPrintable(err));
    QCOMPARE(manifest.value(QStringLiteral("kind")).toString(), QStringLiteral("ssh"));
    QCOMPARE(manifest.value(QStringLiteral("description")).toString(), QStringLiteral("unit test"));

    QVERIFY2(ConfigBackupManager::restoreSshBackup(archive, dstSsh, false, &err), qPrintable(err));
    QCOMPARE(readFile(dstSsh + QStringLiteral("/id_rsa")), QByteArray("SECRET"));
    QCOMPARE(readFile(dstSsh + QStringLiteral("/id_rsa.pub")), QByteArray("PUBLIC"));
    QCOMPARE(readFile(dstSsh + QStringLiteral("/config")), QByteArray("Host *\n  AddKeysToAgent yes\n"));

#ifndef Q_OS_WIN
    const QFileDevice::Permissions privPerms = QFileInfo(dstSsh + QStringLiteral("/id_rsa")).permissions();
    QVERIFY(privPerms & QFileDevice::ReadOwner);
    QVERIFY(!(privPerms & QFileDevice::ReadGroup));
    QVERIFY(!(privPerms & QFileDevice::ReadOther));
#endif
}

void TestConfigBackup::inspectsDotfiles()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    writeFile(tmp.path() + QStringLiteral("/.zshrc"), "export PATH=$HOME/bin:$PATH\n");
    writeFile(tmp.path() + QStringLiteral("/.gitconfig"), "[user]\n  name = Kore\n");

    const QList<DotfileItemInfo> items = ConfigBackupManager::inspectDotfiles(tmp.path());
    QCOMPARE(items.size(), 3);
    QCOMPARE(items[0].name, QStringLiteral(".bashrc"));
    QVERIFY(!items[0].exists);
    QCOMPARE(items[1].name, QStringLiteral(".zshrc"));
    QVERIFY(items[1].exists);
    QCOMPARE(items[2].name, QStringLiteral(".gitconfig"));
    QVERIFY(items[2].exists);
}

void TestConfigBackup::createsAndRestoresDotfilesBackup()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString srcHome = tmp.path() + QStringLiteral("/src_home");
    const QString dstHome = tmp.path() + QStringLiteral("/dst_home");
    const QString archive = tmp.path() + QStringLiteral("/dotfiles-backup.tar.gz");

    writeFile(srcHome + QStringLiteral("/.bashrc"), "# bashrc\n");
    writeFile(srcHome + QStringLiteral("/.zshrc"), "# zshrc\n");
    writeFile(srcHome + QStringLiteral("/.gitconfig"), "[user]\n\tname = Test\n");

    QString err;
    QVERIFY2(ConfigBackupManager::createDotfilesBackup(
                 {QStringLiteral(".bashrc"), QStringLiteral(".zshrc"), QStringLiteral(".gitconfig")},
                 srcHome, archive, &err, QStringLiteral("dotfiles test")),
             qPrintable(err));

    QVERIFY2(ConfigBackupManager::restoreDotfilesBackup(
                 archive, dstHome, {QStringLiteral(".zshrc"), QStringLiteral(".gitconfig")}, false, &err),
             qPrintable(err));

    QVERIFY(!QFileInfo::exists(dstHome + QStringLiteral("/.bashrc")));
    QCOMPARE(readFile(dstHome + QStringLiteral("/.zshrc")), QByteArray("# zshrc\n"));
    QCOMPARE(readFile(dstHome + QStringLiteral("/.gitconfig")), QByteArray("[user]\n\tname = Test\n"));
}

void TestConfigBackup::parsesSshConfigAndConfigDHosts()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString sshDir = tmp.path() + QStringLiteral("/.ssh");
    writeFile(sshDir + QStringLiteral("/config"),
              "Host github\n"
              "  HostName github.com\n"
              "  User git\n"
              "Host *\n"
              "  ServerAliveInterval 60\n");
    writeFile(sshDir + QStringLiteral("/config.d/work"),
              "Host prod-api staging-api\n"
              "  HostName 10.0.1.50\n"
              "  User deploy\n"
              "  Port 2222\n"
              "  IdentityFile ~/.ssh/id_work\n");

    const QList<SshHostEntry> hosts = ConfigBackupManager::parseSshHosts(sshDir);
    QCOMPARE(hosts.size(), 3);
    QCOMPARE(hosts[0].alias, QStringLiteral("github"));
    QCOMPARE(hosts[0].group, QStringLiteral("config"));
    QCOMPARE(hosts[0].hostName, QStringLiteral("github.com"));
    QCOMPARE(hosts[1].alias, QStringLiteral("prod-api"));
    QCOMPARE(hosts[1].group, QStringLiteral("work"));
    QCOMPARE(hosts[1].port, QStringLiteral("2222"));
    QCOMPARE(hosts[2].alias, QStringLiteral("staging-api"));
    QCOMPARE(hosts[2].group, QStringLiteral("work"));
}

QTEST_APPLESS_MAIN(TestConfigBackup)
#include "test_configbackup.moc"
