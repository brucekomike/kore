#include "KanbanManager.h"
#include "ProjectPlanManager.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

class TestProjectPlanManager : public QObject
{
    Q_OBJECT

private slots:
    void storagePathHelpersAndSlugify();
    void emptyLoadAndFullMultiRepoRoundTripWithSpecFile();
    void corruptJsonAndNonObjectRootUntouched();
    void referentialCleanupOnDeletes();
    void createLinkedKanbanCardPreservesLegacyCardKeys();
    void buildScheduleOrderingAndOverdueDetection();
    void computeProgressAndExportMarkdown();
};

void TestProjectPlanManager::storagePathHelpersAndSlugify()
{
    const QString ws = QStringLiteral("C:/Work/MySuite/");
    QCOMPARE(ProjectPlanManager::defaultStoragePath(ws),
             QDir::cleanPath(QStringLiteral("C:/Work/MySuite/.local/kore-deck/projects.json")));
    QCOMPARE(ProjectPlanManager::storagePathFromKanbanPath(QStringLiteral("C:/Work/MySuite/.local/kore-deck/kanban.json")),
             QDir::cleanPath(QStringLiteral("C:/Work/MySuite/.local/kore-deck/projects.json")));

    const QString fallback = ProjectPlanManager::defaultStoragePath();
    QVERIFY(fallback.endsWith(QStringLiteral("/projects.json"))
            || fallback.endsWith(QStringLiteral("\\projects.json")));

    QCOMPARE(ProjectPlanManager::slugify(QStringLiteral("Qing Audio Suite!")), QStringLiteral("qing-audio-suite"));
    QCOMPARE(ProjectPlanManager::slugify(QStringLiteral("   ")), QStringLiteral("project"));
    QCOMPARE(ProjectPlanManager::slugify(QStringLiteral("!!!"), QStringLiteral("spec")), QStringLiteral("spec"));
    QCOMPARE(ProjectPlanManager::createLocalSpecFilePath(QStringLiteral("Qing Audio"), QStringLiteral("Architecture Spec")),
             QStringLiteral(".local/kore-deck/specs/qing-audio/architecture-spec.md"));
}

