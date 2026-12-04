#include "ConfigBackupManager.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>

namespace {

constexpr char kManifestFileName[] = "manifest.json";

QString platformName()
{
#if defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_LINUX)
    return QStringLiteral("linux");
#else
    return QSysInfo::productType();
#endif
}

} // namespace

QStringList ConfigBackupManager::defaultDotfileNames()
{
    return {
        QStringLiteral(".bashrc"),
        QStringLiteral(".zshrc"),
        QStringLiteral(".gitconfig")
    };
}

QString ConfigBackupManager::defaultSshDir()
{
    return QDir::homePath() + QStringLiteral("/.ssh");
}

QString ConfigBackupManager::defaultSshBackupsDir()
{
    return QDir::homePath() + QStringLiteral("/.kore/backups/ssh");
}

QString ConfigBackupManager::defaultDotfilesBackupsDir()
{
    return QDir::homePath() + QStringLiteral("/.kore/backups/dotfiles");
}

SshInspectionInfo ConfigBackupManager::inspectSsh(const QString &sshDir)
{
    SshInspectionInfo info;
    info.sshDir = sshDir.isEmpty() ? defaultSshDir() : sshDir;
    QDir dir(info.sshDir);
    if (!dir.exists()) {
        info.exists = false;
        return info;
    }
    info.exists = true;

#ifndef Q_OS_WIN
    const QFileDevice::Permissions dirPerms = QFileInfo(info.sshDir).permissions();
    if ((dirPerms & QFileDevice::WriteGroup) || (dirPerms & QFileDevice::WriteOther)
        || (dirPerms & QFileDevice::ReadGroup) || (dirPerms & QFileDevice::ReadOther)) {
        info.permissionsOk = false;
        info.permissionWarning = QStringLiteral("~/.ssh has group/other read or write permissions (recommended: 0700).");
    }
#endif

    QDirIterator it(info.sshDir, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        const QString rel = dir.relativeFilePath(fi.absoluteFilePath());
        info.files.append(rel);
        info.totalSizeBytes += fi.size();

        if (rel.endsWith(QStringLiteral(".pub"))) {
            const QString keyBase = rel.left(rel.size() - 4);
            if (!info.keyPairs.contains(keyBase)) {
                info.keyPairs.append(keyBase);
            }
        }
    }
    info.files.sort(Qt::CaseInsensitive);
    info.keyPairs.sort(Qt::CaseInsensitive);
    return info;
}

QList<SshHostEntry> ConfigBackupManager::parseSshHosts(const QString &sshDir)
{
    const QString base = sshDir.isEmpty() ? defaultSshDir() : sshDir;
    QList<SshHostEntry> hosts;

    auto parseFile = [&hosts](const QString &filePath, const QString &groupName) {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            return;
        }

        QList<SshHostEntry> currentGroupHosts;
        auto flushCurrent = [&hosts, &currentGroupHosts]() {
            for (const SshHostEntry &entry : currentGroupHosts) {
                hosts.append(entry);
            }
            currentGroupHosts.clear();
        };

        while (!file.atEnd()) {
            QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
                continue;
            }
            // Strip inline comments
            const int hashIdx = line.indexOf(QLatin1Char('#'));
            if (hashIdx > 0) {
                line = line.left(hashIdx).trimmed();
            }

            // Split on first whitespace or '='
            int splitIdx = -1;
            for (int i = 0; i < line.size(); ++i) {
                const QChar ch = line.at(i);
                if (ch.isSpace() || ch == QLatin1Char('=')) {
                    splitIdx = i;
                    break;
                }
            }
            if (splitIdx <= 0) {
                continue;
            }

            const QString key = line.left(splitIdx).trimmed().toLower();
            QString val = line.mid(splitIdx + 1).trimmed();
            if (val.startsWith(QLatin1Char('='))) {
                val = val.mid(1).trimmed();
            }

            if (key == QLatin1String("host")) {
                flushCurrent();
                const QStringList aliases = val.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
                for (const QString &alias : aliases) {
                    if (alias.contains(QLatin1Char('*')) || alias.contains(QLatin1Char('?'))
                        || alias.startsWith(QLatin1Char('!'))) {
                        continue;
                    }
                    SshHostEntry entry;
                    entry.alias = alias;
                    entry.group = groupName;
                    entry.sourceFile = filePath;
                    currentGroupHosts.append(entry);
                }
            } else if (!currentGroupHosts.isEmpty()) {
                for (SshHostEntry &entry : currentGroupHosts) {
                    if (key == QLatin1String("hostname")) {
                        entry.hostName = val;
                    } else if (key == QLatin1String("user")) {
                        entry.user = val;
                    } else if (key == QLatin1String("port")) {
                        entry.port = val;
                    } else if (key == QLatin1String("identityfile")) {
                        entry.identityFile = val;
                    }
                }
            }
        }
        flushCurrent();
    };

    const QDir dir(base);
    const QString mainConfig = dir.filePath(QStringLiteral("config"));
    if (QFileInfo::exists(mainConfig)) {
        parseFile(mainConfig, QStringLiteral("config"));
    }

    const QDir configD(dir.filePath(QStringLiteral("config.d")));
    if (configD.exists()) {
        const QFileInfoList files = configD.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &fi : files) {
            parseFile(fi.absoluteFilePath(), fi.fileName());
        }
    }

    return hosts;
}

