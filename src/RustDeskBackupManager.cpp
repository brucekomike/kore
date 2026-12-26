#include "RustDeskBackupManager.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>

namespace {
constexpr int kManifestVersion = 1;

QString currentPlatformName()
{
#if defined(Q_OS_MACOS)
    return QStringLiteral("macOS");
#elif defined(Q_OS_WIN)
    return QStringLiteral("Windows");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("Linux");
#else
    return QStringLiteral("Unknown");
#endif
}
} // namespace

QString RustDeskBackupManager::defaultRustDeskConfigDir()
{
#if defined(Q_OS_MACOS)
    const QString home = QDir::homePath();
    const QString userPath = home + QStringLiteral("/Library/Preferences/com.carriez.RustDesk");
    if (QDir(userPath).exists()) {
        return userPath;
    }
    // Fallback if user hasn't launched it yet or system service path
    return userPath;
#elif defined(Q_OS_WIN)
    const QString appData = qEnvironmentVariable("APPDATA");
    if (!appData.isEmpty()) {
        return QDir(appData).filePath(QStringLiteral("RustDesk/config"));
    }
    return QDir::homePath() + QStringLiteral("/AppData/Roaming/RustDesk/config");
#elif defined(Q_OS_LINUX)
    const QString home = QDir::homePath();
    const QString standardPath = home + QStringLiteral("/.config/rustdesk");
    if (QDir(standardPath).exists()) {
        return standardPath;
    }
    const QString flatpakPath = home + QStringLiteral("/.var/app/com.rustdesk.RustDesk/config/rustdesk");
    if (QDir(flatpakPath).exists()) {
        return flatpakPath;
    }
    return standardPath;
#else
    return QDir::homePath() + QStringLiteral("/.config/rustdesk");
#endif
}

QString RustDeskBackupManager::defaultBackupsDir()
{
    const QString base = QDir::homePath() + QStringLiteral("/.kore/backups/rustdesk");
    QDir().mkpath(base);
    return base;
}

