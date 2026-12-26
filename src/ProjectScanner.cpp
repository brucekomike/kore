#include "ProjectScanner.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>

namespace {

// Common directories to skip during workspace repository discovery
const QSet<QString> &ignoredDirectoryNames()
{
    static const QSet<QString> ignored = {
        QStringLiteral(".git"),
        QStringLiteral(".cache"),
        QStringLiteral(".venv"),
        QStringLiteral("venv"),
        QStringLiteral("__pycache__"),
        QStringLiteral("node_modules"),
        QStringLiteral("build"),
        QStringLiteral("target"),
        QStringLiteral("dist"),
        QStringLiteral("out"),
        QStringLiteral("vendor"),
        QStringLiteral(".Trash"),
        QStringLiteral(".DS_Store"),
        QStringLiteral("DerivedData")
    };
    return ignored;
}

// Walks `path` recursively, skipping the contents of any `.git` directory,
// accumulating the total file size and the most recent modification time seen.
void walkDirectory(const QString &path, qint64 &totalSize, QDateTime &latestModified)
{
    QDir dir(path);
    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System | QDir::NoSymLinks);
    for (const QFileInfo &entry : entries) {
        if (entry.isSymLink()) {
            continue;
        }
        if (entry.isDir()) {
            if (entry.fileName() == QLatin1String(".git")) {
                continue;
            }
            walkDirectory(entry.absoluteFilePath(), totalSize, latestModified);
            continue;
        }
        totalSize += entry.size();
        const QDateTime modified = entry.lastModified();
        if (modified.isValid() && modified > latestModified) {
            latestModified = modified;
        }
    }
}

// Fast read of git config and HEAD from the .git directory
QString readGitConfigValue(const QString &gitPath, const QString &section, const QString &key)
{
    QString configFilePath = gitPath + QStringLiteral("/config");
    // Handle worktree/submodule gitdir file
    QFileInfo fi(gitPath);
    if (fi.isFile()) {
        QFile file(gitPath);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.startsWith(QStringLiteral("gitdir:"))) {
                QString target = line.mid(7).trimmed();
                if (QFileInfo(target).isRelative()) {
                    target = QDir(fi.path()).filePath(target);
                }
                configFilePath = target + QStringLiteral("/config");
            }
        }
    }

    QFile configFile(configFilePath);
    if (!configFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }

    const QString content = QString::fromUtf8(configFile.readAll());
    // Match [section] followed by key = value
    const QRegularExpression re(
        QStringLiteral(R"(\[%1\][^\[]*?^\s*%2\s*=\s*([^\r\n#]+))").arg(QRegularExpression::escape(section), QRegularExpression::escape(key)),
        QRegularExpression::MultilineOption);

    const QRegularExpressionMatch m = re.match(content);
    if (m.hasMatch()) {
        return m.captured(1).trimmed();
    }
    return QString();
}

} // namespace

bool ProjectScanner::isGitRepository(const QString &path)
{
    const QString gitEntry = path + QStringLiteral("/.git");
    return QFileInfo::exists(gitEntry);
}

qint64 ProjectScanner::directorySize(const QString &path)
{
    qint64 size = 0;
    QDateTime lastModified;
    scanTree(path, size, lastModified);
    return size;
}

QDateTime ProjectScanner::lastCommitTime(const QString &path)
{
    QProcess git;
    git.setWorkingDirectory(path);
    git.start(QStringLiteral("git"), {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%cI")});
    if (!git.waitForStarted(2000) || !git.waitForFinished(3000)) {
        return QDateTime();
    }
    if (git.exitStatus() != QProcess::NormalExit || git.exitCode() != 0) {
        return QDateTime();
    }
    const QString output = QString::fromUtf8(git.readAllStandardOutput()).trimmed();
    if (output.isEmpty()) {
        return QDateTime();
    }
    return QDateTime::fromString(output, Qt::ISODate);
}

QString ProjectScanner::gitRemoteUrl(const QString &path)
{
    // Try fast config read first
    QString url = readGitConfigValue(path + QStringLiteral("/.git"), QStringLiteral("remote \"origin\""), QStringLiteral("url"));
    if (!url.isEmpty()) {
        return url;
    }

    // Fallback: spawn git
    QProcess git;
    git.setWorkingDirectory(path);
    git.start(QStringLiteral("git"), {QStringLiteral("remote"), QStringLiteral("get-url"), QStringLiteral("origin")});
    if (git.waitForFinished(2000) && git.exitCode() == 0) {
        return QString::fromUtf8(git.readAllStandardOutput()).trimmed();
    }
    return QString();
}

QString ProjectScanner::gitBranch(const QString &path)
{
    QString headPath = path + QStringLiteral("/.git/HEAD");
    QFileInfo fi(path + QStringLiteral("/.git"));
    if (fi.isFile()) {
        QFile file(path + QStringLiteral("/.git"));
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.startsWith(QStringLiteral("gitdir:"))) {
                QString target = line.mid(7).trimmed();
                if (QFileInfo(target).isRelative()) {
                    target = QDir(fi.path()).filePath(target);
                }
                headPath = target + QStringLiteral("/HEAD");
            }
        }
    }

    QFile headFile(headPath);
    if (headFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString line = QString::fromUtf8(headFile.readLine()).trimmed();
        if (line.startsWith(QStringLiteral("ref: refs/heads/"))) {
            return line.mid(16);
        }
    }

    // Fallback via git rev-parse
    QProcess git;
    git.setWorkingDirectory(path);
    git.start(QStringLiteral("git"), {QStringLiteral("rev-parse"), QStringLiteral("--abbrev-ref"), QStringLiteral("HEAD")});
    if (git.waitForFinished(2000) && git.exitCode() == 0) {
        return QString::fromUtf8(git.readAllStandardOutput()).trimmed();
    }
    return QStringLiteral("HEAD");
}

