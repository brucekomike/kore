#pragma once

#include "ProjectInfo.h"

#include <QString>

class QDir;

// Parsed git working tree and tracking branch status.
struct GitStatusInfo
{
    QString branch;
    int ahead = 0;
    int behind = 0;
    int stagedCount = 0;
    int modifiedCount = 0;
    int untrackedCount = 0;
};

// Scans a workspace root directory for projects.
// Recursively discovers every folder containing a Git repository (i.e. having
// a .git directory or worktree file). Each repository is attributed to its
// containing parent folder, enabling multi-level workspace organization and
// comprehensive workspace backup.
class ProjectScanner
{
public:
    // Recursively scans `workspaceRoot` and returns the list of discovered
    // git repositories and plain projects.
    static ProjectList scan(const QString &workspaceRoot);

    // Returns true if `path` looks like a git repository (contains `.git`).
    static bool isGitRepository(const QString &path);

    // Total size, in bytes, of all files contained in `path` (recursive,
    // skipping `.git` internals).
    static qint64 directorySize(const QString &path);

    // Timestamp of the last commit for the git repository at `path`.
    // Returns an invalid QDateTime if it cannot be determined.
    static QDateTime lastCommitTime(const QString &path);

    // Reads git remote origin URL for repository at `path`.
    static QString gitRemoteUrl(const QString &path);

    // Reads current git branch for repository at `path`.
    static QString gitBranch(const QString &path);

    // Reads current short commit SHA for repository at `path`.
    static QString gitCommitHash(const QString &path);

    // Reads git branch, ahead/behind, and dirty file counts via `git status --porcelain=v1 -b`.
    static GitStatusInfo readGitStatus(const QString &path);

    // Parses the output of `git status --porcelain=v1 -b`.
    static GitStatusInfo parseGitStatusPorcelain(const QString &output);

    // Most recent modification time found by recursively walking `path`.
    static QDateTime lastModifiedRecursive(const QString &path);

private:
    static void scanTree(const QString &path, qint64 &size, QDateTime &lastModified);
    static ProjectInfo makeProjectInfo(const QString &path, const QString &group, const QString &relativePath);
    static void scanDirectoryRecursive(const QDir &currentDir, const QString &workspaceRoot, ProjectList &projects);
};