bool RustDeskBackupManager::isRustDeskRunning(qint64 *pidOut)
{
    if (pidOut) {
        *pidOut = 0;
    }

#if defined(Q_OS_WIN)
    QProcess process;
    process.start(QStringLiteral("tasklist"), {QStringLiteral("/FI"), QStringLiteral("IMAGENAME eq rustdesk.exe"), QStringLiteral("/NH")});
    if (process.waitForFinished(3000)) {
        const QString output = QString::fromUtf8(process.readAllStandardOutput());
        if (output.contains(QStringLiteral("rustdesk.exe"), Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
#else
    // macOS and Linux: check via pgrep
    QProcess process;
    process.start(QStringLiteral("pgrep"), {QStringLiteral("-x"), QStringLiteral("RustDesk")});
    if (process.waitForFinished(3000) && process.exitCode() == 0) {
        const QString out = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
        const QString firstLine = out.split(QLatin1Char('\n')).value(0).trimmed();
        bool ok = false;
        const qint64 pid = firstLine.toLongLong(&ok);
        if (ok && pid > 0) {
            if (pidOut) *pidOut = pid;
            return true;
        }
        return true;
    }

    // Secondary check for lowercase executable name
    QProcess processLower;
    processLower.start(QStringLiteral("pgrep"), {QStringLiteral("-x"), QStringLiteral("rustdesk")});
    if (processLower.waitForFinished(3000) && processLower.exitCode() == 0) {
        const QString out = QString::fromUtf8(processLower.readAllStandardOutput()).trimmed();
        const QString firstLine = out.split(QLatin1Char('\n')).value(0).trimmed();
        bool ok = false;
        const qint64 pid = firstLine.toLongLong(&ok);
        if (ok && pid > 0 && pidOut) {
            *pidOut = pid;
        }
        return true;
    }

    return false;
#endif
}

RustDeskClientInfo RustDeskBackupManager::inspectConfig(const QString &configDir)
{
    RustDeskClientInfo info;
    info.configDir = configDir.isEmpty() ? defaultRustDeskConfigDir() : configDir;

    const QDir dir(info.configDir);
    if (!dir.exists()) {
        info.isInstalled = false;
        return info;
    }

    // Check for primary configuration markers
    const bool hasRustDeskToml = dir.exists(QStringLiteral("RustDesk.toml"));
    const bool hasRustDesk2Toml = dir.exists(QStringLiteral("RustDesk2.toml"));
    const bool hasPeersDir = dir.exists(QStringLiteral("peers"));

    if (!hasRustDeskToml && !hasRustDesk2Toml && !hasPeersDir) {
        info.isInstalled = false;
        return info;
    }

    info.isInstalled = true;
    info.isRunning = isRustDeskRunning(&info.runningPid);

    // Read server configurations from RustDesk.toml and RustDesk2.toml
    auto readToml = [&dir](const QString &fileName) -> QString {
        QFile file(dir.filePath(fileName));
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return QString::fromUtf8(file.readAll());
        }
        return QString();
    };

    const QString toml1 = readToml(QStringLiteral("RustDesk.toml"));
    const QString toml2 = readToml(QStringLiteral("RustDesk2.toml"));

    info.rendezvousServer = parseTomlValue(toml2, QStringLiteral("rendezvous_server"));
    if (info.rendezvousServer.isEmpty()) {
        info.rendezvousServer = parseTomlValue(toml1, QStringLiteral("custom-rendezvous-server"));
    }
    if (info.rendezvousServer.isEmpty()) {
        info.rendezvousServer = parseTomlValue(toml2, QStringLiteral("custom-rendezvous-server"));
    }

    info.relayServer = parseTomlValue(toml1, QStringLiteral("relay-server"));
    if (info.relayServer.isEmpty()) {
        info.relayServer = parseTomlValue(toml2, QStringLiteral("relay-server"));
    }

    info.apiServer = parseTomlValue(toml1, QStringLiteral("api-server"));
    if (info.apiServer.isEmpty()) {
        info.apiServer = parseTomlValue(toml2, QStringLiteral("api-server"));
    }

    info.serverKey = parseTomlValue(toml2, QStringLiteral("key"));
    if (info.serverKey.isEmpty()) {
        info.serverKey = parseTomlValue(toml1, QStringLiteral("key"));
    }

    // Inspect peers directory
    if (hasPeersDir) {
        QDir peersDir(dir.filePath(QStringLiteral("peers")));
        const QStringList peerFiles = peersDir.entryList({QStringLiteral("*.toml")}, QDir::Files);
        info.peerCount = peerFiles.size();
        for (const QString &pf : peerFiles) {
            info.peerIds.append(QFileInfo(pf).baseName());
        }
    }

    return info;
}

QString RustDeskBackupManager::parseTomlValue(const QString &tomlContent, const QString &key)
{
    if (tomlContent.isEmpty() || key.isEmpty()) {
        return QString();
    }

    // Matches `key = 'value'` or `key = "value"` or `key = value`
    const QRegularExpression re(
        QStringLiteral(R"(^\s*%1\s*=\s*(?:['"]([^'"]*)['"]|([^\r\n#]+)))").arg(QRegularExpression::escape(key)),
        QRegularExpression::MultilineOption);

    const QRegularExpressionMatch match = re.match(tomlContent);
    if (match.hasMatch()) {
        QString val = match.captured(1);
        if (val.isEmpty()) {
            val = match.captured(2).trimmed();
        }
        return val;
    }
    return QString();
}

bool RustDeskBackupManager::createBackup(const QString &sourceConfigDir,
                                        const QString &destPath,
                                        QString *errorMessage,
                                        const QString &description,
                                        RustDeskBackupScope scope)
{
    const QString src = sourceConfigDir.isEmpty() ? defaultRustDeskConfigDir() : sourceConfigDir;
    const QDir srcDir(src);
    if (!srcDir.exists()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Source RustDesk config directory does not exist: %1").arg(src);
        }
        return false;
    }

    // Stage files into a temporary directory so we can add manifest.json
    QTemporaryDir stagingDir;
    if (!stagingDir.isValid()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to create temporary staging directory.");
        }
        return false;
    }

    const QDir stage(stagingDir.path());

    // Copy essential configuration files and peers
    const QStringList rootFilters = (scope == RustDeskBackupScope::PeersOnly)
        ? QStringList{
            QStringLiteral("peers.toml"),
            QStringLiteral("RustDesk_ab")
        }
        : QStringList{
            QStringLiteral("*.toml"),
            QStringLiteral("RustDesk_ab"),
            QStringLiteral("id_ed25519*")
        };

    QStringList backedUpFiles;
    for (const QString &entry : srcDir.entryList(rootFilters, QDir::Files)) {
        const QString srcFile = srcDir.filePath(entry);
        const QString dstFile = stage.filePath(entry);
        if (QFile::copy(srcFile, dstFile)) {
            backedUpFiles.append(entry);
        }
    }

    if (srcDir.exists(QStringLiteral("peers"))) {
        const QString peersSrc = srcDir.filePath(QStringLiteral("peers"));
        const QString peersDst = stage.filePath(QStringLiteral("peers"));
        if (copyRecursively(peersSrc, peersDst)) {
            QDir peersDir(peersDst);
            const QStringList pfiles = peersDir.entryList({QStringLiteral("*.toml")}, QDir::Files);
            for (const QString &pf : pfiles) {
                backedUpFiles.append(QStringLiteral("peers/%1").arg(pf));
            }
        }
    }

    if (backedUpFiles.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("No RustDesk configuration or peer files found in: %1").arg(src);
        }
        return false;
    }

    // Inspect metadata for manifest
    const RustDeskClientInfo client = inspectConfig(src);

    // Build manifest.json
    QJsonObject manifestObj;
    manifestObj[QStringLiteral("manifest_version")] = kManifestVersion;
    manifestObj[QStringLiteral("app")] = QStringLiteral("kore");
    manifestObj[QStringLiteral("type")] = QStringLiteral("rustdesk_client_backup");
    manifestObj[QStringLiteral("created_at")] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    manifestObj[QStringLiteral("platform")] = currentPlatformName();
    manifestObj[QStringLiteral("source_config_dir")] = src;
    manifestObj[QStringLiteral("rendezvous_server")] = client.rendezvousServer;
    manifestObj[QStringLiteral("relay_server")] = client.relayServer;
    manifestObj[QStringLiteral("api_server")] = client.apiServer;
    manifestObj[QStringLiteral("peer_count")] = client.peerCount;
    manifestObj[QStringLiteral("description")] = description;
    manifestObj[QStringLiteral("scope")] = (scope == RustDeskBackupScope::PeersOnly)
        ? QStringLiteral("peers")
        : QStringLiteral("full");

    QJsonArray fileArr;
    for (const QString &f : backedUpFiles) {
        fileArr.append(f);
    }
    manifestObj[QStringLiteral("files")] = fileArr;

    QFile manifestFile(stage.filePath(QStringLiteral("manifest.json")));
    if (manifestFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        manifestFile.write(QJsonDocument(manifestObj).toJson(QJsonDocument::Indented));
        manifestFile.close();
    }

    // Determine target format: if ends in .tar.gz or .tgz, create tar archive; otherwise copy directory
    const bool isTarGz = destPath.endsWith(QStringLiteral(".tar.gz"), Qt::CaseInsensitive)
                      || destPath.endsWith(QStringLiteral(".tgz"), Qt::CaseInsensitive);

    QFileInfo destInfo(destPath);
    QDir().mkpath(destInfo.absolutePath());

    if (isTarGz) {
        return createTarArchive(stagingDir.path(), destPath, errorMessage);
    }

    // Target is a directory snapshot
    if (QFile::exists(destPath)) {
        removeRecursively(destPath);
    }
    if (!copyRecursively(stagingDir.path(), destPath)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to copy snapshot to destination: %1").arg(destPath);
        }
        return false;
    }

    return true;
}

