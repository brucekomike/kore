#include "KanbanManager.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

class TestKanbanManager : public QObject
{
    Q_OBJECT

private slots:
    void missingFileLoadsEmptyAndRoundTripsAllFields();
    void atomicSaveEnvelopeAndCorruptFileUntouched();
    void workspaceFilteringAndCaseInsensitiveLookups();
    void defaultTargetStackPreferenceAndFallback();
    void setCardDoneIndependentOfStack();
    void moveCardAcrossAndWithinStacksDeterministic();
    void deleteLabelStripsFromAllCards();
    void detectWorkspaceBoardHintParsesSafely();
    void defaultStoragePathUsesWorkspaceLocalKoreDeck();
    void cardLinksOptionalAndBackwardCompatible();
};

void TestKanbanManager::missingFileLoadsEmptyAndRoundTripsAllFields()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString jsonPath = dir.filePath(QStringLiteral("sub/kanban.json"));

    KanbanManager mgr(jsonPath);
    QString err;
    QVERIFY2(mgr.load(&err), qPrintable(err));
    QVERIFY(mgr.boards(true).isEmpty());

    const QString ws = QStringLiteral("C:/Work/DemoProject/");
    const QString boardId = mgr.createBoard(QStringLiteral("Demo Board"), QStringLiteral("#2563EB"), ws, true);
    QVERIFY(!boardId.isEmpty());

    const QString labelId = mgr.createLabel(boardId, QStringLiteral("Bug"), QStringLiteral("#ef4444"));
    QVERIFY(!labelId.isEmpty());

    const QString cardId = mgr.createCard(boardId,
                                          QString(),
                                          QStringLiteral("Fix crash"),
                                          QStringLiteral("Happens on startup"),
                                          QStringLiteral("2027-01-15"),
                                          {labelId});
    QVERIFY(!cardId.isEmpty());
    QVERIFY(mgr.setCardDone(boardId, cardId, true));

    QVERIFY2(mgr.save(&err), qPrintable(err));

    KanbanManager reloaded(jsonPath);
    QVERIFY2(reloaded.load(&err), qPrintable(err));

    const KanbanBoard *b = reloaded.findBoard(boardId);
    QVERIFY(b != nullptr);
    QCOMPARE(b->title, QStringLiteral("Demo Board"));
    QCOMPARE(b->color, QStringLiteral("2563EB"));
    QCOMPARE(b->archived, false);
    QCOMPARE(b->workspacePath, QDir::cleanPath(ws));
    QCOMPARE(b->labels.size(), 1);
    QCOMPARE(b->labels.first().title, QStringLiteral("Bug"));
    QCOMPARE(b->labels.first().color, QStringLiteral("ef4444"));
    QCOMPARE(b->stacks.size(), 3);

    const KanbanCard *c = reloaded.findCard(boardId, cardId);
    QVERIFY(c != nullptr);
    QCOMPARE(c->title, QStringLiteral("Fix crash"));
    QCOMPARE(c->description, QStringLiteral("Happens on startup"));
    QCOMPARE(c->dueDate, QStringLiteral("2027-01-15"));
    QCOMPARE(c->done, true);
    QVERIFY(!c->completedAt.isEmpty());
    QVERIFY(!c->createdAt.isEmpty());
    QCOMPARE(c->labelIds, QStringList{labelId});
    QCOMPARE(c->order, 0);
}

void TestKanbanManager::atomicSaveEnvelopeAndCorruptFileUntouched()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString jsonPath = dir.filePath(QStringLiteral("kanban.json"));

    KanbanManager mgr(jsonPath);
    mgr.createBoard(QStringLiteral("Alpha"));
    QString err;
    QVERIFY2(mgr.save(&err), qPrintable(err));

    QFile f(jsonPath);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    QVERIFY(doc.isObject());
    QCOMPARE(doc.object().value(QStringLiteral("version")).toInt(), 1);
    QVERIFY(doc.object().value(QStringLiteral("boards")).isArray());

    const QByteArray corruptBytes = "{ not valid json !!!";
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(f.write(corruptBytes), corruptBytes.size());
    f.close();

    KanbanManager corruptMgr(jsonPath);
    QString loadErr;
    QVERIFY(!corruptMgr.load(&loadErr));
    QVERIFY(!loadErr.isEmpty());

    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), corruptBytes);
    f.close();
}

