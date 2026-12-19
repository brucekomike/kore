#include "GitConfigManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

namespace {

bool runGit(const QString &workingDir, const QStringList &args, QString *stdOut = nullptr, QString *errorOut = nullptr)
{
    QProcess git;
    if (!workingDir.isEmpty()) {
        git.setWorkingDirectory(workingDir);
    }
    git.start(QStringLiteral("git"), args);
    if (!git.waitForStarted(3000) || !git.waitForFinished(10000)) {
        if (errorOut) {
            *errorOut = QStringLiteral("git command timed out: git %1").arg(args.join(QLatin1Char(' ')));
        }
        return false;
    }
    const QString out = QString::fromUtf8(git.readAllStandardOutput());
    const QString err = QString::fromUtf8(git.readAllStandardError());
    if (stdOut) {
        *stdOut = out;
    }
    if (git.exitStatus() != QProcess::NormalExit || git.exitCode() != 0) {
        if (errorOut) {
            const QString msg = err.trimmed().isEmpty() ? out.trimmed() : err.trimmed();
            *errorOut = msg.isEmpty() ? QStringLiteral("git exited with code %1").arg(git.exitCode()) : msg;
        }
        return false;
    }
    return true;
}

QString normalizeRelPath(const QString &path)
{
    QString normalized = QDir::fromNativeSeparators(path.trimmed());
    while (normalized.startsWith(QStringLiteral("./"))) {
        normalized = normalized.mid(2);
    }
    while (normalized.endsWith(QLatin1Char('/'))) {
        normalized.chop(1);
    }
    return normalized;
}

bool matchSkipPattern(const QString &relativePath, const QString &pattern)
{
    const QString rel = normalizeRelPath(relativePath);
    const QString pat = normalizeRelPath(pattern);
    if (rel.isEmpty() || pat.isEmpty()) {
        return false;
    }
    if (rel == pat || rel.startsWith(pat + QLatin1Char('/'))) {
        return true;
    }
    const QString regexStr = QRegularExpression::wildcardToRegularExpression(pat);
    const QRegularExpression re(regexStr);
    return re.match(rel).hasMatch();
}

QString defaultConfigHeader()
{
    return QStringLiteral(
        "# Workspace Clean exclusions (paths relative to workspace root, or fnmatch globs)\n"
        "#\n"
        "# skip-repo <pattern>           Skip the repo completely (no status, branch, or push review)\n"
        "# skip-branch-review <pattern>  Still check working tree/upstream, but skip branch-merge review\n"
        "#                               (for repos that use branches for different versions/releases)\n"
        "\n");
}

} // namespace

QString GitConfigManager::workspaceCleanConfigPath(const QString &workspaceRoot)
{
    if (workspaceRoot.trimmed().isEmpty()) {
        return QString();
    }
    return QDir(workspaceRoot).filePath(QStringLiteral(".config/.workspace-clean.conf"));
}

QString GitConfigManager::readWorkspaceCleanConfigText(const QString &workspaceRoot)
{
    const QString path = workspaceCleanConfigPath(workspaceRoot);
    if (path.isEmpty()) {
        return QString();
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    return QString::fromUtf8(file.readAll());
}

bool GitConfigManager::writeWorkspaceCleanConfigText(const QString &workspaceRoot, const QString &text, QString *errorOut)
{
    const QString path = workspaceCleanConfigPath(workspaceRoot);
    if (path.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Workspace root is empty.");
        }
        return false;
    }
    const QDir configDir = QFileInfo(path).dir();
    if (!configDir.exists() && !configDir.mkpath(QStringLiteral("."))) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to create directory: %1").arg(configDir.absolutePath());
        }
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to open %1 for writing: %2").arg(path, file.errorString());
        }
        return false;
    }
    QString out = text;
    if (!out.isEmpty() && !out.endsWith(QLatin1Char('\n'))) {
        out.append(QLatin1Char('\n'));
    }
    if (file.write(out.toUtf8()) == -1) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to write %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    return true;
}

QStringList GitConfigManager::readWorkspaceSkipEntries(const QString &workspaceRoot, WorkspaceSkipRuleType type)
{
    QStringList entries;
    const QString text = readWorkspaceCleanConfigText(workspaceRoot);
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (line.startsWith(QStringLiteral("skip-branch-review "))) {
            if (type == WorkspaceSkipRuleType::SkipBranchReview) {
                entries.append(line.mid(19).trimmed());
            }
        } else if (line.startsWith(QStringLiteral("skip-repo "))) {
            if (type == WorkspaceSkipRuleType::SkipRepo) {
                entries.append(line.mid(10).trimmed());
            }
        } else {
            // Bare pattern counts as skip-repo
            if (type == WorkspaceSkipRuleType::SkipRepo) {
                entries.append(line);
            }
        }
    }
    return entries;
}