QList<DotfileItemInfo> ConfigBackupManager::inspectDotfiles(const QString &homeDir)
{
    const QString root = homeDir.isEmpty() ? QDir::homePath() : homeDir;
    QDir dir(root);
    QList<DotfileItemInfo> items;
    for (const QString &name : defaultDotfileNames()) {
        DotfileItemInfo item;
        item.name = name;
        item.fullPath = dir.filePath(name);
        const QFileInfo fi(item.fullPath);
        item.exists = fi.exists() && fi.isFile();
        if (item.exists) {
            item.sizeBytes = fi.size();
            item.lastModified = fi.lastModified();
        }
        items.append(item);
    }
    return items;
}

bool ConfigBackupManager::isSafeRelativePath(const QString &relPath)
{
    if (relPath.isEmpty() || QFileInfo(relPath).isAbsolute()) {
        return false;
    }
    const QString cleaned = QDir::cleanPath(relPath);
    return !cleaned.startsWith(QStringLiteral(".."))
           && !cleaned.contains(QStringLiteral("/../"))
           && cleaned != QStringLiteral(".");
}

void ConfigBackupManager::applySshPermissions(const QString &sshDir)
{
#ifdef Q_OS_WIN
    Q_UNUSED(sshDir);
#else
    QFile::setPermissions(sshDir,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QDirIterator it(sshDir, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QString filePath = it.filePath();
        const QString name = it.fileName();
        if (name.endsWith(QStringLiteral(".pub")) || name.startsWith(QStringLiteral("known_hosts"))) {
            QFile::setPermissions(filePath,
                                  QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                      | QFileDevice::ReadGroup | QFileDevice::ReadOther);
        } else {
            QFile::setPermissions(filePath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        }
    }
#endif
}

bool ConfigBackupManager::writeManifest(const QString &dirPath,
                                        const QString &kind,
                                        const QStringList &files,
                                        const QString &description,
                                        QString *errorMessage)
{
    QJsonObject manifest;
    manifest.insert(QStringLiteral("format_version"), 1);
    manifest.insert(QStringLiteral("kind"), kind);
    manifest.insert(QStringLiteral("created_at"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    manifest.insert(QStringLiteral("platform"), platformName());
    manifest.insert(QStringLiteral("host"), QSysInfo::machineHostName());
    manifest.insert(QStringLiteral("description"), description);

    QJsonArray filesArray;
    for (const QString &f : files) {
        filesArray.append(f);
    }
    manifest.insert(QStringLiteral("files"), filesArray);

    QFile file(QDir(dirPath).filePath(QString::fromLatin1(kManifestFileName)));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to write manifest.json: %1").arg(file.errorString());
        }
        return false;
    }
    file.write(QJsonDocument(manifest).toJson(QJsonDocument::Indented));
    return true;
}

bool ConfigBackupManager::createSshBackup(const QString &sourceSshDir,
                                          const QString &destArchivePath,
                                          QString *errorMessage,
                                          const QString &description)
{
    const QString src = sourceSshDir.isEmpty() ? defaultSshDir() : sourceSshDir;
    QDir srcDir(src);
    if (!srcDir.exists()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("SSH directory does not exist: %1").arg(src);
        }
        return false;
    }

    QTemporaryDir staging;
    if (!staging.isValid()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to create temporary staging directory.");
        }
        return false;
    }

    const QString payloadDir = QDir(staging.path()).filePath(QStringLiteral("ssh"));
    if (!copyRecursively(src, payloadDir)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to copy SSH files into staging area.");
        }
        return false;
    }

    QStringList includedFiles;
    QDirIterator it(payloadDir, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        includedFiles.append(QDir(payloadDir).relativeFilePath(it.filePath()));
    }
    includedFiles.sort(Qt::CaseInsensitive);

    if (!writeManifest(staging.path(), QStringLiteral("ssh"), includedFiles, description, errorMessage)) {
        return false;
    }

    QDir().mkpath(QFileInfo(destArchivePath).absolutePath());
    return createTarArchive(staging.path(), destArchivePath, errorMessage);
}