void TestKanbanManager::workspaceFilteringAndCaseInsensitiveLookups()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    KanbanManager mgr(dir.filePath(QStringLiteral("kanban.json")));

    const QString bGlobal = mgr.createBoard(QStringLiteral("Global Ops"), QStringLiteral("111111"), QString(), true);
    const QString bWs = mgr.createBoard(QStringLiteral("Project Alpha"), QStringLiteral("222222"),
                                        QStringLiteral("C:/Users/Dev/Alpha/"), true);
    const QString bWsArchived = mgr.createBoard(QStringLiteral("Old Alpha"), QStringLiteral("333333"),
                                                QStringLiteral("C:/Users/Dev/Alpha"), true);
    const QString bOther = mgr.createBoard(QStringLiteral("Other"), QStringLiteral("444444"),
                                           QStringLiteral("C:/Users/Dev/Beta"), true);
    QVERIFY(mgr.setBoardArchived(bWsArchived, true));

    QCOMPARE(mgr.boards(false).size(), 3);
    QCOMPARE(mgr.boards(true).size(), 4);

#ifdef Q_OS_WIN
    const QString queryWs = QStringLiteral("c:\\users\\dev\\alpha");
#else
    const QString queryWs = QStringLiteral("C:/Users/Dev/Alpha");
#endif

    QCOMPARE(mgr.boardsForWorkspace(queryWs, false, false).size(), 1);
    QCOMPARE(mgr.boardsForWorkspace(queryWs, false, false).first().id, bWs);
    QCOMPARE(mgr.boardsForWorkspace(queryWs, false, true).size(), 2);
    QCOMPARE(mgr.boardsForWorkspace(queryWs, true, false).size(), 2);
    QCOMPARE(mgr.boardsForWorkspace(queryWs, true, true).size(), 3);

    QVERIFY(mgr.findBoard(QStringLiteral("project alpha")) != nullptr);
    QCOMPARE(mgr.findBoard(QStringLiteral("PROJECT ALPHA"))->id, bWs);
    QVERIFY(mgr.findBoard(bWs.toUpper()) != nullptr);
    QVERIFY(mgr.findStack(bGlobal, QStringLiteral("to-do")) != nullptr);
    QVERIFY(mgr.findBoard(bOther) != nullptr);
}

void TestKanbanManager::defaultTargetStackPreferenceAndFallback()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    KanbanManager mgr(dir.filePath(QStringLiteral("kanban.json")));

    const QString b1 = mgr.createBoard(QStringLiteral("Preferred"), QString(), QString(), false);
    const QString sReview = mgr.createStack(b1, QStringLiteral("Review"));
    const QString sPending = mgr.createStack(b1, QStringLiteral("Pending"));
    const QString sDone = mgr.createStack(b1, QStringLiteral("Done"));
    Q_UNUSED(sReview);
    Q_UNUSED(sDone);
    QCOMPARE(mgr.defaultTargetStackId(b1), sPending);

    QVERIFY(mgr.setStackArchived(b1, sPending, true));
    QCOMPARE(mgr.defaultTargetStackId(b1), sReview);

    const QString b2 = mgr.createBoard(QStringLiteral("Fallback"), QString(), QString(), false);
    const QString sA = mgr.createStack(b2, QStringLiteral("Inbox"));
    const QString sB = mgr.createStack(b2, QStringLiteral("Archive"));
    Q_UNUSED(sB);
    QCOMPARE(mgr.defaultTargetStackId(b2), sA);
}

void TestKanbanManager::setCardDoneIndependentOfStack()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    KanbanManager mgr(dir.filePath(QStringLiteral("kanban.json")));

    const QString b = mgr.createBoard(QStringLiteral("Independence"));
    const QString todoId = mgr.findStack(b, QStringLiteral("To-do"))->id;
    const QString cardId = mgr.createCard(b, todoId, QStringLiteral("Task"));

    QVERIFY(mgr.setCardDone(b, cardId, true));
    QCOMPARE(mgr.findStackIdForCard(b, cardId), todoId);
    QVERIFY(mgr.findCard(b, cardId)->done);
    QVERIFY(!mgr.findCard(b, cardId)->completedAt.isEmpty());

    QVERIFY(mgr.setCardDone(b, cardId, false));
    QCOMPARE(mgr.findStackIdForCard(b, cardId), todoId);
    QVERIFY(!mgr.findCard(b, cardId)->done);
    QVERIFY(mgr.findCard(b, cardId)->completedAt.isEmpty());
}

