#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

// Status and metadata parsed from an active RustDesk client installation.
struct RustDeskClientInfo
{
    bool isInstalled = false;
    QString configDir;
    QString rendezvousServer;
    QString relayServer;
    QString apiServer;
    QString serverKey;
    int peerCount = 0;
    QStringList peerIds;
    bool isRunning = false;
    qint64 runningPid = 0;
};

// Scope of a RustDesk backup or restore operation.
enum class RustDeskBackupScope
{
    Full,
    PeersOnly
};

// Metadata for a saved RustDesk backup archive or snapshot folder.
struct RustDeskBackupEntry
{
    QString filePath;
    QString fileName;
    QDateTime created;
    qint64 sizeBytes = 0;
    int peerCount = 0;
    QString rendezvousServer;
    QString platform;
    QString description;
    QString clientVersion;
    QString scope = QStringLiteral("full");
    QStringList files;
    bool isValid = false;
};

// Cross-platform engine for inspecting, backing up, restoring, and listing
// RustDesk client configurations.
class RustDeskBackupManager
{
public:
    // Resolves default platform config folder for RustDesk.
    // - macOS:   ~/Library/Preferences/com.carriez.RustDesk
    // - Linux:   ~/.config/rustdesk (fallback ~/.var/app/com.rustdesk.RustDesk/config/rustdesk)
    // - Windows: %APPDATA%/RustDesk/config
    static QString defaultRustDeskConfigDir();

    // Directory where kore persists RustDesk backups by default:
    // ~/.kore/backups/rustdesk
    static QString defaultBackupsDir();

    // Checks if a RustDesk client application process is currently running.
    static bool isRustDeskRunning(qint64 *pidOut = nullptr);

    // Reads and summarizes RustDesk client configuration in `configDir`.
    // If `configDir` is empty, auto-detects via defaultRustDeskConfigDir().
    static RustDeskClientInfo inspectConfig(const QString &configDir = QString());

    // Bundles the configuration from `sourceConfigDir` into a timestamped
    // or named tar.gz archive (or directory) at `destPath`.
    // Generates and embeds a `manifest.json`.
    static bool createBackup(const QString &sourceConfigDir,
                             const QString &destPath,
                             QString *errorMessage = nullptr,
                             const QString &description = QString(),
                             RustDeskBackupScope scope = RustDeskBackupScope::Full);

    // Restores files from `archiveOrDirPath` into `targetConfigDir`.
    // If `scope` is PeersOnly, only peer files (peers/*.toml, peers.toml, RustDesk_ab)
    // are merged and machine identity files are never overwritten.
    // If `createRollbackBackup` is true, first backs up current target config.
    static bool restoreBackup(const QString &archiveOrDirPath,
                              const QString &targetConfigDir = QString(),
                              bool createRollbackBackup = true,
                              QString *errorMessage = nullptr,
                              RustDeskBackupScope scope = RustDeskBackupScope::Full);

    // Scans `backupsDir` for `.tar.gz` archives or snapshot folders containing
    // a valid RustDesk manifest, sorted newest first.
    static QList<RustDeskBackupEntry> listBackups(const QString &backupsDir = QString());

    // Reads manifest metadata from an archive or folder.
    static bool readManifest(const QString &archiveOrDirPath,
                             QJsonObject &manifestOut,
                             QString *errorMessage = nullptr);

    // Computes human-readable file size string.
    static QString formatSize(qint64 bytes);

private:
    static QString parseTomlValue(const QString &tomlContent, const QString &key);
    static bool extractTarArchive(const QString &tarPath, const QString &destDir, QString *errorMessage);
    static bool createTarArchive(const QString &sourceDir, const QString &destTarPath, QString *errorMessage);
    static bool copyRecursively(const QString &srcPath, const QString &dstPath);
    static bool removeRecursively(const QString &path);
};