QString ProjectScanner::gitCommitHash(const QString &path)
{
    QProcess git;
    git.setWorkingDirectory(path);
    git.start(QStringLiteral("git"), {QStringLiteral("rev-parse"), QStringLiteral("--short"), QStringLiteral("HEAD")});
    if (git.waitForFinished(2000) && git.exitCode() == 0) {
        return QString::fromUtf8(git.readAllStandardOutput()).trimmed();
    }
    return QString();
}

GitStatusInfo ProjectScanner::parseGitStatusPorcelain(const QString &output)
{
    GitStatusInfo status;
    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &rawLine : lines) {
        if (rawLine.startsWith(QStringLiteral("## "))) {
            QString header = rawLine.mid(3).trimmed();
            const int bracketIdx = header.indexOf(QLatin1Char('['));
            if (bracketIdx != -1) {
                const QString tracking = header.mid(bracketIdx + 1);
                header = header.left(bracketIdx).trimmed();
                const QRegularExpression aheadRe(QStringLiteral(R"(ahead (\d+))"));
                const QRegularExpression behindRe(QStringLiteral(R"(behind (\d+))"));
                const QRegularExpressionMatch aheadMatch = aheadRe.match(tracking);
                if (aheadMatch.hasMatch()) {
                    status.ahead = aheadMatch.captured(1).toInt();
                }
                const QRegularExpressionMatch behindMatch = behindRe.match(tracking);
                if (behindMatch.hasMatch()) {
                    status.behind = behindMatch.captured(1).toInt();
                }
            }
            if (header.startsWith(QStringLiteral("No commits yet on "))) {
                status.branch = header.mid(18).trimmed();
            } else if (header.startsWith(QStringLiteral("HEAD (no branch)"))) {
                status.branch = QStringLiteral("HEAD");
            } else {
                const int dotsIdx = header.indexOf(QStringLiteral("..."));
                status.branch = (dotsIdx != -1) ? header.left(dotsIdx).trimmed() : header;
            }
            continue;
        }

        if (rawLine.size() < 2) {
            continue;
        }
        const QChar x = rawLine.at(0);
        const QChar y = rawLine.at(1);
        if (x == QLatin1Char('?') && y == QLatin1Char('?')) {
            ++status.untrackedCount;
        } else {
            if (x != QLatin1Char(' ') && x != QLatin1Char('!')) {
                ++status.stagedCount;
            }
            if (y != QLatin1Char(' ') && y != QLatin1Char('!')) {
                ++status.modifiedCount;
            }
        }
    }
    return status;
}

GitStatusInfo ProjectScanner::readGitStatus(const QString &path)
{
    QProcess git;
    git.setWorkingDirectory(path);
    git.start(QStringLiteral("git"), {QStringLiteral("status"), QStringLiteral("--porcelain=v1"), QStringLiteral("-b")});
    if (git.waitForFinished(2000) && git.exitCode() == 0) {
        return parseGitStatusPorcelain(QString::fromUtf8(git.readAllStandardOutput()));
    }
    return GitStatusInfo{};
}

QDateTime ProjectScanner::lastModifiedRecursive(const QString &path)
{
    qint64 size = 0;
    QDateTime lastModified;
    scanTree(path, size, lastModified);
    return lastModified;
}

void ProjectScanner::scanTree(const QString &path, qint64 &size, QDateTime &lastModified)
{
    size = 0;
    lastModified = QFileInfo(path).lastModified();
    walkDirectory(path, size, lastModified);
}

