#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

// Inspection summary for the user's ~/.ssh directory.
struct SshInspectionInfo
{
    bool exists = false;
    QString sshDir;
    QStringList files;
    QStringList keyPairs;
    qint64 totalSizeBytes = 0;
    bool permissionsOk = true;
    QString permissionWarning;
};

// Metadata for a single tracked dotfile (e.g. .bashrc, .zshrc, .gitconfig).
struct DotfileItemInfo
{
    QString name;
    QString fullPath;
    bool exists = false;
    qint64 sizeBytes = 0;
    QDateTime lastModified;
};

// Parsed SSH host entry from ~/.ssh/config or ~/.ssh/config.d/*.
struct SshHostEntry
{
    QString alias;
    QString group;
    QString hostName;
    QString user;
    QString port;
    QString identityFile;
    QString sourceFile;
};

// Metadata for a saved SSH or dotfiles backup archive.
struct ConfigBackupEntry
{
    QString filePath;
    QString fileName;
    QString kind; // "ssh" or "dotfiles"
    QDateTime created;
    qint64 sizeBytes = 0;
    QString platform;
    QString description;
    QStringList files;
    bool isValid = false;
};

// Cross-platform engine for inspecting, backing up, and restoring
// SSH configurations (~/.ssh) and shell/git dotfiles (.bashrc, .zshrc, .gitconfig).
class ConfigBackupManager
{
public:
    static QStringList defaultDotfileNames();
    static QString defaultSshDir();
    static QString defaultSshBackupsDir();
    static QString defaultDotfilesBackupsDir();

    static SshInspectionInfo inspectSsh(const QString &sshDir = QString());
    static QList<SshHostEntry> parseSshHosts(const QString &sshDir = QString());
    static QList<DotfileItemInfo> inspectDotfiles(const QString &homeDir = QString());

    static bool createSshBackup(const QString &sourceSshDir,
                                const QString &destArchivePath,
                                QString *errorMessage = nullptr,
                                const QString &description = QString());

    static bool restoreSshBackup(const QString &archivePath,
                                 const QString &targetSshDir = QString(),
                                 bool createRollback = true,
                                 QString *errorMessage = nullptr);

    static bool createDotfilesBackup(const QStringList &fileNames,
                                     const QString &sourceHomeDir,
                                     const QString &destArchivePath,
                                     QString *errorMessage = nullptr,
                                     const QString &description = QString());

    static bool restoreDotfilesBackup(const QString &archivePath,
                                      const QString &targetHomeDir = QString(),
                                      const QStringList &onlyFiles = QStringList(),
                                      bool createRollback = true,
                                      QString *errorMessage = nullptr);

    static QList<ConfigBackupEntry> listSshBackups(const QString &backupsDir = QString());
    static QList<ConfigBackupEntry> listDotfilesBackups(const QString &backupsDir = QString());

    static bool readManifest(const QString &archivePath,
                             QJsonObject &manifestOut,
                             QString *errorMessage = nullptr);

    static QString formatSize(qint64 bytes);

private:
    static QList<ConfigBackupEntry> listBackupsInDir(const QString &backupsDir, const QString &expectedKind);
    static bool createTarArchive(const QString &sourceDir, const QString &destTarPath, QString *errorMessage);
    static bool extractTarArchive(const QString &tarPath, const QString &destDir, QString *errorMessage);
    static bool copyRecursively(const QString &srcPath, const QString &dstPath);
    static bool writeManifest(const QString &dirPath,
                              const QString &kind,
                              const QStringList &files,
                              const QString &description,
                              QString *errorMessage);
    static bool isSafeRelativePath(const QString &relPath);
    static void applySshPermissions(const QString &sshDir);
};
