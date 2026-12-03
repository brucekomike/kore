#pragma once

#include "ProjectInfo.h"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>

// Item representing a single repository link to be backed up or cloned.
struct RepoBackupItem
{
    QString name;
    QString path;        // Relative path from workspace root
    QString group;       // Containing folder relative to workspace
    QString remoteUrl;   // Remote origin URL
    QString branch;      // Current branch
    QString commit;      // HEAD commit SHA
    qint64 sizeBytes = 0;
};

// Summary of all repositories collected across a workspace.
struct RepoBackupSummary
{
    QString workspaceRoot;
    QDateTime timestamp;
    int totalRepos = 0;
    int reposWithRemotes = 0;
    QList<RepoBackupItem> items;
};

// Engine for gathering, persisting, and exporting workspace repository links.
class RepoBackupManager
{
public:
    // Directory where kore persists repo backups by default (~/.kore/backups/repos)
    static QString defaultBackupsDir();

    // Aggregates project information from `projects` into a backup summary
    static RepoBackupSummary collectSummary(const QString &workspaceRoot, const ProjectList &projects);

    // Formats the backup summary into JSON
    static QJsonObject toJson(const RepoBackupSummary &summary);

    // Generates a self-contained, executable Bash script that clones all repositories
    // into their respective paths relative to the destination workspace
    static QString generateCloneScript(const RepoBackupSummary &summary);

    // Generates a markdown table summarizing all workspace repositories
    static QString generateMarkdown(const RepoBackupSummary &summary);

    // Saves the JSON backup (and optionally companion clone script) to disk
    static bool saveBackup(const RepoBackupSummary &summary,
                           const QString &destJsonPath = QString(),
                           QString *savedPathOut = nullptr,
                           QString *errorMessage = nullptr);

    // Exports the backup in the format indicated by `filePath` extension (.json, .sh, or .md)
    static bool exportToFile(const RepoBackupSummary &summary,
                             const QString &filePath,
                             QString *errorMessage = nullptr);
};
