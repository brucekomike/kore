#pragma once

#include <QList>
#include <QString>
#include <QStringList>

struct PendingPushEntry
{
    QString id;
    QString filePath;
    QString relativePath;
    QString repoPath;
    QString branch;
    QString remote;
    QString targetRef;
    QString headCommit;
    int aheadCount = 0;
    QString remoteUrl;
    QString reason;
    QString createdAt;
    QString source;

    // Live git verification state
    bool valid = false;
    bool repoExists = false;
    bool stale = false;
    bool hasEmbeddedCredentials = false;
    bool pushBlocked = false;
    QString liveBranch;
    QString liveHeadCommit;
    int liveAheadCount = 0;
    QString liveRemoteUrl;
    QStringList warnings;
    QString parseError;
};

// Manages pending git push requests stored under <workspaceRoot>/.local/pendings/*.json.
class PendingPushManager
{
public:
    static QString pendingsDirPath(const QString &workspaceRoot);
    static int countPendings(const QString &workspaceRoot);
    static QList<PendingPushEntry> loadPendings(const QString &workspaceRoot, bool verifyLive = true);
    static void verifyEntry(PendingPushEntry &entry);

    // Executes `git push <remote> <branch>:<targetRef>` (never forced).
    // On success, removes the pending JSON file.
    static bool pushEntry(const PendingPushEntry &entry,
                          bool allowStale = false,
                          QString *outputOut = nullptr,
                          QString *errorOut = nullptr);

    // Removes the pending JSON file without pushing.
    static bool dismissEntry(const PendingPushEntry &entry, QString *errorOut = nullptr);
};