void TestKanbanManager::moveCardAcrossAndWithinStacksDeterministic()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    KanbanManager mgr(dir.filePath(QStringLiteral("kanban.json")));

    const QString b = mgr.createBoard(QStringLiteral("MoveTest"));
    const QString todoId = mgr.findStack(b, QStringLiteral("To-do"))->id;
    const QString doingId = mgr.findStack(b, QStringLiteral("Doing"))->id;

    const QString c1 = mgr.createCard(b, todoId, QStringLiteral("One"));
    const QString c2 = mgr.createCard(b, todoId, QStringLiteral("Two"));
    const QString c3 = mgr.createCard(b, todoId, QStringLiteral("Three"));

    // Move c3 to top of same stack
    QVERIFY(mgr.moveCard(b, c3, todoId, 0));
    const auto *todo = mgr.findStack(b, todoId);
    QCOMPARE(todo->cards.size(), 3);
    QCOMPARE(todo->cards.at(0).id, c3);
    QCOMPARE(todo->cards.at(0).order, 0);
    QCOMPARE(todo->cards.at(1).id, c1);
    QCOMPARE(todo->cards.at(1).order, 1);
    QCOMPARE(todo->cards.at(2).id, c2);
    QCOMPARE(todo->cards.at(2).order, 2);

    // Move c1 to Doing stack
    QVERIFY(mgr.moveCard(b, c1, doingId, 0));
    todo = mgr.findStack(b, todoId);
    const auto *doing = mgr.findStack(b, doingId);
    QCOMPARE(todo->cards.size(), 2);
    QCOMPARE(todo->cards.at(0).id, c3);
    QCOMPARE(todo->cards.at(0).order, 0);
    QCOMPARE(todo->cards.at(1).id, c2);
    QCOMPARE(todo->cards.at(1).order, 1);
    QCOMPARE(doing->cards.size(), 1);
    QCOMPARE(doing->cards.at(0).id, c1);
    QCOMPARE(doing->cards.at(0).order, 0);
}

void TestKanbanManager::deleteLabelStripsFromAllCards()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    KanbanManager mgr(dir.filePath(QStringLiteral("kanban.json")));

    const QString b = mgr.createBoard(QStringLiteral("Labels"));
    const QString l1 = mgr.createLabel(b, QStringLiteral("Urgent"), QStringLiteral("ff0000"));
    const QString l2 = mgr.createLabel(b, QStringLiteral("Docs"), QStringLiteral("00ff00"));

    const QString c1 = mgr.createCard(b, QStringLiteral("To-do"), QStringLiteral("A"), QString(), QString(), {l1, l2});
    const QString c2 = mgr.createCard(b, QStringLiteral("Doing"), QStringLiteral("B"), QString(), QString(), {l1});

    QVERIFY(mgr.deleteLabel(b, l1));
    QVERIFY(mgr.findLabel(b, l1) == nullptr);
    QCOMPARE(mgr.findCard(b, c1)->labelIds, QStringList{l2});
    QVERIFY(mgr.findCard(b, c2)->labelIds.isEmpty());
}

void TestKanbanManager::detectWorkspaceBoardHintParsesSafely()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(KanbanManager::detectWorkspaceBoardHint(dir.path()).isEmpty());

    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral(".config")));
    const QString cfgPath = dir.filePath(QStringLiteral(".config/.mission-kickoff.sh"));

    // Double-quoted
    QFile f(cfgPath);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write("# MK_TASK_BOARD_NAME=\"Ignored\"\nexport MK_TASK_BOARD_NAME=\"My Kanban\"\n");
    f.close();
    QCOMPARE(KanbanManager::detectWorkspaceBoardHint(dir.path()), QStringLiteral("My Kanban"));

    // Single-quoted
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write("MK_TASK_BOARD_NAME='Single Quoted Board'\n");
    f.close();
    QCOMPARE(KanbanManager::detectWorkspaceBoardHint(dir.path()), QStringLiteral("Single Quoted Board"));

    // Unquoted
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write("MK_TASK_BOARD_NAME=PlainBoard # trailing comment\n");
    f.close();
    QCOMPARE(KanbanManager::detectWorkspaceBoardHint(dir.path()), QStringLiteral("PlainBoard"));
}