ProjectInfo ProjectScanner::makeBasicProjectInfo(const QString &path, const QString &group, const QString &relativePath)
{
    ProjectInfo info;
    info.name = QFileInfo(path).fileName();
    info.path = path;
    info.relativePath = relativePath.isEmpty() ? info.name : relativePath;
    info.group = group;
    info.isGitRepo = isGitRepository(path);

    if (info.isGitRepo) {
        info.gitRemoteUrl = readGitConfigValue(path + QStringLiteral("/.git"),
                                               QStringLiteral("remote \"origin\""),
                                               QStringLiteral("url"));
        // Fast .git/HEAD read without spawning git
        QFile headFile(path + QStringLiteral("/.git/HEAD"));
        if (headFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString line = QString::fromUtf8(headFile.readLine()).trimmed();
            if (line.startsWith(QStringLiteral("ref: refs/heads/"))) {
                info.gitBranch = line.mid(16);
            }
        }
    }
    return info;
}

void ProjectScanner::populateProjectDetails(ProjectInfo &info)
{
    if (info.isGitRepo) {
        if (info.gitRemoteUrl.isEmpty()) {
            info.gitRemoteUrl = gitRemoteUrl(info.path);
        }

        const GitStatusInfo status = readGitStatus(info.path);
        if (!status.branch.isEmpty()) {
            info.gitBranch = status.branch;
        } else if (info.gitBranch.isEmpty()) {
            info.gitBranch = gitBranch(info.path);
        }
        info.gitAhead = status.ahead;
        info.gitBehind = status.behind;
        info.gitStagedCount = status.stagedCount;
        info.gitModifiedCount = status.modifiedCount;
        info.gitUntrackedCount = status.untrackedCount;

        // Single git invocation for both last commit time and short commit hash
        QProcess git;
        git.setWorkingDirectory(info.path);
        git.start(QStringLiteral("git"), {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%cI%n%h")});
        if (git.waitForFinished(2000) && git.exitCode() == 0) {
            const QStringList lines = QString::fromUtf8(git.readAllStandardOutput()).trimmed().split(QLatin1Char('\n'));
            if (!lines.isEmpty()) {
                info.lastUpdateTime = QDateTime::fromString(lines.at(0).trimmed(), Qt::ISODate);
            }
            if (lines.size() > 1) {
                info.gitCommit = lines.at(1).trimmed();
            }
        }
    }

    qint64 size = 0;
    QDateTime lastModified;
    scanTree(info.path, size, lastModified);
    info.sizeBytes = size;

    if (!info.lastUpdateTime.isValid()) {
        info.lastUpdateTime = lastModified;
    }
}

void ProjectScanner::scanDirectoryRecursive(const QDir &currentDir, const QString &workspaceRoot, int depth, int maxDepth, ProjectList &projects)
{
    if (depth > maxDepth) {
        return;
    }

    const QString currentPath = currentDir.absolutePath();
    const QString relFromRoot = QDir(workspaceRoot).relativeFilePath(currentPath);

    const QFileInfoList entries = currentDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    for (const QFileInfo &entry : entries) {
        if (entry.isSymLink()) {
            continue;
        }
        const QString name = entry.fileName();
        if (name.startsWith(QLatin1Char('.')) || ignoredDirectoryNames().contains(name)) {
            continue;
        }

        const QString entryPath = entry.absoluteFilePath();
        const QString childRel = QDir(workspaceRoot).relativeFilePath(entryPath);

        if (isGitRepository(entryPath)) {
            QString groupName = (relFromRoot == QStringLiteral(".") || relFromRoot.isEmpty())
                                    ? QString()
                                    : relFromRoot;
            projects.append(makeBasicProjectInfo(entryPath, groupName, childRel));
            continue;
        }

        if (depth < maxDepth) {
            scanDirectoryRecursive(QDir(entryPath), workspaceRoot, depth + 1, maxDepth, projects);
        }
    }
}

ProjectList ProjectScanner::discoverProjects(const QString &workspaceRoot, int maxDepth)
{
    ProjectList projects;
    QDir root(workspaceRoot);
    if (!root.exists()) {
        return projects;
    }

    if (isGitRepository(workspaceRoot)) {
        projects.append(makeBasicProjectInfo(workspaceRoot, QString(), QFileInfo(workspaceRoot).fileName()));
        return projects;
    }

    const int clampedDepth = qMax(1, maxDepth);
    scanDirectoryRecursive(root, workspaceRoot, 1, clampedDepth, projects);
    return projects;
}

ProjectList ProjectScanner::scan(const QString &workspaceRoot, int maxDepth)
{
    ProjectList projects = discoverProjects(workspaceRoot, maxDepth);
    for (ProjectInfo &info : projects) {
        populateProjectDetails(info);
    }
    return projects;
}