bool RustDeskBackupManager::restoreBackup(const QString &archiveOrDirPath,
                                         const QString &targetConfigDir,
                                         bool createRollbackBackup,
                                         QString *errorMessage,
                                         RustDeskBackupScope scope)
{
    const QString target = targetConfigDir.isEmpty() ? defaultRustDeskConfigDir() : targetConfigDir;
    QDir targetDir(target);

    // Read manifest first to validate
    QJsonObject manifest;
    if (!readManifest(archiveOrDirPath, manifest, errorMessage)) {
        return false;
    }

    const QString archiveScope = manifest[QStringLiteral("scope")].toString(QStringLiteral("full"));
    const bool peersOnly = (scope == RustDeskBackupScope::PeersOnly) || (archiveScope == QStringLiteral("peers"));

    // Pre-restore rollback snapshot if target exists and has files
    if (createRollbackBackup && targetDir.exists() && !targetDir.isEmpty()) {
        const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss"));
        const QString rollbackPath = defaultBackupsDir() + QStringLiteral("/pre-restore-rollback-%1.tar.gz").arg(timestamp);
        QString rollbackErr;
        createBackup(target, rollbackPath, &rollbackErr, QStringLiteral("Automatic rollback snapshot created before restore"));
    }

    // Ensure target directory exists
    QDir().mkpath(target);

    auto isPeerEntry = [](const QString &name) -> bool {
        return name == QStringLiteral("peers")
            || name == QStringLiteral("peers.toml")
            || name == QStringLiteral("RustDesk_ab");
    };

    auto applyDirectory = [&](const QDir &srcDir) -> bool {
        const QStringList entries = srcDir.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &entry : entries) {
            if (entry == QStringLiteral("manifest.json")) {
                continue;
            }
            if (peersOnly && !isPeerEntry(entry)) {
                continue;
            }
            const QString src = srcDir.filePath(entry);
            const QString dst = targetDir.filePath(entry);
            if (QFileInfo(src).isDir()) {
                if (peersOnly && entry == QStringLiteral("peers")) {
                    // Merge peer files without removing existing local peers
                    QDir().mkpath(dst);
                    QDir srcPeers(src);
                    QDir dstPeers(dst);
                    const QStringList pfiles = srcPeers.entryList(QDir::Files);
                    for (const QString &pf : pfiles) {
                        const QString pDst = dstPeers.filePath(pf);
                        if (QFile::exists(pDst)) {
                            QFile::remove(pDst);
                        }
                        QFile::copy(srcPeers.filePath(pf), pDst);
                    }
                } else {
                    if (targetDir.exists(entry)) {
                        removeRecursively(dst);
                    }
                    copyRecursively(src, dst);
                }
            } else {
                if (targetDir.exists(entry)) {
                    QFile::remove(dst);
                }
                QFile::copy(src, dst);
            }
        }
        return true;
    };

    const bool isTarGz = archiveOrDirPath.endsWith(QStringLiteral(".tar.gz"), Qt::CaseInsensitive)
                      || archiveOrDirPath.endsWith(QStringLiteral(".tgz"), Qt::CaseInsensitive);

    if (isTarGz) {
        QTemporaryDir extractDir;
        if (!extractDir.isValid()) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("Failed to create temporary extraction directory.");
            }
            return false;
        }

        if (!extractTarArchive(archiveOrDirPath, extractDir.path(), errorMessage)) {
            return false;
        }

        return applyDirectory(QDir(extractDir.path()));
    }

    // Direct directory restore
    QDir srcDir(archiveOrDirPath);
    if (!srcDir.exists()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Backup folder does not exist: %1").arg(archiveOrDirPath);
        }
        return false;
    }

    return applyDirectory(srcDir);
}

