#pragma once

#include <QDateTime>
#include <QList>
#include <QString>

// Basic information collected for a single project (repository) found under
// the workspace root.
struct ProjectInfo
{
    // Display name of the project (its directory name).
    QString name;

    // Absolute path to the project on disk.
    QString path;

    // Relative path of the project from the workspace root (e.g. "aca/080803t").
    QString relativePath;

    // Folder containing the repo relative to workspace root (e.g. "aca",
    // "vibe-access", "tjaicc/yaogal"). Used to group projects in the panel
    // view and populate the Contents index. Empty or "(root)" when the project
    // sits directly under the workspace root.
    QString group;

    // Total size of the project directory on disk, in bytes.
    qint64 sizeBytes = 0;

    // Timestamp of the most recent change inside the project (last commit
    // time when the project is a git repository, otherwise the most recent
    // file modification time found on disk).
    QDateTime lastUpdateTime;

    // Timestamp the user last opened this project through kore. Invalid
    // when the project has never been opened.
    QDateTime lastOpenTime;

    // Whether the directory is a git repository (contains a .git entry).
    bool isGitRepo = false;

    // Git remote origin URL (e.g. "https://github.com/brucekomike/kore.git").
    QString gitRemoteUrl;

    // Current active git branch name (e.g. "main").
    QString gitBranch;

    // Short commit hash of HEAD (e.g. "0ac9e8e").
    QString gitCommit;

    // Git working tree & tracking status.
    int gitAhead = 0;
    int gitBehind = 0;
    int gitStagedCount = 0;
    int gitModifiedCount = 0;
    int gitUntrackedCount = 0;

    bool isGitDirty() const
    {
        return gitStagedCount > 0 || gitModifiedCount > 0 || gitUntrackedCount > 0;
    }
};

using ProjectList = QList<ProjectInfo>;
