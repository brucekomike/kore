#include "PendingPushManager.h"
#include "ProjectScanner.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

namespace {

bool runGit(const QString &workingDir, const QStringList &args, QString *stdOut = nullptr)
{
    QProcess git;
    if (!workingDir.isEmpty()) {
        git.setWorkingDirectory(workingDir);
    }
    git.start(QStringLiteral("git"), args);
    if (!git.waitForStarted(3000) || !git.waitForFinished(10000)) {
        return false;
    }
    if (stdOut) {
        *stdOut = QString::fromUtf8(git.readAllStandardOutput()).trimmed();
    }
    return git.exitStatus() == QProcess::NormalExit && git.exitCode() == 0;
}

bool writeJsonFile(const QString &path, const QJsonObject &obj)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        return false;
    }
    f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    return true;
}

} // namespace

class TestPendingPushManager : public QObject
{
    Q_OBJECT

private slots:
    void loadAndValidatePendings()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString ws = temp.path();

        QCOMPARE(PendingPushManager::countPendings(ws), 0);
        QVERIFY(PendingPushManager::loadPendings(ws, false).isEmpty());

        const QString dir = PendingPushManager::pendingsDirPath(ws);
        QVERIFY(QDir().mkpath(dir));

        // Valid entry with defaults
        QJsonObject validObj;
        validObj.insert(QStringLiteral("relative_path"), QStringLiteral("om/kore"));
        validObj.insert(QStringLiteral("branch"), QStringLiteral("main"));
        validObj.insert(QStringLiteral("ahead_count"), 2);
        validObj.insert(QStringLiteral("reason"), QStringLiteral("unpushed feature"));
        validObj.insert(QStringLiteral("source"), QStringLiteral("workspace-clean"));
        QVERIFY(writeJsonFile(QDir(dir).filePath(QStringLiteral("01-valid.json")), validObj));

        // Invalid JSON
        {
            QFile bad(QDir(dir).filePath(QStringLiteral("02-bad.json")));
            QVERIFY(bad.open(QIODevice::WriteOnly | QIODevice::Text));
            bad.write("{not valid json");
        }

        // Missing branch
        QJsonObject missingBranch;
        missingBranch.insert(QStringLiteral("relative_path"), QStringLiteral("om/other"));
        QVERIFY(writeJsonFile(QDir(dir).filePath(QStringLiteral("03-missing-branch.json")), missingBranch));

        QCOMPARE(PendingPushManager::countPendings(ws), 3);
        const QList<PendingPushEntry> entries = PendingPushManager::loadPendings(ws, false);
        QCOMPARE(entries.size(), 3);

        QVERIFY(entries[0].valid);
        QCOMPARE(entries[0].remote, QStringLiteral("origin"));
        QCOMPARE(entries[0].targetRef, QStringLiteral("main"));
        QCOMPARE(entries[0].repoPath, QDir(ws).filePath(QStringLiteral("om/kore")));
        QCOMPARE(entries[0].aheadCount, 2);

        QVERIFY(!entries[1].valid);
        QVERIFY(!entries[1].parseError.isEmpty());