bool ConfigBackupManager::restoreSshBackup(const QString &archivePath,
                                           const QString &targetSshDir,
                                           bool createRollback,
                                           QString *errorMessage)
{
    if (!QFileInfo::exists(archivePath)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Backup archive not found: %1").arg(archivePath);
        }
        return false;
    }

    const QString target = targetSshDir.isEmpty() ? defaultSshDir() : targetSshDir;

    QTemporaryDir extractDir;
    if (!extractDir.isValid()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to create temporary extraction directory.");
        }
        return false;
    }

    if (!extractTarArchive(archivePath, extractDir.path(), errorMessage)) {
        return false;
    }

    const QString payloadDir = QDir(extractDir.path()).filePath(QStringLiteral("ssh"));
    if (!QDir(payloadDir).exists()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Invalid SSH backup archive: missing 'ssh/' payload.");
        }
        return false;
    }

    if (createRollback && QDir(target).exists()) {
        QDir().mkpath(defaultSshBackupsDir());
        const QString rollbackPath = QDir(defaultSshBackupsDir()).filePath(
            QStringLiteral("rollback-ssh-%1.tar.gz")
                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
        QString rollbackErr;
        if (!createSshBackup(target, rollbackPath, &rollbackErr, QStringLiteral("Automatic pre-restore rollback"))) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("Rollback snapshot failed: %1").arg(rollbackErr);
            }
            return false;
        }
    }

    QDir().mkpath(target);
    if (!copyRecursively(payloadDir, target)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to copy restored SSH files to %1").arg(target);
        }
        return false;
    }

    applySshPermissions(target);
    return true;
}

bool ConfigBackupManager::createDotfilesBackup(const QStringList &fileNames,
                                               const QString &sourceHomeDir,
                                               const QString &destArchivePath,
                                               QString *errorMessage,
                                               const QString &description)
{
    const QString home = sourceHomeDir.isEmpty() ? QDir::homePath() : sourceHomeDir;
    const QStringList requested = fileNames.isEmpty() ? defaultDotfileNames() : fileNames;

    QTemporaryDir staging;
    if (!staging.isValid()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to create temporary staging directory.");
        }
        return false;
    }

    const QString payloadDir = QDir(staging.path()).filePath(QStringLiteral("dotfiles"));
    QDir().mkpath(payloadDir);

    QStringList copiedFiles;
    for (const QString &name : requested) {
        if (!isSafeRelativePath(name)) {
            continue;
        }
        const QString srcFile = QDir(home).filePath(name);
        if (!QFileInfo::exists(srcFile)) {
            continue;
        }
        const QString dstFile = QDir(payloadDir).filePath(name);
        QDir().mkpath(QFileInfo(dstFile).absolutePath());
        if (!QFile::copy(srcFile, dstFile)) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("Failed to copy %1").arg(srcFile);
            }
            return false;
        }
        copiedFiles.append(name);
    }

    if (copiedFiles.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("None of the selected dotfiles exist in %1").arg(home);
        }
        return false;
    }

    if (!writeManifest(staging.path(), QStringLiteral("dotfiles"), copiedFiles, description, errorMessage)) {
        return false;
    }

    QDir().mkpath(QFileInfo(destArchivePath).absolutePath());
    return createTarArchive(staging.path(), destArchivePath, errorMessage);
}

