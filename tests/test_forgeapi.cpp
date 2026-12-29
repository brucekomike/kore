#include "ForgeApi.h"

#include <QTest>

class TestForgeApi : public QObject
{
    Q_OBJECT

private slots:
    void parsesOnlyActiveAuthenticatedGitHubAccounts();
    void parsesAuthenticatedGitLabHosts();
    void parsesPaginatedRepositoryResults();
    void rejectsMalformedJson();
};

void TestForgeApi::parsesOnlyActiveAuthenticatedGitHubAccounts()
{
    const QByteArray json = R"json({
        "hosts": {
            "github.example.com": [
                {"state":"success","active":true,"login":"alice"},
                {"state":"success","active":false,"login":"bob"},
                {"state":"error","active":true,"login":"carol"}
            ]
        }
    })json";

    const QList<ForgeApi::Account> accounts = ForgeApi::parseGitHubAccounts(json);
    QCOMPARE(accounts.size(), 1);
    QCOMPARE(accounts.first().host, QStringLiteral("github.example.com"));
    QCOMPARE(accounts.first().login, QStringLiteral("alice"));
}

void TestForgeApi::parsesAuthenticatedGitLabHosts()
{
    const QByteArray json = R"json({
        "hosts": [
            {"host":"https://gitlab.example.com","state":"success","error":""},
            {"host":"https://gitlab.invalid","state":"error","error":"not logged in"}
        ]
    })json";

    const QList<ForgeApi::Account> accounts = ForgeApi::parseGitLabAccounts(json);
    QCOMPARE(accounts.size(), 1);
    QCOMPARE(accounts.first().host, QStringLiteral("https://gitlab.example.com"));
}

void TestForgeApi::parsesPaginatedRepositoryResults()
{
    const QByteArray githubJson = R"json([
        [{"nameWithOwner":"octo/app","description":"An app","url":"https://github.com/octo/app",
          "updatedAt":"2026-01-01T00:00:00Z","visibility":"private","isPrivate":true}],
        [{"nameWithOwner":"octo/docs","description":null,"url":"https://github.com/octo/docs",
          "updatedAt":"2026-01-02T00:00:00Z","visibility":"public","isPrivate":false}]
    ])json";

    const QList<ForgeApi::Project> githubProjects = ForgeApi::parseGitHubProjects(githubJson);
    QCOMPARE(githubProjects.size(), 2);
    QCOMPARE(githubProjects.first().name, QStringLiteral("octo/app"));
    QCOMPARE(githubProjects.first().visibility, QStringLiteral("private"));

    const QByteArray gitlabJson = R"json([
        {"path_with_namespace":"group/service","name":"service","description":"API",
         "web_url":"https://gitlab.example.com/group/service","last_activity_at":"2026-01-03T00:00:00Z",
         "visibility":"internal"}
    ])json";
    const QList<ForgeApi::Project> gitlabProjects = ForgeApi::parseGitLabProjects(gitlabJson);
    QCOMPARE(gitlabProjects.size(), 1);
    QCOMPARE(gitlabProjects.first().name, QStringLiteral("group/service"));
    QCOMPARE(gitlabProjects.first().url, QStringLiteral("https://gitlab.example.com/group/service"));
}

void TestForgeApi::rejectsMalformedJson()
{
    QVERIFY(ForgeApi::parseGitHubAccounts("not-json").isEmpty());
    QVERIFY(ForgeApi::parseGitLabAccounts("not-json").isEmpty());
    QVERIFY(ForgeApi::parseGitHubProjects("not-json").isEmpty());
    QVERIFY(ForgeApi::parseGitLabProjects("not-json").isEmpty());
}

QTEST_APPLESS_MAIN(TestForgeApi)
#include "test_forgeapi.moc"