void TestProjectPlanManager::emptyLoadAndFullMultiRepoRoundTripWithSpecFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString projectsPath = ProjectPlanManager::defaultStoragePath(dir.path());

    ProjectPlanManager mgr(projectsPath);
    QString err;
    QVERIFY2(mgr.load(&err), qPrintable(err));
    QVERIFY(mgr.projects(true).isEmpty());

    const QString pid = mgr.createProject(QStringLiteral("Qing Audio Suite"),
                                          QStringLiteral("Multi-repo audio tooling"),
                                          QStringLiteral("ACTIVE"),
                                          QStringLiteral("#2563eb"),
                                          dir.path());
    QVERIFY(!pid.isEmpty());

    const QString r1 = mgr.addRepo(pid, QStringLiteral("qq-daddy-slim"), QStringLiteral("qing-audio/qq-daddy-slim"),
                                   QStringLiteral("app"), QStringLiteral("main"), QStringLiteral("Core desktop app"));
    const QString r2 = mgr.addRepo(pid, QStringLiteral("audio-hub"), QStringLiteral("qing-audio/audio-hub"),
                                   QStringLiteral("cli"), QStringLiteral("develop"));
    QVERIFY(!r1.isEmpty() && !r2.isEmpty());

    QMap<QString, QString> refs;
    refs.insert(r1, QStringLiteral("v0.7.0"));
    refs.insert(r2, QStringLiteral("main"));
    const QString vid = mgr.addVersion(pid, QStringLiteral("v0.7.0"), QStringLiteral("IN_PROGRESS"),
                                       QStringLiteral("2026-12-01"), QStringLiteral("2027-01-15"),
                                       QStringLiteral("Offline planning release"), refs);
    const QString mid = mgr.addMilestone(pid, QStringLiteral("M1"), QStringLiteral("Foundation"),
                                         vid, QStringLiteral("active"), QStringLiteral("2026-12-01"),
                                         QStringLiteral("2026-12-31"));

    const QString specRelPath = ProjectPlanManager::createLocalSpecFilePath(QStringLiteral("qing-audio-suite"),
                                                                            QStringLiteral("Architecture Spec"));
    const QString sid = mgr.addSpec(pid, QStringLiteral("Architecture Spec"), QStringLiteral("approved"),
                                    specRelPath, QStringLiteral("High-level design"), QString(), vid, {r1, r2});
    const QString mdBody = QStringLiteral("# Architecture Spec\n\nOffline-first JSON + Markdown.\n");
    QVERIFY2(mgr.writeSpecFile(pid, sid, dir.path(), mdBody, &err), qPrintable(err));

    const QString fid = mgr.addFeature(pid, QStringLiteral("Project Hub"), QStringLiteral("Qt dialog"),
                                       QStringLiteral("in_progress"), QStringLiteral("high"),
                                       vid, mid, sid, {r1}, QStringLiteral("2026-12-10"), QStringLiteral("2026-12-28"));
    QVERIFY(!fid.isEmpty());
    QVERIFY(mgr.linkBoard(pid, QStringLiteral("board-123"), true));
    QVERIFY2(mgr.save(&err), qPrintable(err));

    // Verify JSON envelope
    QFile f(projectsPath);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    QVERIFY(doc.isObject());
    QCOMPARE(doc.object().value(QStringLiteral("version")).toInt(), 1);
    QCOMPARE(doc.object().value(QStringLiteral("projects")).toArray().size(), 1);

    // Reload and verify case-insensitive lookups + spec file content
    ProjectPlanManager reloaded(projectsPath);
    QVERIFY2(reloaded.load(&err), qPrintable(err));
    const OfflineProject *p = reloaded.findProject(QStringLiteral("QING-AUDIO-SUITE"));
    QVERIFY(p != nullptr);
    QCOMPARE(p->id, pid);
    QCOMPARE(p->status, QStringLiteral("active"));
    QCOMPARE(p->color, QStringLiteral("2563eb"));
    QCOMPARE(p->defaultBoardId, QStringLiteral("board-123"));
    QCOMPARE(p->repos.size(), 2);
    QCOMPARE(p->versions.size(), 1);
    QCOMPARE(p->versions.first().status, QStringLiteral("in_progress"));
    QCOMPARE(p->versions.first().repoRefs.value(r1), QStringLiteral("v0.7.0"));
    QCOMPARE(p->milestones.size(), 1);
    QCOMPARE(p->features.size(), 1);
    QCOMPARE(p->features.first().priority, QStringLiteral("high"));
    QCOMPARE(reloaded.readSpecContent(pid, sid, dir.path(), &err), mdBody);
}

void TestProjectPlanManager::corruptJsonAndNonObjectRootUntouched()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("projects.json"));

    QFile f(path);
    const QByteArray corrupt = "{ bad json [";
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(f.write(corrupt), corrupt.size());
    f.close();

    ProjectPlanManager mgr(path);
    QString err;
    QVERIFY(!mgr.load(&err));
    QVERIFY(!err.isEmpty());
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), corrupt);
    f.close();

    const QByteArray arrayRoot = "[]";
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(f.write(arrayRoot), arrayRoot.size());
    f.close();

    err.clear();
    QVERIFY(!mgr.load(&err));
    QVERIFY(!err.isEmpty());
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), arrayRoot);
    f.close();
}

