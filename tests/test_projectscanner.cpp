#include "ProjectScanner.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

class TestProjectScanner : public QObject
{
    Q_OBJECT

private slots:
    void detectsUngroupedGitRepo();
    void detectsGroupedProjects();
    void computesDirectorySize();
    void parsesGitStatusPorcelain();
    void respectsMaxScanDepth();
    void skipsSymlinksToExternalDirectories();

private:
    static void writeFile(const QString &path, const QByteArray &content);
};

void TestProjectScanner::writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(content);
    file.close();
}

void TestProjectScanner::detectsUngroupedGitRepo()
{
    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());

    QDir root(workspace.path());
    QVERIFY(root.mkpath("repoA/.git"));
    writeFile(workspace.path() + "/repoA/README.md", "hello");

    const ProjectList projects = ProjectScanner::scan(workspace.path());
    QCOMPARE(projects.size(), 1);
    QCOMPARE(projects.first().name, QStringLiteral("repoA"));
    QVERIFY(projects.first().group.isEmpty());
    QVERIFY(projects.first().isGitRepo);
}

void TestProjectScanner::detectsGroupedProjects()
{
    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());

    QDir root(workspace.path());
    QVERIFY(root.mkpath("work/serviceA/.git"));
    QVERIFY(root.mkpath("work/sub/serviceB/.git"));
    QVERIFY(root.mkpath("work/plainFolder"));
    writeFile(workspace.path() + "/work/serviceA/main.cpp", "int main(){}");
    writeFile(workspace.path() + "/work/sub/serviceB/main.cpp", "int main(){}");
    writeFile(workspace.path() + "/work/plainFolder/notes.txt", "plain");

    const ProjectList projects = ProjectScanner::scan(workspace.path());
    QCOMPARE(projects.size(), 2);

    bool foundA = false;
    bool foundB = false;
    for (const ProjectInfo &info : projects) {
        if (info.name == QStringLiteral("serviceA")) {
            foundA = true;
            QCOMPARE(info.group, QStringLiteral("work"));
            QVERIFY(info.isGitRepo);
        } else if (info.name == QStringLiteral("serviceB")) {
            foundB = true;
            QCOMPARE(info.group, QStringLiteral("work/sub"));
            QVERIFY(info.isGitRepo);
        }
    }
    QVERIFY(foundA);
    QVERIFY(foundB);
}

void TestProjectScanner::computesDirectorySize()
{
    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());

    QDir root(workspace.path());
    QVERIFY(root.mkpath("repoA/.git"));
    const QByteArray content(1234, 'x');
    writeFile(workspace.path() + "/repoA/data.bin", content);

    const ProjectList projects = ProjectScanner::scan(workspace.path());
    QCOMPARE(projects.size(), 1);
    QVERIFY(projects.first().sizeBytes >= content.size());
}

void TestProjectScanner::parsesGitStatusPorcelain()
{
    const QString cleanOutput = QStringLiteral("## main...origin/main\n");
    const GitStatusInfo clean = ProjectScanner::parseGitStatusPorcelain(cleanOutput);
    QCOMPARE(clean.branch, QStringLiteral("main"));
    QCOMPARE(clean.ahead, 0);
    QCOMPARE(clean.behind, 0);
    QCOMPARE(clean.stagedCount, 0);
    QCOMPARE(clean.modifiedCount, 0);
    QCOMPARE(clean.untrackedCount, 0);

    const QString dirtyOutput = QStringLiteral(
        "## feat/ui...origin/feat/ui [ahead 2, behind 1]\n"
        "M  src/MainWindow.cpp\n"
        " M src/ProjectInfo.h\n"
        "MM src/ProjectScanner.cpp\n"
        "?? src/ConfigBackupManager.h\n"
        "?? src/ConfigBackupManager.cpp\n");
    const GitStatusInfo dirty = ProjectScanner::parseGitStatusPorcelain(dirtyOutput);
    QCOMPARE(dirty.branch, QStringLiteral("feat/ui"));
    QCOMPARE(dirty.ahead, 2);
    QCOMPARE(dirty.behind, 1);
    QCOMPARE(dirty.stagedCount, 2);
    QCOMPARE(dirty.modifiedCount, 2);
    QCOMPARE(dirty.untrackedCount, 2);
}

void TestProjectScanner::respectsMaxScanDepth()
{
    QTemporaryDir workspace;
    QVERIFY(workspace.isValid());

    QDir root(workspace.path());
    QVERIFY(root.mkpath("lvl1/.git"));                  // depth 1
    QVERIFY(root.mkpath("g1/lvl2/.git"));               // depth 2
    QVERIFY(root.mkpath("g1/g2/lvl3/.git"));            // depth 3
    QVERIFY(root.mkpath("g1/g2/g3/lvl4/.git"));         // depth 4 (beyond default 3)

    const ProjectList depth3 = ProjectScanner::discoverProjects(workspace.path(), 3);
    QCOMPARE(depth3.size(), 3);

    const ProjectList depth4 = ProjectScanner::discoverProjects(workspace.path(), 4);
    QCOMPARE(depth4.size(), 4);
}

void TestProjectScanner::skipsSymlinksToExternalDirectories()
{
    QTemporaryDir workspace;
    QTemporaryDir external;
    QVERIFY(workspace.isValid());
    QVERIFY(external.isValid());

    QDir extDir(external.path());
    QVERIFY(extDir.mkpath("extRepo/.git"));
    writeFile(external.path() + "/extRepo/big.bin", QByteArray(10000, 'b'));
    writeFile(external.path() + "/outside.bin", QByteArray(10000, 'o'));

    QDir wsDir(workspace.path());
    QVERIFY(wsDir.mkpath("repoA/.git"));
    writeFile(workspace.path() + "/repoA/small.txt", "hello");

    const bool linkedDir = QFile::link(external.path(), workspace.path() + "/repoA/ext_link");
    const bool linkedRepo = QFile::link(external.path() + "/extRepo", workspace.path() + "/ext_repo_link");
    if (!linkedDir || !linkedRepo) {
        QSKIP("Symlink creation not permitted in this environment");
    }

    const ProjectList projects = ProjectScanner::scan(workspace.path());
    QCOMPARE(projects.size(), 1);
    QCOMPARE(projects.first().name, QStringLiteral("repoA"));
    QVERIFY(projects.first().sizeBytes < 10000);
}

QTEST_APPLESS_MAIN(TestProjectScanner)
#include "test_projectscanner.moc"