void TestKanbanManager::defaultStoragePathUsesWorkspaceLocalKoreDeck()
{
    const QString ws = QStringLiteral("C:/Work/MyRepo/");
    const QString expected = QDir::cleanPath(QStringLiteral("C:/Work/MyRepo/.local/kore-deck/kanban.json"));
    QCOMPARE(KanbanManager::defaultStoragePath(ws), expected);

    const QString fallback = KanbanManager::defaultStoragePath();
    QVERIFY(fallback.endsWith(QStringLiteral("/kanban.json"))
            || fallback.endsWith(QStringLiteral("\\kanban.json")));
    QVERIFY(!fallback.contains(QStringLiteral(".local/kore-deck")));
}

void TestKanbanManager::cardLinksOptionalAndBackwardCompatible()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString jsonPath = dir.filePath(QStringLiteral("kanban.json"));

    KanbanManager mgr(jsonPath);
    const QString b = mgr.createBoard(QStringLiteral("LinkBoard"));
    const QString unlinkedId = mgr.createCard(b, QString(), QStringLiteral("Plain Card"));
    const QString linkedId = mgr.createCard(b, QString(), QStringLiteral("Linked Card"));
    QVERIFY(mgr.setCardLinks(b, linkedId,
                             QStringLiteral("proj-1"),
                             QStringLiteral("ver-1"),
                             QStringLiteral("ms-1"),
                             QStringLiteral("feat-1"),
                             QStringLiteral("repo-1")));

    QString err;
    QVERIFY2(mgr.save(&err), qPrintable(err));

    QFile f(jsonPath);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    const QJsonArray cards = doc.object().value(QStringLiteral("boards")).toArray().at(0)
                                 .toObject().value(QStringLiteral("stacks")).toArray().at(0)
                                 .toObject().value(QStringLiteral("cards")).toArray();
    QCOMPARE(cards.size(), 2);

    const QSet<QString> expectedNineKeys = {
        QStringLiteral("id"), QStringLiteral("title"), QStringLiteral("description"),
        QStringLiteral("order"), QStringLiteral("dueDate"), QStringLiteral("done"),
        QStringLiteral("completedAt"), QStringLiteral("labelIds"), QStringLiteral("createdAt"),
    };
    for (const QJsonValue &v : cards) {
        const QJsonObject obj = v.toObject();
        const QStringList keys = obj.keys();
        const QSet<QString> keySet(keys.begin(), keys.end());
        if (obj.value(QStringLiteral("id")).toString() == unlinkedId) {
            QCOMPARE(keySet, expectedNineKeys);
        } else if (obj.value(QStringLiteral("id")).toString() == linkedId) {
            QCOMPARE(obj.value(QStringLiteral("projectId")).toString(), QStringLiteral("proj-1"));
            QCOMPARE(obj.value(QStringLiteral("versionId")).toString(), QStringLiteral("ver-1"));
            QCOMPARE(obj.value(QStringLiteral("milestoneId")).toString(), QStringLiteral("ms-1"));
            QCOMPARE(obj.value(QStringLiteral("featureId")).toString(), QStringLiteral("feat-1"));
            QCOMPARE(obj.value(QStringLiteral("repoId")).toString(), QStringLiteral("repo-1"));
        }
    }

    KanbanManager reloaded(jsonPath);
    QVERIFY2(reloaded.load(&err), qPrintable(err));
    const KanbanCard *plain = reloaded.findCard(b, unlinkedId);
    QVERIFY(plain != nullptr);
    QVERIFY(plain->projectId.isEmpty() && plain->featureId.isEmpty());
    QCOMPARE(reloaded.findCardsByProject(QStringLiteral("proj-1")).size(), 1);
    QCOMPARE(reloaded.findCardsByFeature(QStringLiteral("feat-1")).first().card.id, linkedId);
}

QTEST_APPLESS_MAIN(TestKanbanManager)
#include "test_kanbanmanager.moc"
