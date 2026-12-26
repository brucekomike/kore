#include "PendingPushManager.h"

#include "GitConfigManager.h"
#include "ProjectScanner.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QProcess>

namespace {

bool runGitPush(const QString &repoPath,
                const QStringList &args,
                QString *outputOut,
                QString *errorOut)
{
    QProcess git;
    git.setWorkingDirectory(repoPath);
    git.start(QStringLiteral("git"), args);
    if (!git.waitForStarted(3000) || !git.waitForFinished(60000)) {
        if (errorOut) {
            *errorOut = QStringLiteral("git push timed out");
        }
        return false;
    }

    const QString stdOut = QString::fromUtf8(git.readAllStandardOutput()).trimmed();
    const QString stdErr = QString::fromUtf8(git.readAllStandardError()).trimmed();
    QString combined;
    if (!stdOut.isEmpty() && !stdErr.isEmpty()) {
        combined = stdOut + QLatin1Char('\n') + stdErr;
    } else {
        combined = stdOut.isEmpty() ? stdErr : stdOut;
    }
    if (outputOut) {
        *outputOut = combined;
    }

    if (git.exitStatus() != QProcess::NormalExit || git.exitCode() != 0) {
        if (errorOut) {
            *errorOut = combined.isEmpty()
                            ? QStringLiteral("git push exited with code %1").arg(git.exitCode())
                            : combined;
        }
        return false;
    }
    return true;
}

bool commitsMatch(const QString &expected, const QString &live)
{
    const QString e = expected.trimmed().toLower();
    const QString l = live.trimmed().toLower();
    if (e.isEmpty() || l.isEmpty()) {
        return true;
    }
    return l.startsWith(e) || e.startsWith(l);
}

} // namespace

QString PendingPushManager::pendingsDirPath(const QString &workspaceRoot)
{
    if (workspaceRoot.trimmed().isEmpty()) {
        return QString();
    }
    return QDir(workspaceRoot).filePath(QStringLiteral(".local/pendings"));
}

int PendingPushManager::countPendings(const QString &workspaceRoot)
{
    const QString dirPath = pendingsDirPath(workspaceRoot);
    if (dirPath.isEmpty()) {
        return 0;
    }
    const QDir dir(dirPath);
    if (!dir.exists()) {
        return 0;
    }
    return dir.entryList({QStringLiteral("*.json")}, QDir::Files | QDir::Readable).size();
}

QList<PendingPushEntry> PendingPushManager::loadPendings(const QString &workspaceRoot, bool verifyLive)
{
    QList<PendingPushEntry> entries;
    const QString dirPath = pendingsDirPath(workspaceRoot);
    if (dirPath.isEmpty()) {
        return entries;
    }

    const QDir dir(dirPath);
    if (!dir.exists()) {
        return entries;
    }

    const QStringList files = dir.entryList({QStringLiteral("*.json")}, QDir::Files | QDir::Readable, QDir::Name);
    for (const QString &fileName : files) {
        PendingPushEntry entry;
        entry.filePath = dir.filePath(fileName);
        entry.id = QFileInfo(fileName).completeBaseName();

        QFile file(entry.filePath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            entry.parseError = QStringLiteral("Cannot open file: %1").arg(file.errorString());
            entries.append(entry);
            continue;
        }

        QJsonParseError parseErr;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseErr);
        if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
            entry.parseError = parseErr.error != QJsonParseError::NoError
                                   ? QStringLiteral("JSON parse error: %1").arg(parseErr.errorString())
                                   : QStringLiteral("Expected a JSON object");
            entries.append(entry);
            continue;
        }

        const QJsonObject obj = doc.object();
        entry.relativePath = obj.value(QStringLiteral("relative_path")).toString().trimmed();
        entry.repoPath = obj.value(QStringLiteral("repo_path")).toString().trimmed();
        if (entry.repoPath.isEmpty() && !entry.relativePath.isEmpty()) {
            entry.repoPath = QDir(workspaceRoot).filePath(entry.relativePath);
        }
        if (entry.relativePath.isEmpty() && !entry.repoPath.isEmpty()) {
            entry.relativePath = QDir(workspaceRoot).relativeFilePath(entry.repoPath);
        }

        entry.branch = obj.value(QStringLiteral("branch")).toString().trimmed();
        entry.remote = obj.value(QStringLiteral("remote")).toString().trimmed();
        if (entry.remote.isEmpty()) {
            entry.remote = QStringLiteral("origin");
        }
        entry.targetRef = obj.value(QStringLiteral("target_ref")).toString().trimmed();
        if (entry.targetRef.isEmpty()) {
            entry.targetRef = entry.branch;
        }
        entry.headCommit = obj.value(QStringLiteral("head_commit")).toString().trimmed();
        entry.aheadCount = obj.value(QStringLiteral("ahead_count")).toInt(0);
        entry.remoteUrl = obj.value(QStringLiteral("remote_url")).toString().trimmed();
        entry.reason = obj.value(QStringLiteral("reason")).toString().trimmed();
        entry.createdAt = obj.value(QStringLiteral("created_at")).toString().trimmed();
        entry.source = obj.value(QStringLiteral("source")).toString().trimmed();

        if (entry.repoPath.isEmpty()) {
            entry.parseError = QStringLiteral("Missing repo_path and relative_path");
            entries.append(entry);
            continue;
        }
        if (entry.branch.isEmpty()) {
            entry.parseError = QStringLiteral("Missing branch");
            entries.append(entry);
            continue;
        }

        entry.valid = true;
        if (verifyLive) {
            verifyEntry(entry);
        }
        entries.append(entry);
    }

    return entries;
}