bool ConfigBackupManager::restoreDotfilesBackup(const QString &archivePath,
                                                const QString &targetHomeDir,
                                                const QStringList &onlyFiles,
                                                bool createRollback,
                                                QString *errorMessage)
{
    if (!QFileInfo::exists(archivePath)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Backup archive not found: %1").arg(archivePath);
        }
        return false;
    }

    const QString home = targetHomeDir.isEmpty() ? QDir::homePath() : targetHomeDir;

    QTemporaryDir extractDir;
    if (!extractDir.isValid()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to create temporary extraction directory.");
        }
        return false;
    }

    if (!extractTarArchive(archivePath, extractDir.path(), errorMessage)) {
        return false;
    }

    const QString payloadDir = QDir(extractDir.path()).filePath(QStringLiteral("dotfiles"));
    if (!QDir(payloadDir).exists()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Invalid dotfiles backup archive: missing 'dotfiles/' payload.");
        }
        return false;
    }

    QStringList filesToRestore;
    QDirIterator it(payloadDir, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QString rel = QDir(payloadDir).relativeFilePath(it.filePath());
        if (!isSafeRelativePath(rel)) {
            continue;
        }
        if (!onlyFiles.isEmpty() && !onlyFiles.contains(rel)) {
            continue;
        }
        filesToRestore.append(rel);
    }

    if (filesToRestore.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("No matching dotfiles found inside the backup archive.");
        }
        return false;
    }

    if (createRollback) {
        QStringList existingToBackup;
        for (const QString &rel : filesToRestore) {
            if (QFileInfo::exists(QDir(home).filePath(rel))) {
                existingToBackup.append(rel);
            }
        }
        if (!existingToBackup.isEmpty()) {
            QDir().mkpath(defaultDotfilesBackupsDir());
            const QString rollbackPath = QDir(defaultDotfilesBackupsDir()).filePath(
                QStringLiteral("rollback-dotfiles-%1.tar.gz")
                    .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
            QString rollbackErr;
            if (!createDotfilesBackup(existingToBackup, home, rollbackPath, &rollbackErr,
                                      QStringLiteral("Automatic pre-restore rollback"))) {
                if (errorMessage) {
                    *errorMessage = QStringLiteral("Rollback snapshot failed: %1").arg(rollbackErr);
                }
                return false;
            }
        }
    }

    QDir().mkpath(home);
    for (const QString &rel : filesToRestore) {
        const QString src = QDir(payloadDir).filePath(rel);
        const QString dst = QDir(home).filePath(rel);
        QDir().mkpath(QFileInfo(dst).absolutePath());
        if (QFile::exists(dst)) {
            QFile::remove(dst);
        }
        if (!QFile::copy(src, dst)) {
            if (errorMessage) {
                *errorMessage = QStringLiteral("Failed to restore %1").arg(dst);
            }
            return false;
        }
    }
    return true;
}

bool ConfigBackupManager::readManifest(const QString &archivePath,
                                       QJsonObject &manifestOut,
                                       QString *errorMessage)
{
    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed to create temporary directory.");
        }
        return false;
    }

    if (!extractTarArchive(archivePath, tmp.path(), errorMessage)) {
        return false;
    }

    QFile f(QDir(tmp.path()).filePath(QString::fromLatin1(kManifestFileName)));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Archive does not contain manifest.json.");
        }
        return false;
    }

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Invalid manifest.json: %1").arg(parseErr.errorString());
        }
        return false;
    }

    manifestOut = doc.object();
    return true;
}

QList<ConfigBackupEntry> ConfigBackupManager::listSshBackups(const QString &backupsDir)
{
    return listBackupsInDir(backupsDir.isEmpty() ? defaultSshBackupsDir() : backupsDir, QStringLiteral("ssh"));
}

QList<ConfigBackupEntry> ConfigBackupManager::listDotfilesBackups(const QString &backupsDir)
{
    return listBackupsInDir(backupsDir.isEmpty() ? defaultDotfilesBackupsDir() : backupsDir, QStringLiteral("dotfiles"));
}