bool GitConfigManager::isRepoSkipped(const QString &workspaceRoot, const QString &relativePath, WorkspaceSkipRuleType type)
{
    const QStringList entries = readWorkspaceSkipEntries(workspaceRoot, type);
    for (const QString &pattern : entries) {
        if (matchSkipPattern(relativePath, pattern)) {
            return true;
        }
    }
    return false;
}

bool GitConfigManager::setRepoSkipEntry(const QString &workspaceRoot,
                                        const QString &relativePath,
                                        WorkspaceSkipRuleType type,
                                        bool enabled,
                                        QString *errorOut)
{
    const QString target = normalizeRelPath(relativePath);
    if (target.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Relative repository path is empty.");
        }
        return false;
    }

    QString text = readWorkspaceCleanConfigText(workspaceRoot);
    if (text.isEmpty() && !enabled) {
        return true;
    }
    if (text.isEmpty()) {
        text = defaultConfigHeader();
    }

    const QString prefix = (type == WorkspaceSkipRuleType::SkipRepo)
                               ? QStringLiteral("skip-repo ")
                               : QStringLiteral("skip-branch-review ");

    QStringList lines = text.split(QLatin1Char('\n'));
    // Remove trailing empty element produced by trailing newline
    if (!lines.isEmpty() && lines.last().isEmpty()) {
        lines.removeLast();
    }

    bool foundExact = false;
    QStringList updatedLines;
    updatedLines.reserve(lines.size() + 1);

    for (const QString &rawLine : lines) {
        const QString trimmed = rawLine.trimmed();
        bool matchesTypeAndPath = false;
        if (!trimmed.isEmpty() && !trimmed.startsWith(QLatin1Char('#'))) {
            if (trimmed.startsWith(QStringLiteral("skip-branch-review "))) {
                const QString pat = normalizeRelPath(trimmed.mid(19));
                if (type == WorkspaceSkipRuleType::SkipBranchReview && pat == target) {
                    matchesTypeAndPath = true;
                }
            } else if (trimmed.startsWith(QStringLiteral("skip-repo "))) {
                const QString pat = normalizeRelPath(trimmed.mid(10));
                if (type == WorkspaceSkipRuleType::SkipRepo && pat == target) {
                    matchesTypeAndPath = true;
                }
            } else if (type == WorkspaceSkipRuleType::SkipRepo && normalizeRelPath(trimmed) == target) {
                matchesTypeAndPath = true;
            }
        }

        if (matchesTypeAndPath) {
            if (enabled && !foundExact) {
                updatedLines.append(prefix + target);
                foundExact = true;
            }
            // If disabling (or duplicate), omit line.
            continue;
        }
        updatedLines.append(rawLine);
    }

    if (enabled && !foundExact) {
        updatedLines.append(prefix + target);
    }

    const QString newText = updatedLines.join(QLatin1Char('\n')) + QLatin1Char('\n');
    return writeWorkspaceCleanConfigText(workspaceRoot, newText, errorOut);
}

QString GitConfigManager::defaultGlobalGitignorePath()
{
    return QDir::home().filePath(QStringLiteral(".gitignore"));
}

QString GitConfigManager::currentGlobalExcludesFile()
{
    QString out;
    if (runGit(QString(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("core.excludesfile")}, &out)) {
        return out.trimmed();
    }
    return QString();
}

QStringList GitConfigManager::globalGitignorePreset()
{
    return {
        QStringLiteral("# macOS"),
        QStringLiteral(".DS_Store"),
        QStringLiteral(".AppleDouble"),
        QStringLiteral(".LSOverride"),
        QStringLiteral("._*"),
        QStringLiteral(".Spotlight-V100"),
        QStringLiteral(".Trashes"),
        QString(),
        QStringLiteral("# Windows"),
        QStringLiteral("Thumbs.db"),
        QStringLiteral("ehthumbs.db"),
        QStringLiteral("Desktop.ini"),
        QString(),
        QStringLiteral("# Linux"),
        QStringLiteral("*~"),
        QStringLiteral(".directory"),
        QString(),
        QStringLiteral("# Editors"),
        QStringLiteral("*.swp"),
        QStringLiteral("*.swo"),
        QStringLiteral("*.swn"),
    };
}