void PendingPushManager::verifyEntry(PendingPushEntry &entry)
{
    entry.warnings.clear();
    entry.repoExists = false;
    entry.stale = false;
    entry.hasEmbeddedCredentials = false;
    entry.pushBlocked = false;
    entry.liveBranch.clear();
    entry.liveHeadCommit.clear();
    entry.liveAheadCount = 0;
    entry.liveRemoteUrl.clear();

    if (!entry.valid) {
        entry.pushBlocked = true;
        if (!entry.parseError.isEmpty()) {
            entry.warnings.append(entry.parseError);
        }
        return;
    }

    if (!QFileInfo::exists(entry.repoPath) || !ProjectScanner::isGitRepository(entry.repoPath)) {
        entry.pushBlocked = true;
        entry.warnings.append(QStringLiteral("Repository not found on disk: %1").arg(entry.repoPath));
        return;
    }
    entry.repoExists = true;

    const GitStatusInfo status = ProjectScanner::readGitStatus(entry.repoPath);
    entry.liveBranch = status.branch;
    entry.liveAheadCount = status.ahead;
    entry.liveHeadCommit = ProjectScanner::gitCommitHash(entry.repoPath);

    const QList<GitRemoteEntry> remotes = GitConfigManager::listRemotes(entry.repoPath);
    for (const GitRemoteEntry &r : remotes) {
        if (r.name == entry.remote) {
            entry.liveRemoteUrl = r.pushUrl.isEmpty() ? r.fetchUrl : r.pushUrl;
            break;
        }
    }

    const QString effectiveUrl = entry.liveRemoteUrl.isEmpty() ? entry.remoteUrl : entry.liveRemoteUrl;
    if (entry.liveRemoteUrl.isEmpty()) {
        entry.pushBlocked = true;
        entry.warnings.append(QStringLiteral("Remote '%1' is not configured in repository").arg(entry.remote));
    }
    if (!effectiveUrl.isEmpty() && GitConfigManager::urlHasEmbeddedCredentials(effectiveUrl)) {
        entry.hasEmbeddedCredentials = true;
        entry.pushBlocked = true;
        entry.warnings.append(QStringLiteral("Remote URL contains embedded credentials"));
    }

    if (!entry.liveBranch.isEmpty() && entry.liveBranch != entry.branch) {
        entry.stale = true;
        entry.warnings.append(QStringLiteral("Branch changed: expected '%1', live '%2'")
                                  .arg(entry.branch, entry.liveBranch));
    }
    if (!commitsMatch(entry.headCommit, entry.liveHeadCommit)) {
        entry.stale = true;
        entry.warnings.append(QStringLiteral("HEAD moved: expected %1, live %2")
                                  .arg(entry.headCommit, entry.liveHeadCommit));
    }
    if (status.stagedCount > 0 || status.modifiedCount > 0 || status.untrackedCount > 0) {
        entry.warnings.append(QStringLiteral("Working tree dirty (S:%1 M:%2 U:%3)")
                                  .arg(status.stagedCount)
                                  .arg(status.modifiedCount)
                                  .arg(status.untrackedCount));
    }
}

bool PendingPushManager::pushEntry(const PendingPushEntry &entry,
                                   bool allowStale,
                                   QString *outputOut,
                                   QString *errorOut)
{
    PendingPushEntry live = entry;
    verifyEntry(live);

    if (!live.valid) {
        if (errorOut) {
            *errorOut = live.parseError.isEmpty() ? QStringLiteral("Invalid pending entry") : live.parseError;
        }
        return false;
    }
    if (live.pushBlocked) {
        if (errorOut) {
            *errorOut = live.warnings.isEmpty()
                            ? QStringLiteral("Push blocked by policy")
                            : live.warnings.join(QStringLiteral("; "));
        }
        return false;
    }
    if (live.stale && !allowStale) {
        if (errorOut) {
            *errorOut = QStringLiteral("Pending entry is stale: %1").arg(live.warnings.join(QStringLiteral("; ")));
        }
        return false;
    }

    const QString targetRef = live.targetRef.isEmpty() ? live.branch : live.targetRef;
    const QString refspec = QStringLiteral("%1:%2").arg(live.branch, targetRef);
    const QStringList args = {QStringLiteral("push"), live.remote, refspec};

    if (!runGitPush(live.repoPath, args, outputOut, errorOut)) {
        return false;
    }

    QString rmErr;
    if (!dismissEntry(live, &rmErr)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Pushed successfully, but failed to remove pending file: %1").arg(rmErr);
        }
        return false;
    }
    return true;
}

bool PendingPushManager::dismissEntry(const PendingPushEntry &entry, QString *errorOut)
{
    if (entry.filePath.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Pending file path is empty");
        }
        return false;
    }
    if (!QFileInfo::exists(entry.filePath)) {
        return true;
    }
    QFile file(entry.filePath);
    if (!file.remove()) {
        if (errorOut) {
            *errorOut = file.errorString();
        }
        return false;
    }
    return true;
}
