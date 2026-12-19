#pragma once

#include <QList>
#include <QString>
#include <QStringList>

struct GitRemoteEntry
{
    QString name;
    QString fetchUrl;
    QString pushUrl;
};

enum class WorkspaceSkipRuleType
{
    SkipRepo,
    SkipBranchReview
};

// Helpers for workspace-clean skip config (.config/.workspace-clean.conf),
// global .gitignore setup, and per-repository git remote inspection/editing.
class GitConfigManager
{
public:
    // --- Workspace skip config (.config/.workspace-clean.conf) ---
    static QString workspaceCleanConfigPath(const QString &workspaceRoot);
    static QString readWorkspaceCleanConfigText(const QString &workspaceRoot);
    static bool writeWorkspaceCleanConfigText(const QString &workspaceRoot, const QString &text, QString *errorOut = nullptr);
    static QStringList readWorkspaceSkipEntries(const QString &workspaceRoot, WorkspaceSkipRuleType type);
    static bool isRepoSkipped(const QString &workspaceRoot, const QString &relativePath, WorkspaceSkipRuleType type);
    static bool setRepoSkipEntry(const QString &workspaceRoot,
                                 const QString &relativePath,
                                 WorkspaceSkipRuleType type,
                                 bool enabled,
                                 QString *errorOut = nullptr);

    // --- Global .gitignore ---
    static QString defaultGlobalGitignorePath();
    static QString currentGlobalExcludesFile();
    static QStringList globalGitignorePreset();
    static bool applyGlobalGitignorePreset(const QString &targetPath = QString(), QString *errorOut = nullptr);

    // --- Per-repo git remotes ---
    static QList<GitRemoteEntry> listRemotes(const QString &repoPath);
    static bool addRemote(const QString &repoPath, const QString &name, const QString &url, QString *errorOut = nullptr);
    static bool setRemoteUrl(const QString &repoPath, const QString &name, const QString &url, bool pushOnly = false, QString *errorOut = nullptr);
    static bool removeRemote(const QString &repoPath, const QString &name, QString *errorOut = nullptr);
    static bool urlHasEmbeddedCredentials(const QString &url);
};