QList<RustDeskBackupEntry> RustDeskBackupManager::listBackups(const QString &backupsDir)
{
    const QString dirPath = backupsDir.isEmpty() ? defaultBackupsDir() : backupsDir;
    QList<RustDeskBackupEntry> entries;
    const QDir dir(dirPath);
    if (!dir.exists()) {
        return entries;
    }

    // Look for .tar.gz archives as well as subfolders
    const QStringList files = dir.entryList({QStringLiteral("*.tar.gz"), QStringLiteral("*.tgz")}, QDir::Files, QDir::Time);
    for (const QString &fileName : files) {
        const QString fullPath = dir.filePath(fileName);
        QFileInfo fi(fullPath);

        RustDeskBackupEntry entry;
        entry.filePath = fullPath;
        entry.fileName = fileName;
        entry.sizeBytes = fi.size();
        entry.created = fi.lastModified();

        QJsonObject manifest;
        if (readManifest(fullPath, manifest)) {
            entry.isValid = true;
            entry.rendezvousServer = manifest[QStringLiteral("rendezvous_server")].toString();
            entry.peerCount = manifest[QStringLiteral("peer_count")].toInt();
            entry.platform = manifest[QStringLiteral("platform")].toString();
            entry.description = manifest[QStringLiteral("description")].toString();
            entry.scope = manifest[QStringLiteral("scope")].toString(QStringLiteral("full"));
            const QString createdStr = manifest[QStringLiteral("created_at")].toString();
            if (!createdStr.isEmpty()) {
                const QDateTime dt = QDateTime::fromString(createdStr, Qt::ISODate);
                if (dt.isValid()) {
                    entry.created = dt.toLocalTime();
                }
            }
            const QJsonArray farr = manifest[QStringLiteral("files")].toArray();
            for (const auto &val : farr) {
                entry.files.append(val.toString());
            }
        }
        entries.append(entry);
    }

    // Sort newest first
    std::sort(entries.begin(), entries.end(), [](const RustDeskBackupEntry &a, const RustDeskBackupEntry &b) {
        return a.created > b.created;
    });

    return entries;
}