bool GitConfigManager::applyGlobalGitignorePreset(const QString &targetPath, QString *errorOut)
{
    const QString path = targetPath.trimmed().isEmpty() ? defaultGlobalGitignorePath() : targetPath.trimmed();
    QString existing;
    QFile readFile(path);
    if (readFile.exists()) {
        if (!readFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            if (errorOut) {
                *errorOut = QStringLiteral("Failed to read %1: %2").arg(path, readFile.errorString());
            }
            return false;
        }
        existing = QString::fromUtf8(readFile.readAll());
        readFile.close();
    }

    QSet<QString> existingLines;
    const QStringList currentLines = existing.split(QLatin1Char('\n'));
    for (const QString &line : currentLines) {
        existingLines.insert(line.trimmed());
    }

    QStringList toAppend;
    const QStringList preset = globalGitignorePreset();
    for (const QString &line : preset) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (!existingLines.contains(trimmed)) {
            toAppend.append(trimmed);
        }
    }

    QString output = existing;
    if (existing.isEmpty()) {
        output = preset.join(QLatin1Char('\n')) + QLatin1Char('\n');
    } else if (!toAppend.isEmpty()) {
        if (!output.endsWith(QLatin1Char('\n'))) {
            output.append(QLatin1Char('\n'));
        }
        output.append(QStringLiteral("\n# kore global preset\n"));
        output.append(toAppend.join(QLatin1Char('\n')) + QLatin1Char('\n'));
    }

    const QDir parentDir = QFileInfo(path).dir();
    if (!parentDir.exists() && !parentDir.mkpath(QStringLiteral("."))) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to create directory: %1").arg(parentDir.absolutePath());
        }
        return false;
    }

    if (existing.isEmpty() || !toAppend.isEmpty()) {
        QFile writeFile(path);
        if (!writeFile.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
            if (errorOut) {
                *errorOut = QStringLiteral("Failed to write %1: %2").arg(path, writeFile.errorString());
            }
            return false;
        }
        if (writeFile.write(output.toUtf8()) == -1) {
            if (errorOut) {
                *errorOut = QStringLiteral("Failed to write %1: %2").arg(path, writeFile.errorString());
            }
            return false;
        }
    }

    return runGit(QString(), {QStringLiteral("config"), QStringLiteral("--global"), QStringLiteral("core.excludesfile"), path}, nullptr, errorOut);
}

QList<GitRemoteEntry> GitConfigManager::listRemotes(const QString &repoPath)
{
    QList<GitRemoteEntry> result;
    QString out;
    if (!runGit(repoPath, {QStringLiteral("remote"), QStringLiteral("-v")}, &out)) {
        return result;
    }

    QHash<QString, int> indexByName;
    const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    const QRegularExpression re(QStringLiteral(R"(^(\S+)\s+(\S+)\s+\((fetch|push)\)$)"));
    for (const QString &rawLine : lines) {
        const QRegularExpressionMatch m = re.match(rawLine.trimmed());
        if (!m.hasMatch()) {
            continue;
        }
        const QString name = m.captured(1);
        const QString url = m.captured(2);
        const QString kind = m.captured(3);
        if (!indexByName.contains(name)) {
            indexByName.insert(name, result.size());
            result.append(GitRemoteEntry{name, QString(), QString()});
        }
        GitRemoteEntry &entry = result[indexByName.value(name)];
        if (kind == QLatin1String("fetch")) {
            entry.fetchUrl = url;
        } else if (kind == QLatin1String("push")) {
            entry.pushUrl = url;
        }
    }
    return result;
}

bool GitConfigManager::addRemote(const QString &repoPath, const QString &name, const QString &url, QString *errorOut)
{
    const QString trimmedName = name.trimmed();
    const QString trimmedUrl = url.trimmed();
    if (trimmedName.isEmpty() || trimmedUrl.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Remote name and URL are required.");
        }
        return false;
    }
    return runGit(repoPath, {QStringLiteral("remote"), QStringLiteral("add"), trimmedName, trimmedUrl}, nullptr, errorOut);
}

bool GitConfigManager::setRemoteUrl(const QString &repoPath, const QString &name, const QString &url, bool pushOnly, QString *errorOut)
{
    const QString trimmedName = name.trimmed();
    const QString trimmedUrl = url.trimmed();
    if (trimmedName.isEmpty() || trimmedUrl.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Remote name and URL are required.");
        }
        return false;
    }
    QStringList args = {QStringLiteral("remote"), QStringLiteral("set-url")};
    if (pushOnly) {
        args.append(QStringLiteral("--push"));
    }
    args << trimmedName << trimmedUrl;
    return runGit(repoPath, args, nullptr, errorOut);
}

bool GitConfigManager::removeRemote(const QString &repoPath, const QString &name, QString *errorOut)
{
    const QString trimmedName = name.trimmed();
    if (trimmedName.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Remote name is required.");
        }
        return false;
    }
    return runGit(repoPath, {QStringLiteral("remote"), QStringLiteral("remove"), trimmedName}, nullptr, errorOut);
}

bool GitConfigManager::urlHasEmbeddedCredentials(const QString &url)
{
    const QString trimmed = url.trimmed();
    if (!trimmed.contains(QStringLiteral("://"))) {
        // SCP-style SSH URL like git@host:user/repo.git is normal and credential-free.
        return false;
    }
    const QUrl parsed(trimmed);
    const QString scheme = parsed.scheme().toLower();
    if (scheme == QLatin1String("ssh") || scheme == QLatin1String("git+ssh")) {
        return !parsed.password().isEmpty();
    }
    return !parsed.userName().isEmpty() || !parsed.password().isEmpty();
}