QList<ConfigBackupEntry> ConfigBackupManager::listBackupsInDir(const QString &backupsDir, const QString &expectedKind)
{
    QList<ConfigBackupEntry> entries;
    QDir dir(backupsDir);
    if (!dir.exists()) {
        return entries;
    }

    const QFileInfoList archives = dir.entryInfoList(
        {QStringLiteral("*.tar.gz"), QStringLiteral("*.tgz")},
        QDir::Files, QDir::Time);

    for (const QFileInfo &fi : archives) {
        QJsonObject manifest;
        if (!readManifest(fi.absoluteFilePath(), manifest)) {
            continue;
        }
        const QString kind = manifest.value(QStringLiteral("kind")).toString();
        if (!expectedKind.isEmpty() && kind != expectedKind) {
            continue;
        }

        ConfigBackupEntry entry;
        entry.filePath = fi.absoluteFilePath();
        entry.fileName = fi.fileName();
        entry.kind = kind;
        entry.sizeBytes = fi.size();
        entry.created = QDateTime::fromString(manifest.value(QStringLiteral("created_at")).toString(), Qt::ISODate);
        if (!entry.created.isValid()) {
            entry.created = fi.lastModified();
        }
        entry.platform = manifest.value(QStringLiteral("platform")).toString();
        entry.description = manifest.value(QStringLiteral("description")).toString();
        for (const QJsonValue &v : manifest.value(QStringLiteral("files")).toArray()) {
            entry.files.append(v.toString());
        }
        entry.isValid = true;
        entries.append(entry);
    }

    return entries;
}

bool ConfigBackupManager::createTarArchive(const QString &sourceDir, const QString &destTarPath, QString *errorMessage)
{
    const QString tarExe = QStandardPaths::findExecutable(QStringLiteral("tar"));
    if (tarExe.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("'tar' executable was not found on PATH.");
        }
        return false;
    }

    QProcess proc;
    proc.setWorkingDirectory(sourceDir);
    proc.start(tarExe, {QStringLiteral("-czf"), destTarPath, QStringLiteral(".")});
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("tar archive creation failed: %1")
                                .arg(QString::fromUtf8(proc.readAllStandardError()).trimmed());
        }
        return false;
    }
    return true;
}

bool ConfigBackupManager::extractTarArchive(const QString &tarPath, const QString &destDir, QString *errorMessage)
{
    const QString tarExe = QStandardPaths::findExecutable(QStringLiteral("tar"));
    if (tarExe.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("'tar' executable was not found on PATH.");
        }
        return false;
    }

    QProcess proc;
    proc.start(tarExe, {QStringLiteral("-xzf"), tarPath, QStringLiteral("-C"), destDir});
    if (!proc.waitForFinished(30000) || proc.exitCode() != 0) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("tar extraction failed: %1")
                                .arg(QString::fromUtf8(proc.readAllStandardError()).trimmed());
        }
        return false;
    }
    return true;
}

bool ConfigBackupManager::copyRecursively(const QString &srcPath, const QString &dstPath)
{
    QDir srcDir(srcPath);
    if (!srcDir.exists()) {
        return false;
    }
    if (!QDir().mkpath(dstPath)) {
        return false;
    }

    const QFileInfoList entries = srcDir.entryInfoList(
        QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const QFileInfo &entry : entries) {
        const QString srcItem = entry.absoluteFilePath();
        const QString dstItem = QDir(dstPath).filePath(entry.fileName());
        if (entry.isDir()) {
            if (!copyRecursively(srcItem, dstItem)) {
                return false;
            }
        } else {
            if (QFile::exists(dstItem)) {
                QFile::remove(dstItem);
            }
            if (!QFile::copy(srcItem, dstItem)) {
                return false;
            }
        }
    }
    return true;
}

QString ConfigBackupManager::formatSize(qint64 bytes)
{
    constexpr qint64 kKiB = 1024;
    constexpr qint64 kMiB = kKiB * 1024;
    if (bytes >= kMiB) {
        return QStringLiteral("%1 MiB").arg(static_cast<double>(bytes) / kMiB, 0, 'f', 2);
    }
    if (bytes >= kKiB) {
        return QStringLiteral("%1 KiB").arg(static_cast<double>(bytes) / kKiB, 0, 'f', 1);
    }
    return QStringLiteral("%1 B").arg(bytes);
}