void TestProjectPlanManager::referentialCleanupOnDeletes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    ProjectPlanManager mgr(dir.filePath(QStringLiteral("projects.json")));

    const QString pid = mgr.createProject(QStringLiteral("Cleanup Test"));
    const QString r1 = mgr.addRepo(pid, QStringLiteral("repo-a"), QStringLiteral("a"));
    const QString r2 = mgr.addRepo(pid, QStringLiteral("repo-b"), QStringLiteral("b"));
    const QString vid = mgr.addVersion(pid, QStringLiteral("v1.0"));
    QVERIFY(mgr.setVersionRepoRef(pid, vid, r1, QStringLiteral("tag-1")));
    QVERIFY(mgr.setVersionRepoRef(pid, vid, r2, QStringLiteral("tag-2")));
    const QString mid = mgr.addMilestone(pid, QStringLiteral("M1"), QString(), vid);
    const QString sid = mgr.addSpec(pid, QStringLiteral("Spec1"), QStringLiteral("draft"),
                                    QString(), QString(), QString(), vid, {r1, r2});
    const QString fid = mgr.addFeature(pid, QStringLiteral("Feat1"), QString(), QStringLiteral("planned"),
                                       QStringLiteral("medium"), vid, mid, sid, {r1, r2});
    QVERIFY(mgr.linkBoard(pid, QStringLiteral("b1"), true));
    QVERIFY(mgr.linkBoard(pid, QStringLiteral("b2"), false));

    QVERIFY(mgr.removeRepo(pid, r1));
    QCOMPARE(mgr.findSpec(pid, sid)->repoIds, QStringList{r2});
    QCOMPARE(mgr.findFeature(pid, fid)->repoIds, QStringList{r2});
    QVERIFY(!mgr.findVersion(pid, vid)->repoRefs.contains(r1));
    QVERIFY(mgr.findVersion(pid, vid)->repoRefs.contains(r2));

    QVERIFY(mgr.deleteSpec(pid, sid));
    QVERIFY(mgr.findFeature(pid, fid)->specId.isEmpty());

    QVERIFY(mgr.deleteMilestone(pid, mid));
    QVERIFY(mgr.findFeature(pid, fid)->milestoneId.isEmpty());

    const QString sid2 = mgr.addSpec(pid, QStringLiteral("Spec2"), QStringLiteral("draft"),
                                     QString(), QString(), QString(), vid);
    const QString mid2 = mgr.addMilestone(pid, QStringLiteral("M2"), QString(), vid);
    QVERIFY(mgr.deleteVersion(pid, vid));
    QVERIFY(mgr.findSpec(pid, sid2)->versionId.isEmpty());
    QVERIFY(mgr.findMilestone(pid, mid2)->versionId.isEmpty());
    QVERIFY(mgr.findFeature(pid, fid)->versionId.isEmpty());

    QVERIFY(mgr.unlinkBoard(pid, QStringLiteral("b1")));
    QCOMPARE(mgr.findProject(pid)->boardIds, QStringList{QStringLiteral("b2")});
    QCOMPARE(mgr.findProject(pid)->defaultBoardId, QStringLiteral("b2"));
    QVERIFY(mgr.unlinkBoard(pid, QStringLiteral("b2")));
    QVERIFY(mgr.findProject(pid)->boardIds.isEmpty());
    QVERIFY(mgr.findProject(pid)->defaultBoardId.isEmpty());
}

