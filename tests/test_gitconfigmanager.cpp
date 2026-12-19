#include "GitConfigManager.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

class TestGitConfigManager : public QObject
{
    Q_OBJECT

private slots:
    void workspaceSkipConfigRoundTrip()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString ws = temp.path();

        QVERIFY(!GitConfigManager::isRepoSkipped(ws, QStringLiteral("gemini"), WorkspaceSkipRuleType::SkipRepo));
        QVERIFY(GitConfigManager::setRepoSkipEntry(ws, QStringLiteral("gemini"), WorkspaceSkipRuleType::SkipRepo, true));
        QVERIFY(GitConfigManager::isRepoSkipped(ws, QStringLiteral("gemini"), WorkspaceSkipRuleType::SkipRepo));
        QVERIFY(GitConfigManager::isRepoSkipped(ws, QStringLiteral("gemini/sub"), WorkspaceSkipRuleType::SkipRepo));
        QVERIFY(!GitConfigManager::isRepoSkipped(ws, QStringLiteral("gemini"), WorkspaceSkipRuleType::SkipBranchReview));

        QVERIFY(GitConfigManager::setRepoSkipEntry(ws, QStringLiteral("probe/doc"), WorkspaceSkipRuleType::SkipBranchReview, true));
        QVERIFY(GitConfigManager::isRepoSkipped(ws, QStringLiteral("probe/doc"), WorkspaceSkipRuleType::SkipBranchReview));

        QVERIFY(GitConfigManager::setRepoSkipEntry(ws, QStringLiteral("gemini"), WorkspaceSkipRuleType::SkipRepo, false));
        QVERIFY(!GitConfigManager::isRepoSkipped(ws, QStringLiteral("gemini"), WorkspaceSkipRuleType::SkipRepo));
        QVERIFY(GitConfigManager::isRepoSkipped(ws, QStringLiteral("probe/doc"), WorkspaceSkipRuleType::SkipBranchReview));
    }

    void credentialDetection()
    {
        QVERIFY(!GitConfigManager::urlHasEmbeddedCredentials(QStringLiteral("https://github.com/brucekomike/kore.git")));
        QVERIFY(!GitConfigManager::urlHasEmbeddedCredentials(QStringLiteral("git@github.com:brucekomike/kore.git")));
        QVERIFY(!GitConfigManager::urlHasEmbeddedCredentials(QStringLiteral("ssh://git@gitlab.motewiki.cn/user/repo.git")));
        const QString userPassUrl = QStringLiteral("https://") + QStringLiteral("user") + QLatin1Char(':') + QStringLiteral("pass") + QStringLiteral("@github.com/brucekomike/kore.git");
        const QString tokenUrl = QStringLiteral("https://") + QStringLiteral("token") + QStringLiteral("@gitlab.motewiki.cn/user/repo.git");
        QVERIFY(GitConfigManager::urlHasEmbeddedCredentials(userPassUrl));
        QVERIFY(GitConfigManager::urlHasEmbeddedCredentials(tokenUrl));
    }

    void remoteCrud()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QProcess init;
        init.setWorkingDirectory(temp.path());
        init.start(QStringLiteral("git"), {QStringLiteral("init")});
        QVERIFY(init.waitForFinished(5000));
        QCOMPARE(init.exitCode(), 0);

        QVERIFY(GitConfigManager::listRemotes(temp.path()).isEmpty());
        QVERIFY(GitConfigManager::addRemote(temp.path(), QStringLiteral("origin"), QStringLiteral("https://github.com/example/repo.git")));
        auto remotes = GitConfigManager::listRemotes(temp.path());
        QCOMPARE(remotes.size(), 1);
        QCOMPARE(remotes.first().name, QStringLiteral("origin"));
        QCOMPARE(remotes.first().fetchUrl, QStringLiteral("https://github.com/example/repo.git"));

        QVERIFY(GitConfigManager::setRemoteUrl(temp.path(), QStringLiteral("origin"), QStringLiteral("https://gitlab.motewiki.cn/example/repo.git")));
        remotes = GitConfigManager::listRemotes(temp.path());
        QCOMPARE(remotes.first().fetchUrl, QStringLiteral("https://gitlab.motewiki.cn/example/repo.git"));

        QVERIFY(GitConfigManager::removeRemote(temp.path(), QStringLiteral("origin")));
        QVERIFY(GitConfigManager::listRemotes(temp.path()).isEmpty());
    }
};

QTEST_MAIN(TestGitConfigManager)
#include "test_gitconfigmanager.moc"