        QVERIFY(!entries[2].valid);
        QVERIFY(entries[2].parseError.contains(QStringLiteral("branch"), Qt::CaseInsensitive));
    }

    void liveVerificationAndStaleDetection()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString ws = temp.path();
        const QString barePath = QDir(ws).filePath(QStringLiteral("remote.git"));
        const QString repoPath = QDir(ws).filePath(QStringLiteral("proj"));

        QVERIFY(runGit(ws, {QStringLiteral("init"), QStringLiteral("--bare"), barePath}));
        QVERIFY(runGit(ws, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main"), repoPath}));
        QVERIFY(runGit(repoPath, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("test@example.com")}));
        QVERIFY(runGit(repoPath, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Tester")}));
        QVERIFY(runGit(repoPath, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), barePath}));

        // Initial commit + push
        {
            QFile f(QDir(repoPath).filePath(QStringLiteral("README.md")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("hello\n");
        }
        QVERIFY(runGit(repoPath, {QStringLiteral("add"), QStringLiteral("README.md")}));
        QVERIFY(runGit(repoPath, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("init")}));
        QVERIFY(runGit(repoPath, {QStringLiteral("push"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")}));

        // Second commit ahead
        {
            QFile f(QDir(repoPath).filePath(QStringLiteral("README.md")));
            QVERIFY(f.open(QIODevice::Append));
            f.write("world\n");
        }
        QVERIFY(runGit(repoPath, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("second")}));
        const QString headSha = ProjectScanner::gitCommitHash(repoPath);
        QVERIFY(!headSha.isEmpty());

        QJsonObject obj;
        obj.insert(QStringLiteral("relative_path"), QStringLiteral("proj"));
        obj.insert(QStringLiteral("repo_path"), repoPath);
        obj.insert(QStringLiteral("branch"), QStringLiteral("main"));
        obj.insert(QStringLiteral("remote"), QStringLiteral("origin"));
        obj.insert(QStringLiteral("target_ref"), QStringLiteral("main"));
        obj.insert(QStringLiteral("head_commit"), headSha);
        obj.insert(QStringLiteral("ahead_count"), 1);
        const QString pendingFile = QDir(PendingPushManager::pendingsDirPath(ws)).filePath(QStringLiteral("proj.json"));
        QVERIFY(writeJsonFile(pendingFile, obj));

        QList<PendingPushEntry> entries = PendingPushManager::loadPendings(ws, true);
        QCOMPARE(entries.size(), 1);
        QVERIFY(entries[0].valid);
        QVERIFY(entries[0].repoExists);
        QVERIFY(!entries[0].stale);
        QVERIFY(!entries[0].pushBlocked);
        QCOMPARE(entries[0].liveAheadCount, 1);

        // Move HEAD -> stale
        {
            QFile f(QDir(repoPath).filePath(QStringLiteral("README.md")));
            QVERIFY(f.open(QIODevice::Append));
            f.write("third\n");
        }
        QVERIFY(runGit(repoPath, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("third")}));
        entries = PendingPushManager::loadPendings(ws, true);
        QVERIFY(entries[0].stale);
        QVERIFY(entries[0].warnings.join(QLatin1Char('\n')).contains(QStringLiteral("HEAD moved")));

        // Switch branch -> stale branch warning
        QVERIFY(runGit(repoPath, {QStringLiteral("checkout"), QStringLiteral("-b"), QStringLiteral("feature")}));
        entries = PendingPushManager::loadPendings(ws, true);
        QVERIFY(entries[0].stale);
        QVERIFY(entries[0].warnings.join(QLatin1Char('\n')).contains(QStringLiteral("Branch changed")));
    }

    void credentialBlocking()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString ws = temp.path();
        const QString repoPath = QDir(ws).filePath(QStringLiteral("cred-repo"));
        QVERIFY(runGit(ws, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main"), repoPath}));
        const QString credUrl = QStringLiteral("https://") + QStringLiteral("user") + QLatin1Char(':') + QStringLiteral("secret") + QStringLiteral("@example.com/repo.git");
        QVERIFY(runGit(repoPath, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), credUrl}));

        QJsonObject obj;
        obj.insert(QStringLiteral("relative_path"), QStringLiteral("cred-repo"));
        obj.insert(QStringLiteral("branch"), QStringLiteral("main"));
        QVERIFY(writeJsonFile(QDir(PendingPushManager::pendingsDirPath(ws)).filePath(QStringLiteral("cred.json")), obj));

        const QList<PendingPushEntry> entries = PendingPushManager::loadPendings(ws, true);
        QCOMPARE(entries.size(), 1);
        QVERIFY(entries[0].hasEmbeddedCredentials);
        QVERIFY(entries[0].pushBlocked);

        QString err;
        QVERIFY(!PendingPushManager::pushEntry(entries[0], true, nullptr, &err));
        QVERIFY(err.contains(QStringLiteral("credentials"), Qt::CaseInsensitive));
    }

    void pushAndDismiss()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString ws = temp.path();
        const QString barePath = QDir(ws).filePath(QStringLiteral("remote.git"));
        const QString repoPath = QDir(ws).filePath(QStringLiteral("proj"));

        QVERIFY(runGit(ws, {QStringLiteral("init"), QStringLiteral("--bare"), barePath}));
        QVERIFY(runGit(ws, {QStringLiteral("init"), QStringLiteral("-b"), QStringLiteral("main"), repoPath}));
        QVERIFY(runGit(repoPath, {QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("test@example.com")}));
        QVERIFY(runGit(repoPath, {QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Tester")}));
        QVERIFY(runGit(repoPath, {QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), barePath}));

        {
            QFile f(QDir(repoPath).filePath(QStringLiteral("a.txt")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("1\n");
        }
        QVERIFY(runGit(repoPath, {QStringLiteral("add"), QStringLiteral("a.txt")}));
        QVERIFY(runGit(repoPath, {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("c1")}));
        QVERIFY(runGit(repoPath, {QStringLiteral("push"), QStringLiteral("-u"), QStringLiteral("origin"), QStringLiteral("main")}));

        {
            QFile f(QDir(repoPath).filePath(QStringLiteral("a.txt")));
            QVERIFY(f.open(QIODevice::Append));
            f.write("2\n");
        }
        QVERIFY(runGit(repoPath, {QStringLiteral("commit"), QStringLiteral("-am"), QStringLiteral("c2")}));
        const QString headSha = ProjectScanner::gitCommitHash(repoPath);

        QJsonObject obj;
        obj.insert(QStringLiteral("relative_path"), QStringLiteral("proj"));
        obj.insert(QStringLiteral("branch"), QStringLiteral("main"));
        obj.insert(QStringLiteral("remote"), QStringLiteral("origin"));
        obj.insert(QStringLiteral("target_ref"), QStringLiteral("main"));
        obj.insert(QStringLiteral("head_commit"), headSha);
        const QString pushFile = QDir(PendingPushManager::pendingsDirPath(ws)).filePath(QStringLiteral("push.json"));
        const QString dismissFile = QDir(PendingPushManager::pendingsDirPath(ws)).filePath(QStringLiteral("dismiss.json"));
        QVERIFY(writeJsonFile(pushFile, obj));
        QVERIFY(writeJsonFile(dismissFile, obj));

        const QList<PendingPushEntry> entries = PendingPushManager::loadPendings(ws, true);
        QCOMPARE(entries.size(), 2);

        // Dismiss one without pushing
        QString err;
        QVERIFY(PendingPushManager::dismissEntry(entries[0], &err));
        QVERIFY(!QFileInfo::exists(entries[0].filePath));

        // Push the other
        QString out;
        QVERIFY2(PendingPushManager::pushEntry(entries[1], false, &out, &err), qPrintable(err));
        QVERIFY(!QFileInfo::exists(entries[1].filePath));
        QCOMPARE(PendingPushManager::countPendings(ws), 0);

        // Verify bare remote received commit c2
        QString remoteHead;
        QVERIFY(runGit(barePath, {QStringLiteral("rev-parse"), QStringLiteral("--short"), QStringLiteral("main")}, &remoteHead));
        QCOMPARE(remoteHead, headSha);
    }
};

QTEST_MAIN(TestPendingPushManager)
#include "test_pendingpushmanager.moc"