void TestProjectPlanManager::createLinkedKanbanCardPreservesLegacyCardKeys()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString kanbanPath = KanbanManager::defaultStoragePath(dir.path());
    const QString projectsPath = ProjectPlanManager::storagePathFromKanbanPath(kanbanPath);

    KanbanManager kanban(kanbanPath);
    const QString boardId = kanban.createBoard(QStringLiteral("Main Board"), QString(), dir.path(), true);
    const QString unlinkedCardId = kanban.createCard(boardId, QString(), QStringLiteral("Legacy Task"));

    ProjectPlanManager plan(projectsPath);
    const QString pid = plan.createProject(QStringLiteral("Linked Project"), QString(), QStringLiteral("active"),
                                           QStringLiteral("3b82f6"), dir.path());
    const QString r1 = plan.addRepo(pid, QStringLiteral("kore"), QStringLiteral("kore"));
    const QString vid = plan.addVersion(pid, QStringLiteral("v1.0"));
    const QString mid = plan.addMilestone(pid, QStringLiteral("M1"), QString(), vid);
    const QString fid = plan.addFeature(pid, QStringLiteral("Feature X"), QStringLiteral("Ship it"),
                                        QStringLiteral("planned"), QStringLiteral("critical"),
                                        vid, mid, QString(), {r1}, QString(), QStringLiteral("2027-02-01"));
    QVERIFY(plan.linkBoard(pid, boardId, true));

    QString err;
    const QString linkedCardId = plan.createLinkedKanbanCard(pid, fid, kanban, QString(), QString(), &err);
    QVERIFY2(!linkedCardId.isEmpty(), qPrintable(err));
    QVERIFY2(kanban.save(&err), qPrintable(err));
    QVERIFY2(plan.save(&err), qPrintable(err));

    const KanbanCard *c = kanban.findCard(boardId, linkedCardId);
    QVERIFY(c != nullptr);
    QCOMPARE(c->projectId, pid);
    QCOMPARE(c->versionId, vid);
    QCOMPARE(c->milestoneId, mid);
    QCOMPARE(c->featureId, fid);
    QCOMPARE(c->repoId, r1);
    QCOMPARE(plan.findFeature(pid, fid)->cardIds, QStringList{linkedCardId});

    // Verify raw JSON: unlinked card has EXACTLY 9 original keys
    QFile f(kanbanPath);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    const QJsonArray cards = doc.object().value(QStringLiteral("boards")).toArray().at(0)
                                 .toObject().value(QStringLiteral("stacks")).toArray().at(0)
                                 .toObject().value(QStringLiteral("cards")).toArray();
    QCOMPARE(cards.size(), 2);

    const QSet<QString> expectedLegacyKeys = {
        QStringLiteral("id"), QStringLiteral("title"), QStringLiteral("description"),
        QStringLiteral("order"), QStringLiteral("dueDate"), QStringLiteral("done"),
        QStringLiteral("completedAt"), QStringLiteral("labelIds"), QStringLiteral("createdAt"),
    };
    bool checkedUnlinked = false;
    bool checkedLinked = false;
    for (const QJsonValue &v : cards) {
        const QJsonObject obj = v.toObject();
        const QStringList keys = obj.keys();
        const QSet<QString> keySet(keys.begin(), keys.end());
        if (obj.value(QStringLiteral("id")).toString() == unlinkedCardId) {
            QCOMPARE(keySet, expectedLegacyKeys);
            checkedUnlinked = true;
        } else if (obj.value(QStringLiteral("id")).toString() == linkedCardId) {
            QVERIFY(keySet.contains(QStringLiteral("projectId")));
            QVERIFY(keySet.contains(QStringLiteral("versionId")));
            QVERIFY(keySet.contains(QStringLiteral("milestoneId")));
            QVERIFY(keySet.contains(QStringLiteral("featureId")));
            QVERIFY(keySet.contains(QStringLiteral("repoId")));
            checkedLinked = true;
        }
    }
    QVERIFY(checkedUnlinked && checkedLinked);
}

void TestProjectPlanManager::buildScheduleOrderingAndOverdueDetection()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDate today = QDate::currentDate();
    const QString pastDate = today.addDays(-10).toString(Qt::ISODate);
    const QString futureDate = today.addDays(10).toString(Qt::ISODate);
    const QString laterDate = today.addDays(30).toString(Qt::ISODate);

    KanbanManager kanban(dir.filePath(QStringLiteral("kanban.json")));
    const QString bid = kanban.createBoard(QStringLiteral("B"));

    ProjectPlanManager plan(dir.filePath(QStringLiteral("projects.json")));
    const QString pid = plan.createProject(QStringLiteral("Sched"));
    const QString vid = plan.addVersion(pid, QStringLiteral("v1.0"), QStringLiteral("in_progress"),
                                        QString(), laterDate);
    const QString mid = plan.addMilestone(pid, QStringLiteral("Past MS"), QString(), vid,
                                          QStringLiteral("active"), QString(), pastDate);
    const QString fidDone = plan.addFeature(pid, QStringLiteral("Done Past"), QString(), QStringLiteral("done"),
                                            QStringLiteral("medium"), vid, mid, QString(), {}, QString(), pastDate);
    const QString fidFuture = plan.addFeature(pid, QStringLiteral("Future Feat"), QString(), QStringLiteral("planned"),
                                              QStringLiteral("medium"), vid, mid, QString(), {}, QString(), futureDate);
    Q_UNUSED(fidDone);
    Q_UNUSED(fidFuture);

    const QString cardId = kanban.createCard(bid, QString(), QStringLiteral("Overdue Card"), QString(), pastDate);
    QVERIFY(kanban.setCardLinks(bid, cardId, pid, vid, mid, QString(), QString()));

    const QList<ScheduleItem> schedule = plan.buildSchedule(pid, &kanban);
    QCOMPARE(schedule.size(), 5);
    QCOMPARE(schedule.at(0).dueDate, pastDate);
    QCOMPARE(schedule.at(0).title, QStringLiteral("Past MS"));
    QVERIFY(schedule.at(0).overdue);
    // Done feature in the past is NOT overdue
    bool foundDone = false;
    bool foundCard = false;
    for (const ScheduleItem &item : schedule) {
        if (item.title == QStringLiteral("Done Past")) {
            QVERIFY(!item.overdue);
            foundDone = true;
        } else if (item.title == QStringLiteral("Overdue Card")) {
            QVERIFY(item.overdue);
            foundCard = true;
        }
    }
    QVERIFY(foundDone && foundCard);
    QCOMPARE(schedule.last().dueDate, laterDate);
    QCOMPARE(schedule.last().kind, QStringLiteral("version"));
}