bool RustDeskBackupManager::readManifest(const QString &archiveOrDirPath,
                                        QJsonObject &manifestOut,
                                        QString *errorMessage)
{
    const bool isTarGz = archiveOrDirPath.endsWith(QStringLiteral(".tar.gz"), Qt::CaseInsensitive)
                      || archiveOrDirPath.endsWith(QStringLiteral(".tgz"), Qt::CaseInsensitive);

    if (!isTarGz) {
        QDir dir(archiveOrDirPath);
        QFile file(dir.filePath(QStringLiteral("manifest.json")));
        if (!file.open(QIODevice::ReadOnly)) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("manifest.json not found in backup folder: %1").arg(archiveOrDirPath);
            }
            return false;
        }
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("Failed to parse manifest.json: %1").arg(err.errorString());
            }
            return false;
        }
        manifestOut = doc.object();
        return true;
    }

    // Fast read via tar -xOzf (or tar -xzOf)
    QProcess tarProcess;
#if defined(Q_OS_WIN)
    tarProcess.start(QStringLiteral("tar.exe"), {QStringLiteral("-xzf"), archiveOrDirPath, QStringLiteral("manifest.json"), QStringLiteral("-O")});
#else
    tarProcess.start(QStringLiteral("tar"), {QStringLiteral("-xOzf"), archiveOrDirPath, QStringLiteral("./manifest.json")});
#endif

    if (tarProcess.waitForFinished(4000) && tarProcess.exitCode() == 0) {
        const QByteArray out = tarProcess.readAllStandardOutput();
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(out, &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            manifestOut = doc.object();
            return true;
        }
    }

    // Secondary try without ./ prefix
    QProcess tarSecondary;
