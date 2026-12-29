#pragma once

#include <QList>
#include <QString>
#include <QStringList>

struct KanbanLabel
{
    QString id;
    QString title;
    QString color = QStringLiteral("31CC7C"); // hex without '#', normalized
};

struct KanbanCard
{
    QString id;
    QString title;
    QString description;
    int order = 999;
    QString dueDate;      // ISO-8601 YYYY-MM-DD (empty = unset)
    bool done = false;    // independent of stack
    QString completedAt;  // ISO-8601 UTC (empty when not done)
    QStringList labelIds;
    QString createdAt;    // ISO-8601 UTC
    // Optional cross-links to offline projects.json (serialized only when non-empty)
    QString projectId;
    QString versionId;
    QString milestoneId;
    QString featureId;
    QString repoId;
};

struct KanbanCardRef
{
    QString boardId;
    QString boardTitle;
    QString stackId;
    QString stackTitle;
    KanbanCard card;
};

struct KanbanStack
{
    QString id;
    QString title;
    int order = 999;
    bool archived = false;
    QList<KanbanCard> cards;
};

struct KanbanBoard
{
    QString id;
    QString title;
    QString color = QStringLiteral("3b82f6"); // hex without '#', normalized
    bool archived = false;
    QString workspacePath; // normalized via QDir::cleanPath (empty = Global / Unassigned)
    QList<KanbanLabel> labels;
    QList<KanbanStack> stacks;
    QString createdAt;     // ISO-8601 UTC
    QString updatedAt;     // ISO-8601 UTC
};

// Local JSON-backed Kanban board store with atomic QSaveFile persistence.
class KanbanManager
{
public:
    explicit KanbanManager(const QString &storagePath = QString());

    static QString defaultStoragePath(const QString &workspaceRoot = QString());
    static QString normalizeColor(const QString &color, const QString &fallback = QStringLiteral("3b82f6"));
    static QString normalizeWorkspacePath(const QString &workspacePath);

    // Read-only parse of MK_TASK_BOARD_NAME from <workspacePath>/.config/.mission-kickoff.sh.
    // Never executes shell code. Returns empty string if absent or unreadable.
    static QString detectWorkspaceBoardHint(const QString &workspacePath);

    QString storagePath() const;
    bool load(QString *errorOut = nullptr);
    bool save(QString *errorOut = nullptr) const;

    // Non-destructive queries (case-insensitive id-or-title lookup where applicable)
    QList<KanbanBoard> boards(bool includeArchived = false) const;
    QList<KanbanBoard> boardsForWorkspace(const QString &workspacePath,
                                          bool includeArchived = false,
                                          bool includeGlobal = false) const;
    const KanbanBoard *findBoard(const QString &idOrTitle) const;
    const KanbanStack *findStack(const QString &boardId, const QString &idOrTitle) const;
    const KanbanCard *findCard(const QString &boardId, const QString &cardId) const;
    const KanbanLabel *findLabel(const QString &boardId, const QString &idOrTitle) const;
    QString findStackIdForCard(const QString &boardId, const QString &cardId) const;
    QString defaultTargetStackId(const QString &boardId) const;
    QList<KanbanCardRef> findCardsByProject(const QString &projectId) const;
    QList<KanbanCardRef> findCardsByFeature(const QString &featureId) const;

    // Board mutations
    QString createBoard(const QString &title,
                        const QString &color = QString(),
                        const QString &workspacePath = QString(),
                        bool createDefaultStacks = true);
    bool updateBoard(const QString &boardId,
                     const QString &title,
                     const QString &color,
                     const QString &workspacePath);
    bool setBoardArchived(const QString &boardId, bool archived);
    bool deleteBoard(const QString &boardId);

    // Stack mutations
    QString createStack(const QString &boardId, const QString &title, int order = -1);
    bool updateStack(const QString &boardId, const QString &stackId, const QString &title);
    bool setStackArchived(const QString &boardId, const QString &stackId, bool archived);
    bool reorderStack(const QString &boardId, const QString &stackId, int newOrder);

    // Card mutations
    QString createCard(const QString &boardId,
                       const QString &stackIdOrEmpty,
                       const QString &title,
                       const QString &description = QString(),
                       const QString &dueDate = QString(),
                       const QStringList &labelIds = {});
    bool updateCard(const QString &boardId,
                    const QString &cardId,
                    const QString &title,
                    const QString &description,
                    const QString &dueDate,
                    const QStringList &labelIds);
    bool setCardDone(const QString &boardId, const QString &cardId, bool done);
    bool setCardLinks(const QString &boardId,
                      const QString &cardId,
                      const QString &projectId,
                      const QString &versionId,
                      const QString &milestoneId,
                      const QString &featureId,
                      const QString &repoId);
    bool moveCard(const QString &boardId,
                  const QString &cardId,
                  const QString &targetStackId,
                  int targetOrder = -1);
    bool deleteCard(const QString &boardId, const QString &cardId);

    // Label mutations
    QString createLabel(const QString &boardId,
                        const QString &title,
                        const QString &color = QString());
    bool updateLabel(const QString &boardId,
                     const QString &labelId,
                     const QString &title,
                     const QString &color);
    bool deleteLabel(const QString &boardId, const QString &labelId);

private:
    int findBoardIndex(const QString &idOrTitle) const;
    int findStackIndex(const KanbanBoard &board, const QString &idOrTitle) const;
    int findLabelIndex(const KanbanBoard &board, const QString &idOrTitle) const;
    bool findCardLocation(const KanbanBoard &board,
                          const QString &cardId,
                          int *stackIndexOut,
                          int *cardIndexOut) const;

    static void sortStacksAndCards(KanbanBoard &board);
    static void reindexStacks(KanbanBoard &board);
    static void reindexCards(KanbanStack &stack);
    static QString generateId();
    static QString nowIsoUtc();
    static bool workspacePathsEqual(const QString &a, const QString &b);

    QString m_storagePath;
    QList<KanbanBoard> m_boards;
};