void TestProjectPlanManager::computeProgressAndExportMarkdown()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    KanbanManager kanban(dir.filePath(QStringLiteral("kanban.json")));
    const QString bid = kanban.createBoard(QStringLiteral("Board"));

    ProjectPlanManager plan(dir.filePath(QStringLiteral("projects.json")));
    const QString pid = plan.createProject(QStringLiteral("ProgressProj"), QStringLiteral("Tracking test"));
    plan.addRepo(pid, QStringLiteral("app"), QStringLiteral("app"), QStringLiteral("app"));
    const QString vid = plan.addVersion(pid, QStringLiteral("v2.0"));
    plan.addMilestone(pid, QStringLiteral("M1"), QString(), vid, QStringLiteral("completed"));
    plan.addMilestone(pid, QStringLiteral("M2"), QString(), vid, QStringLiteral("planned"));
    plan.addFeature(pid, QStringLiteral("F1"), QString(), QStringLiteral("done"), QStringLiteral("high"), vid);
    plan.addFeature(pid, QStringLiteral("F2"), QString(), QStringLiteral("in_progress"), QStringLiteral("medium"), vid);
    plan.addFeature(pid, QStringLiteral("F3"), QString(), QStringLiteral("blocked"), QStringLiteral("low"), vid);

    const QString pastDate = QDate::currentDate().addDays(-5).toString(Qt::ISODate);
    const QString c1 = kanban.createCard(bid, QString(), QStringLiteral("C1"));
    const QString c2 = kanban.createCard(bid, QString(), QStringLiteral("C2"), QString(), pastDate);
    QVERIFY(kanban.setCardDone(bid, c1, true));
    QVERIFY(kanban.setCardLinks(bid, c1, pid, vid, QString(), QString(), QString()));
    QVERIFY(kanban.setCardLinks(bid, c2, pid, vid, QString(), QString(), QString()));

    const ProjectProgress prog = plan.computeProgress(pid, &kanban);
    QCOMPARE(prog.featureTotal, 3);
    QCOMPARE(prog.featureDone, 1);
    QCOMPARE(prog.featureInProgress, 1);
    QCOMPARE(prog.featureBlocked, 1);
    QCOMPARE(prog.milestoneTotal, 2);
    QCOMPARE(prog.milestoneCompleted, 1);
    QCOMPARE(prog.cardTotal, 2);
    QCOMPARE(prog.cardDone, 1);
    QCOMPARE(prog.cardOverdue, 1);

    const QString md = plan.exportProjectMarkdown(pid, &kanban, dir.path());
    QVERIFY(md.contains(QStringLiteral("# ProgressProj")));
    QVERIFY(md.contains(QStringLiteral("## Repositories")));
    QVERIFY(md.contains(QStringLiteral("## Versions")));
    QVERIFY(md.contains(QStringLiteral("## Milestones")));
    QVERIFY(md.contains(QStringLiteral("## Features")));
    QVERIFY(md.contains(QStringLiteral("Features: 1 / 3 done")));
    QVERIFY(md.contains(QStringLiteral("Kanban Cards: 1 / 2 done (1 overdue)")));
}

QTEST_APPLESS_MAIN(TestProjectPlanManager)
#include "test_projectplanmanager.moc"