#if !defined(Q_OS_WIN)
    tarSecondary.start(QStringLiteral("tar"), {QStringLiteral("-xOzf"), archiveOrDirPath, QStringLiteral("manifest.json")});
    if (tarSecondary.waitForFinished(4000) && tarSecondary.exitCode() == 0) {
        const QByteArray out = tarSecondary.readAllStandardOutput();
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(out, &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            manifestOut = doc.object();
            return true;
        }
    }
#endif

    // Fallback: extract to temporary directory
    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to create temporary directory to inspect archive.");
        }
        return false;
    }

    if (!extractTarArchive(archiveOrDirPath, tempDir.path(), errorMessage)) {
        return false;
    }

    QFile fallbackFile(QDir(tempDir.path()).filePath(QStringLiteral("manifest.json")));
    if (!fallbackFile.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("No manifest.json found inside the archive.");
        }
        return false;
    }

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(fallbackFile.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Invalid manifest.json in archive: %1").arg(err.errorString());
        }
        return false;
    }

    manifestOut = doc.object();
    return true;
}

bool RustDeskBackupManager::createTarArchive(const QString &sourceDir, const QString &destTarPath, QString *errorMessage)
{
    QProcess process;
#if defined(Q_OS_WIN)
    process.start(QStringLiteral("tar.exe"), {QStringLiteral("-czf"), destTarPath, QStringLiteral("-C"), sourceDir, QStringLiteral(".")});
#else
    process.start(QStringLiteral("tar"), {QStringLiteral("-czf"), destTarPath, QStringLiteral("-C"), sourceDir, QStringLiteral(".")});
#endif

    if (!process.waitForFinished(10000) || process.exitCode() != 0) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to create tar archive: %1").arg(QString::fromUtf8(process.readAllStandardError()));
        }
        return false;
    }

    return true;
}

bool RustDeskBackupManager::extractTarArchive(const QString &tarPath, const QString &destDir, QString *errorMessage)
{
    QProcess process;
#if defined(Q_OS_WIN)
    process.start(QStringLiteral("tar.exe"), {QStringLiteral("-xzf"), tarPath, QStringLiteral("-C"), destDir});
#else
    process.start(QStringLiteral("tar"), {QStringLiteral("-xzf"), tarPath, QStringLiteral("-C"), destDir});
#endif

    if (!process.waitForFinished(10000) || process.exitCode() != 0) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to extract tar archive: %1").arg(QString::fromUtf8(process.readAllStandardError()));
        }
        return false;
    }

    return true;
}

bool RustDeskBackupManager::copyRecursively(const QString &srcPath, const QString &dstPath)
{
    const QFileInfo srcInfo(srcPath);
    if (!srcInfo.exists()) {
        return false;
    }

    if (srcInfo.isFile()) {
        return QFile::copy(srcPath, dstPath);
    }

    if (srcInfo.isDir()) {
        QDir dstDir(dstPath);
        if (!dstDir.exists() && !dstDir.mkpath(QStringLiteral("."))) {
            return false;
        }

        const QDir srcDir(srcPath);
        const QStringList entries = srcDir.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &entry : entries) {
            const QString subSrc = srcDir.filePath(entry);
            const QString subDst = dstDir.filePath(entry);
            if (!copyRecursively(subSrc, subDst)) {
                return false;
            }
        }
        return true;
    }

    return false;
}

bool RustDeskBackupManager::removeRecursively(const QString &path)
{
    const QFileInfo fi(path);
    if (fi.isFile() || fi.isSymLink()) {
        return QFile::remove(path);
    }
    if (fi.isDir()) {
        return QDir(path).removeRecursively();
    }
    return true;
}

QString RustDeskBackupManager::formatSize(qint64 bytes)
{
    if (bytes < 1024) {
        return QStringLiteral("%1 B").arg(bytes);
    }
    if (bytes < 1024 * 1024) {
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    }
    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}
