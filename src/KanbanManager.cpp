#include "KanbanManager.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>

namespace {

constexpr int kSchemaVersion = 1;

bool isHexChar(QChar c)
{
    return (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
           || (c >= QLatin1Char('a') && c <= QLatin1Char('f'))
           || (c >= QLatin1Char('A') && c <= QLatin1Char('F'));
}

bool isAllHex(const QString &s)
{
    if (s.isEmpty()) {
        return false;
    }
    for (const QChar c : s) {
        if (!isHexChar(c)) {
            return false;
        }
    }
    return true;
}

bool isPreferredDefaultStackTitle(const QString &title)
{
    const QString lower = title.trimmed().toLower();
    return lower == QLatin1String("to-do")
           || lower == QLatin1String("todo")
           || lower == QLatin1String("pending")
           || lower == QLatin1String("backlog");
}

QStringList deduplicateAndFilterLabels(const KanbanBoard &board, const QStringList &labelIds)
{
    QSet<QString> validIds;
    validIds.reserve(board.labels.size());
    for (const KanbanLabel &label : board.labels) {
        validIds.insert(label.id);
    }

    QStringList result;
    QSet<QString> seen;
    for (const QString &raw : labelIds) {
        const QString id = raw.trimmed();
        if (id.isEmpty() || seen.contains(id) || !validIds.contains(id)) {
            continue;
        }
        seen.insert(id);
        result.append(id);
    }
    return result;
}

QJsonObject labelToJson(const KanbanLabel &label)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), label.id);
    obj.insert(QStringLiteral("title"), label.title);
    obj.insert(QStringLiteral("color"), label.color);
    return obj;
}

KanbanLabel labelFromJson(const QJsonObject &obj)
{
    KanbanLabel label;
    label.id = obj.value(QStringLiteral("id")).toString().trimmed();
    label.title = obj.value(QStringLiteral("title")).toString();
    label.color = KanbanManager::normalizeColor(obj.value(QStringLiteral("color")).toString(),
                                                QStringLiteral("31CC7C"));
    return label;
}

QJsonObject cardToJson(const KanbanCard &card)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), card.id);
    obj.insert(QStringLiteral("title"), card.title);
    obj.insert(QStringLiteral("description"), card.description);
    obj.insert(QStringLiteral("order"), card.order);
    obj.insert(QStringLiteral("dueDate"), card.dueDate);
    obj.insert(QStringLiteral("done"), card.done);
    obj.insert(QStringLiteral("completedAt"), card.completedAt);
    QJsonArray labelsArr;
    for (const QString &id : card.labelIds) {
        labelsArr.append(id);
    }
    obj.insert(QStringLiteral("labelIds"), labelsArr);
    obj.insert(QStringLiteral("createdAt"), card.createdAt);
    if (!card.projectId.trimmed().isEmpty()) {
        obj.insert(QStringLiteral("projectId"), card.projectId.trimmed());
    }
    if (!card.versionId.trimmed().isEmpty()) {
        obj.insert(QStringLiteral("versionId"), card.versionId.trimmed());
    }
    if (!card.milestoneId.trimmed().isEmpty()) {
        obj.insert(QStringLiteral("milestoneId"), card.milestoneId.trimmed());
    }
    if (!card.featureId.trimmed().isEmpty()) {
        obj.insert(QStringLiteral("featureId"), card.featureId.trimmed());
    }
    if (!card.repoId.trimmed().isEmpty()) {
        obj.insert(QStringLiteral("repoId"), card.repoId.trimmed());
    }
    return obj;
}

KanbanCard cardFromJson(const QJsonObject &obj)
{
    KanbanCard card;
    card.id = obj.value(QStringLiteral("id")).toString().trimmed();
    card.title = obj.value(QStringLiteral("title")).toString();
    card.description = obj.value(QStringLiteral("description")).toString();
    card.order = obj.value(QStringLiteral("order")).toInt(999);
    card.dueDate = obj.value(QStringLiteral("dueDate")).toString().trimmed();
    card.done = obj.value(QStringLiteral("done")).toBool(false);
    card.completedAt = obj.value(QStringLiteral("completedAt")).toString().trimmed();
    const QJsonArray labelsArr = obj.value(QStringLiteral("labelIds")).toArray();
    for (const QJsonValue &v : labelsArr) {
        const QString id = v.toString().trimmed();
        if (!id.isEmpty() && !card.labelIds.contains(id)) {
            card.labelIds.append(id);
        }
    }
    card.createdAt = obj.value(QStringLiteral("createdAt")).toString().trimmed();
    card.projectId = obj.value(QStringLiteral("projectId")).toString().trimmed();
    card.versionId = obj.value(QStringLiteral("versionId")).toString().trimmed();
    card.milestoneId = obj.value(QStringLiteral("milestoneId")).toString().trimmed();
    card.featureId = obj.value(QStringLiteral("featureId")).toString().trimmed();
    card.repoId = obj.value(QStringLiteral("repoId")).toString().trimmed();
    return card;
}

QJsonObject stackToJson(const KanbanStack &stack)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), stack.id);
    obj.insert(QStringLiteral("title"), stack.title);
    obj.insert(QStringLiteral("order"), stack.order);
    obj.insert(QStringLiteral("archived"), stack.archived);
    QJsonArray cardsArr;
    for (const KanbanCard &card : stack.cards) {
        cardsArr.append(cardToJson(card));
    }
    obj.insert(QStringLiteral("cards"), cardsArr);
    return obj;
}

KanbanStack stackFromJson(const QJsonObject &obj)
{
    KanbanStack stack;
    stack.id = obj.value(QStringLiteral("id")).toString().trimmed();
    stack.title = obj.value(QStringLiteral("title")).toString();
    stack.order = obj.value(QStringLiteral("order")).toInt(999);
    stack.archived = obj.value(QStringLiteral("archived")).toBool(false);
    const QJsonArray cardsArr = obj.value(QStringLiteral("cards")).toArray();
    for (const QJsonValue &v : cardsArr) {
        if (!v.isObject()) {
            continue;
        }
        KanbanCard card = cardFromJson(v.toObject());
        if (!card.id.isEmpty()) {
            stack.cards.append(card);
        }
    }
    return stack;
}

QJsonObject boardToJson(const KanbanBoard &board)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), board.id);
    obj.insert(QStringLiteral("title"), board.title);
    obj.insert(QStringLiteral("color"), board.color);
    obj.insert(QStringLiteral("archived"), board.archived);
    obj.insert(QStringLiteral("workspacePath"), board.workspacePath);
    obj.insert(QStringLiteral("createdAt"), board.createdAt);
    obj.insert(QStringLiteral("updatedAt"), board.updatedAt);

    QJsonArray labelsArr;
    for (const KanbanLabel &label : board.labels) {
        labelsArr.append(labelToJson(label));
    }
    obj.insert(QStringLiteral("labels"), labelsArr);

    QJsonArray stacksArr;
    for (const KanbanStack &stack : board.stacks) {
        stacksArr.append(stackToJson(stack));
    }
    obj.insert(QStringLiteral("stacks"), stacksArr);
    return obj;
}

KanbanBoard boardFromJson(const QJsonObject &obj)
{
    KanbanBoard board;
    board.id = obj.value(QStringLiteral("id")).toString().trimmed();
    board.title = obj.value(QStringLiteral("title")).toString();
    board.color = KanbanManager::normalizeColor(obj.value(QStringLiteral("color")).toString(),
                                                QStringLiteral("3b82f6"));
    board.archived = obj.value(QStringLiteral("archived")).toBool(false);
    board.workspacePath = KanbanManager::normalizeWorkspacePath(
        obj.value(QStringLiteral("workspacePath")).toString());
    board.createdAt = obj.value(QStringLiteral("createdAt")).toString().trimmed();
    board.updatedAt = obj.value(QStringLiteral("updatedAt")).toString().trimmed();

    const QJsonArray labelsArr = obj.value(QStringLiteral("labels")).toArray();
    for (const QJsonValue &v : labelsArr) {
        if (!v.isObject()) {
            continue;
        }
        KanbanLabel label = labelFromJson(v.toObject());
        if (!label.id.isEmpty()) {
            board.labels.append(label);
        }
    }

    const QJsonArray stacksArr = obj.value(QStringLiteral("stacks")).toArray();
    for (const QJsonValue &v : stacksArr) {
        if (!v.isObject()) {
            continue;
        }
        KanbanStack stack = stackFromJson(v.toObject());
        if (!stack.id.isEmpty()) {
            board.stacks.append(stack);
        }
    }
    return board;
}

} // namespace

KanbanManager::KanbanManager(const QString &storagePath)
    : m_storagePath(storagePath.trimmed().isEmpty() ? defaultStoragePath() : storagePath.trimmed())
{
}

QString KanbanManager::defaultStoragePath(const QString &workspaceRoot)
{
    const QString normalized = normalizeWorkspacePath(workspaceRoot);
    if (!normalized.isEmpty()) {
        return QDir::cleanPath(QDir(normalized).filePath(QStringLiteral(".local/kore-deck/kanban.json")));
    }
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
        .filePath(QStringLiteral("kanban.json"));
}

QString KanbanManager::normalizeColor(const QString &color, const QString &fallback)
{
    QString c = color.trimmed();
    if (c.startsWith(QLatin1Char('#'))) {
        c.remove(0, 1);
    }
    c = c.trimmed();
    if (c.size() == 3 && isAllHex(c)) {
        return QStringLiteral("%1%1%2%2%3%3").arg(c.at(0)).arg(c.at(1)).arg(c.at(2));
    }
    if (c.size() == 6 && isAllHex(c)) {
        return c;
    }
    return fallback;
}

QString KanbanManager::normalizeWorkspacePath(const QString &workspacePath)
{
    const QString trimmed = workspacePath.trimmed();
    if (trimmed.isEmpty()) {
        return QString();
    }
    return QDir::cleanPath(QDir::fromNativeSeparators(trimmed));
}

QString KanbanManager::detectWorkspaceBoardHint(const QString &workspacePath)
{
    const QString normalized = normalizeWorkspacePath(workspacePath);
    if (normalized.isEmpty()) {
        return QString();
    }

    const QString cfgPath = QDir(normalized).filePath(QStringLiteral(".config/.mission-kickoff.sh"));
    QFile file(cfgPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }

    static const QRegularExpression re(
        QStringLiteral(R"re(^\s*(?:export\s+)?MK_TASK_BOARD_NAME\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s#]+)))re"));

    QString lastMatch;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine());
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) {
            continue;
        }
        const QRegularExpressionMatch match = re.match(line);
        if (match.hasMatch()) {
            QString value = match.captured(1);
            if (value.isEmpty() && match.capturedLength(2) > 0) {
                value = match.captured(2);
            } else if (value.isEmpty() && match.capturedLength(3) > 0) {
                value = match.captured(3);
            }
            lastMatch = value.trimmed();
        }
    }
    return lastMatch;
}

QString KanbanManager::storagePath() const
{
    return m_storagePath;
}

bool KanbanManager::load(QString *errorOut)
{
    if (!QFileInfo::exists(m_storagePath)) {
        m_boards.clear();
        return true;
    }

    QFile file(m_storagePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Cannot open %1: %2").arg(m_storagePath, file.errorString());
        }
        return false;
    }

    const QByteArray raw = file.readAll();
    file.close();

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) {
            *errorOut = parseErr.error != QJsonParseError::NoError
                            ? QStringLiteral("Invalid JSON in %1: %2").arg(m_storagePath, parseErr.errorString())
                            : QStringLiteral("Invalid Kanban store root in %1: expected JSON object").arg(m_storagePath);
        }
        return false;
    }

    const QJsonObject root = doc.object();
    const QJsonValue boardsVal = root.value(QStringLiteral("boards"));
    if (!boardsVal.isUndefined() && !boardsVal.isArray()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid Kanban store in %1: 'boards' must be an array").arg(m_storagePath);
        }
        return false;
    }

    QList<KanbanBoard> loaded;
    const QJsonArray boardsArr = boardsVal.toArray();
    loaded.reserve(boardsArr.size());
    for (const QJsonValue &v : boardsArr) {
        if (!v.isObject()) {
            continue;
        }
        KanbanBoard board = boardFromJson(v.toObject());
        if (!board.id.isEmpty()) {
            sortStacksAndCards(board);
            loaded.append(board);
        }
    }

    m_boards = std::move(loaded);
    return true;
}

bool KanbanManager::save(QString *errorOut) const
{
    const QFileInfo fi(m_storagePath);
    const QString dirPath = fi.absolutePath();
    if (!dirPath.isEmpty() && !QDir().mkpath(dirPath)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Cannot create directory: %1").arg(dirPath);
        }
        return false;
    }

    QJsonArray boardsArr;
    for (const KanbanBoard &board : m_boards) {
        boardsArr.append(boardToJson(board));
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kSchemaVersion);
    root.insert(QStringLiteral("boards"), boardsArr);

    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);

    QSaveFile file(m_storagePath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Cannot open %1 for writing: %2").arg(m_storagePath, file.errorString());
        }
        return false;
    }
    if (file.write(payload) != payload.size()) {
        file.cancelWriting();
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to write %1: %2").arg(m_storagePath, file.errorString());
        }
        return false;
    }
    if (!file.commit()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to commit %1: %2").arg(m_storagePath, file.errorString());
        }
        return false;
    }
    return true;
}

QList<KanbanBoard> KanbanManager::boards(bool includeArchived) const
{
    if (includeArchived) {
        return m_boards;
    }
    QList<KanbanBoard> result;
    for (const KanbanBoard &b : m_boards) {
        if (!b.archived) {
            result.append(b);
        }
    }
    return result;
}

QList<KanbanBoard> KanbanManager::boardsForWorkspace(const QString &workspacePath,
                                                     bool includeArchived,
                                                     bool includeGlobal) const
{
    const QString target = normalizeWorkspacePath(workspacePath);
    QList<KanbanBoard> result;
    for (const KanbanBoard &b : m_boards) {
        if (!includeArchived && b.archived) {
            continue;
        }
        if (b.workspacePath.isEmpty()) {
            if (includeGlobal || target.isEmpty()) {
                result.append(b);
            }
            continue;
        }
        if (!target.isEmpty() && workspacePathsEqual(b.workspacePath, target)) {
            result.append(b);
        }
    }
    return result;
}

const KanbanBoard *KanbanManager::findBoard(const QString &idOrTitle) const
{
    const int idx = findBoardIndex(idOrTitle);
    return idx >= 0 ? &m_boards.at(idx) : nullptr;
}

const KanbanStack *KanbanManager::findStack(const QString &boardId, const QString &idOrTitle) const
{
    const KanbanBoard *board = findBoard(boardId);
    if (!board) {
        return nullptr;
    }
    const int idx = findStackIndex(*board, idOrTitle);
    return idx >= 0 ? &board->stacks.at(idx) : nullptr;
}

const KanbanCard *KanbanManager::findCard(const QString &boardId, const QString &cardId) const
{
    const KanbanBoard *board = findBoard(boardId);
    if (!board) {
        return nullptr;
    }
    int stackIdx = -1;
    int cardIdx = -1;
    if (!findCardLocation(*board, cardId, &stackIdx, &cardIdx)) {
        return nullptr;
    }
    return &board->stacks.at(stackIdx).cards.at(cardIdx);
}

const KanbanLabel *KanbanManager::findLabel(const QString &boardId, const QString &idOrTitle) const
{
    const KanbanBoard *board = findBoard(boardId);
    if (!board) {
        return nullptr;
    }
    const int idx = findLabelIndex(*board, idOrTitle);
    return idx >= 0 ? &board->labels.at(idx) : nullptr;
}

QString KanbanManager::findStackIdForCard(const QString &boardId, const QString &cardId) const
{
    const KanbanBoard *board = findBoard(boardId);
    if (!board) {
        return QString();
    }
    int stackIdx = -1;
    int cardIdx = -1;
    if (!findCardLocation(*board, cardId, &stackIdx, &cardIdx)) {
        return QString();
    }
    return board->stacks.at(stackIdx).id;
}

QString KanbanManager::defaultTargetStackId(const QString &boardId) const
{
    const KanbanBoard *board = findBoard(boardId);
    if (!board) {
        return QString();
    }

    QList<const KanbanStack *> activeStacks;
    for (const KanbanStack &stack : board->stacks) {
        if (!stack.archived) {
            activeStacks.append(&stack);
        }
    }
    if (activeStacks.isEmpty()) {
        return QString();
    }

    std::stable_sort(activeStacks.begin(), activeStacks.end(), [](const KanbanStack *a, const KanbanStack *b) {
        return a->order < b->order;
    });

    for (const KanbanStack *stack : activeStacks) {
        if (isPreferredDefaultStackTitle(stack->title)) {
            return stack->id;
        }
    }
    return activeStacks.first()->id;
}

QList<KanbanCardRef> KanbanManager::findCardsByProject(const QString &projectId) const
{
    QList<KanbanCardRef> result;
    const QString key = projectId.trimmed();
    if (key.isEmpty()) {
        return result;
    }
    for (const KanbanBoard &board : m_boards) {
        for (const KanbanStack &stack : board.stacks) {
            for (const KanbanCard &card : stack.cards) {
                if (card.projectId.compare(key, Qt::CaseInsensitive) == 0) {
                    KanbanCardRef ref;
                    ref.boardId = board.id;
                    ref.boardTitle = board.title;
                    ref.stackId = stack.id;
                    ref.stackTitle = stack.title;
                    ref.card = card;
                    result.append(std::move(ref));
                }
            }
        }
    }
    return result;
}

QList<KanbanCardRef> KanbanManager::findCardsByFeature(const QString &featureId) const
{
    QList<KanbanCardRef> result;
    const QString key = featureId.trimmed();
    if (key.isEmpty()) {
        return result;
    }
    for (const KanbanBoard &board : m_boards) {
        for (const KanbanStack &stack : board.stacks) {
            for (const KanbanCard &card : stack.cards) {
                if (card.featureId.compare(key, Qt::CaseInsensitive) == 0) {
                    KanbanCardRef ref;
                    ref.boardId = board.id;
                    ref.boardTitle = board.title;
                    ref.stackId = stack.id;
                    ref.stackTitle = stack.title;
                    ref.card = card;
                    result.append(std::move(ref));
                }
            }
        }
    }
    return result;
}

QString KanbanManager::createBoard(const QString &title,
                                   const QString &color,
                                   const QString &workspacePath,
                                   bool createDefaultStacks)
{
    const QString trimmedTitle = title.trimmed();
    if (trimmedTitle.isEmpty()) {
        return QString();
    }

    const QString now = nowIsoUtc();
    KanbanBoard board;
    board.id = generateId();
    board.title = trimmedTitle;
    board.color = normalizeColor(color, QStringLiteral("3b82f6"));
    board.archived = false;
    board.workspacePath = normalizeWorkspacePath(workspacePath);
    board.createdAt = now;
    board.updatedAt = now;

    if (createDefaultStacks) {
        const QStringList defaultNames = {
            QStringLiteral("To-do"),
            QStringLiteral("Doing"),
            QStringLiteral("Done")
        };
        for (int i = 0; i < defaultNames.size(); ++i) {
            KanbanStack stack;
            stack.id = generateId();
            stack.title = defaultNames.at(i);
            stack.order = i;
            stack.archived = false;
            board.stacks.append(stack);
        }
    }

    m_boards.append(board);
    return board.id;
}

bool KanbanManager::updateBoard(const QString &boardId,
                                const QString &title,
                                const QString &color,
                                const QString &workspacePath)
{
    const int idx = findBoardIndex(boardId);
    if (idx < 0) {
        return false;
    }
    const QString trimmedTitle = title.trimmed();
    if (trimmedTitle.isEmpty()) {
        return false;
    }

    KanbanBoard &board = m_boards[idx];
    board.title = trimmedTitle;
    board.color = normalizeColor(color, board.color);
    board.workspacePath = normalizeWorkspacePath(workspacePath);
    board.updatedAt = nowIsoUtc();
    return true;
}

bool KanbanManager::setBoardArchived(const QString &boardId, bool archived)
{
    const int idx = findBoardIndex(boardId);
    if (idx < 0) {
        return false;
    }
    KanbanBoard &board = m_boards[idx];
    board.archived = archived;
    board.updatedAt = nowIsoUtc();
    return true;
}

bool KanbanManager::deleteBoard(const QString &boardId)
{
    const int idx = findBoardIndex(boardId);
    if (idx < 0) {
        return false;
    }
    m_boards.removeAt(idx);
    return true;
}

QString KanbanManager::createStack(const QString &boardId, const QString &title, int order)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return QString();
    }
    const QString trimmedTitle = title.trimmed();
    if (trimmedTitle.isEmpty()) {
        return QString();
    }

    KanbanBoard &board = m_boards[boardIdx];
    KanbanStack stack;
    stack.id = generateId();
    stack.title = trimmedTitle;
    stack.archived = false;

    const int insertPos = (order < 0 || order > board.stacks.size()) ? board.stacks.size() : order;
    board.stacks.insert(insertPos, stack);
    reindexStacks(board);
    board.updatedAt = nowIsoUtc();
    return stack.id;
}

bool KanbanManager::updateStack(const QString &boardId, const QString &stackId, const QString &title)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return false;
    }
    const QString trimmedTitle = title.trimmed();
    if (trimmedTitle.isEmpty()) {
        return false;
    }

    KanbanBoard &board = m_boards[boardIdx];
    const int stackIdx = findStackIndex(board, stackId);
    if (stackIdx < 0) {
        return false;
    }
    board.stacks[stackIdx].title = trimmedTitle;
    board.updatedAt = nowIsoUtc();
    return true;
}

bool KanbanManager::setStackArchived(const QString &boardId, const QString &stackId, bool archived)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return false;
    }
    KanbanBoard &board = m_boards[boardIdx];
    const int stackIdx = findStackIndex(board, stackId);
    if (stackIdx < 0) {
        return false;
    }
    board.stacks[stackIdx].archived = archived;
    board.updatedAt = nowIsoUtc();
    return true;
}

bool KanbanManager::reorderStack(const QString &boardId, const QString &stackId, int newOrder)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return false;
    }
    KanbanBoard &board = m_boards[boardIdx];
    const int stackIdx = findStackIndex(board, stackId);
    if (stackIdx < 0) {
        return false;
    }

    const int targetPos = std::clamp(newOrder, 0, static_cast<int>(board.stacks.size()) - 1);
    if (stackIdx != targetPos) {
        KanbanStack moved = board.stacks.takeAt(stackIdx);
        board.stacks.insert(targetPos, std::move(moved));
    }
    reindexStacks(board);
    board.updatedAt = nowIsoUtc();
    return true;
}

QString KanbanManager::createCard(const QString &boardId,
                                  const QString &stackIdOrEmpty,
                                  const QString &title,
                                  const QString &description,
                                  const QString &dueDate,
                                  const QStringList &labelIds)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return QString();
    }
    const QString trimmedTitle = title.trimmed();
    if (trimmedTitle.isEmpty()) {
        return QString();
    }

    KanbanBoard &board = m_boards[boardIdx];
    const QString resolvedStackId = stackIdOrEmpty.trimmed().isEmpty()
                                        ? defaultTargetStackId(board.id)
                                        : stackIdOrEmpty.trimmed();
    const int stackIdx = findStackIndex(board, resolvedStackId);
    if (stackIdx < 0) {
        return QString();
    }

    KanbanCard card;
    card.id = generateId();
    card.title = trimmedTitle;
    card.description = description;
    card.dueDate = dueDate.trimmed();
    card.done = false;
    card.labelIds = deduplicateAndFilterLabels(board, labelIds);
    card.createdAt = nowIsoUtc();

    KanbanStack &stack = board.stacks[stackIdx];
    stack.cards.append(card);
    reindexCards(stack);
    board.updatedAt = nowIsoUtc();
    return card.id;
}

bool KanbanManager::updateCard(const QString &boardId,
                               const QString &cardId,
                               const QString &title,
                               const QString &description,
                               const QString &dueDate,
                               const QStringList &labelIds)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return false;
    }
    const QString trimmedTitle = title.trimmed();
    if (trimmedTitle.isEmpty()) {
        return false;
    }

    KanbanBoard &board = m_boards[boardIdx];
    int stackIdx = -1;
    int cardIdx = -1;
    if (!findCardLocation(board, cardId, &stackIdx, &cardIdx)) {
        return false;
    }

    KanbanCard &card = board.stacks[stackIdx].cards[cardIdx];
    card.title = trimmedTitle;
    card.description = description;
    card.dueDate = dueDate.trimmed();
    card.labelIds = deduplicateAndFilterLabels(board, labelIds);
    board.updatedAt = nowIsoUtc();
    return true;
}

bool KanbanManager::setCardDone(const QString &boardId, const QString &cardId, bool done)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return false;
    }
    KanbanBoard &board = m_boards[boardIdx];
    int stackIdx = -1;
    int cardIdx = -1;
    if (!findCardLocation(board, cardId, &stackIdx, &cardIdx)) {
        return false;
    }

    KanbanCard &card = board.stacks[stackIdx].cards[cardIdx];
    card.done = done;
    if (done) {
        if (card.completedAt.isEmpty()) {
            card.completedAt = nowIsoUtc();
        }
    } else {
        card.completedAt.clear();
    }
    board.updatedAt = nowIsoUtc();
    return true;
}

bool KanbanManager::setCardLinks(const QString &boardId,
                                 const QString &cardId,
                                 const QString &projectId,
                                 const QString &versionId,
                                 const QString &milestoneId,
                                 const QString &featureId,
                                 const QString &repoId)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return false;
    }
    KanbanBoard &board = m_boards[boardIdx];
    int stackIdx = -1;
    int cardIdx = -1;
    if (!findCardLocation(board, cardId, &stackIdx, &cardIdx)) {
        return false;
    }

    KanbanCard &card = board.stacks[stackIdx].cards[cardIdx];
    card.projectId = projectId.trimmed();
    card.versionId = versionId.trimmed();
    card.milestoneId = milestoneId.trimmed();
    card.featureId = featureId.trimmed();
    card.repoId = repoId.trimmed();
    board.updatedAt = nowIsoUtc();
    return true;
}

bool KanbanManager::moveCard(const QString &boardId,
                             const QString &cardId,
                             const QString &targetStackId,
                             int targetOrder)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return false;
    }
    KanbanBoard &board = m_boards[boardIdx];
    int srcStackIdx = -1;
    int srcCardIdx = -1;
    if (!findCardLocation(board, cardId, &srcStackIdx, &srcCardIdx)) {
        return false;
    }

    const int dstStackIdx = findStackIndex(board, targetStackId);
    if (dstStackIdx < 0) {
        return false;
    }

    KanbanCard card = board.stacks[srcStackIdx].cards.takeAt(srcCardIdx);
    KanbanStack &dstStack = board.stacks[dstStackIdx];
    const int insertPos = (targetOrder < 0 || targetOrder > dstStack.cards.size())
                              ? static_cast<int>(dstStack.cards.size())
                              : targetOrder;
    dstStack.cards.insert(insertPos, std::move(card));

    reindexCards(board.stacks[srcStackIdx]);
    if (dstStackIdx != srcStackIdx) {
        reindexCards(dstStack);
    }
    board.updatedAt = nowIsoUtc();
    return true;
}

bool KanbanManager::deleteCard(const QString &boardId, const QString &cardId)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return false;
    }
    KanbanBoard &board = m_boards[boardIdx];
    int stackIdx = -1;
    int cardIdx = -1;
    if (!findCardLocation(board, cardId, &stackIdx, &cardIdx)) {
        return false;
    }

    board.stacks[stackIdx].cards.removeAt(cardIdx);
    reindexCards(board.stacks[stackIdx]);
    board.updatedAt = nowIsoUtc();
    return true;
}

QString KanbanManager::createLabel(const QString &boardId,
                                   const QString &title,
                                   const QString &color)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return QString();
    }
    const QString trimmedTitle = title.trimmed();
    if (trimmedTitle.isEmpty()) {
        return QString();
    }

    KanbanBoard &board = m_boards[boardIdx];
    KanbanLabel label;
    label.id = generateId();
    label.title = trimmedTitle;
    label.color = normalizeColor(color, QStringLiteral("31CC7C"));
    board.labels.append(label);
    board.updatedAt = nowIsoUtc();
    return label.id;
}

bool KanbanManager::updateLabel(const QString &boardId,
                                const QString &labelId,
                                const QString &title,
                                const QString &color)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return false;
    }
    const QString trimmedTitle = title.trimmed();
    if (trimmedTitle.isEmpty()) {
        return false;
    }

    KanbanBoard &board = m_boards[boardIdx];
    const int labelIdx = findLabelIndex(board, labelId);
    if (labelIdx < 0) {
        return false;
    }

    KanbanLabel &label = board.labels[labelIdx];
    label.title = trimmedTitle;
    label.color = normalizeColor(color, label.color);
    board.updatedAt = nowIsoUtc();
    return true;
}

bool KanbanManager::deleteLabel(const QString &boardId, const QString &labelId)
{
    const int boardIdx = findBoardIndex(boardId);
    if (boardIdx < 0) {
        return false;
    }
    KanbanBoard &board = m_boards[boardIdx];
    const int labelIdx = findLabelIndex(board, labelId);
    if (labelIdx < 0) {
        return false;
    }

    const QString resolvedLabelId = board.labels.at(labelIdx).id;
    board.labels.removeAt(labelIdx);

    for (KanbanStack &stack : board.stacks) {
        for (KanbanCard &card : stack.cards) {
            card.labelIds.removeAll(resolvedLabelId);
        }
    }
    board.updatedAt = nowIsoUtc();
    return true;
}

int KanbanManager::findBoardIndex(const QString &idOrTitle) const
{
    const QString key = idOrTitle.trimmed();
    if (key.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < m_boards.size(); ++i) {
        if (m_boards.at(i).id.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    for (int i = 0; i < m_boards.size(); ++i) {
        if (m_boards.at(i).title.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

int KanbanManager::findStackIndex(const KanbanBoard &board, const QString &idOrTitle) const
{
    const QString key = idOrTitle.trimmed();
    if (key.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < board.stacks.size(); ++i) {
        if (board.stacks.at(i).id.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    for (int i = 0; i < board.stacks.size(); ++i) {
        if (board.stacks.at(i).title.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

int KanbanManager::findLabelIndex(const KanbanBoard &board, const QString &idOrTitle) const
{
    const QString key = idOrTitle.trimmed();
    if (key.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < board.labels.size(); ++i) {
        if (board.labels.at(i).id.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    for (int i = 0; i < board.labels.size(); ++i) {
        if (board.labels.at(i).title.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

bool KanbanManager::findCardLocation(const KanbanBoard &board,
                                     const QString &cardId,
                                     int *stackIndexOut,
                                     int *cardIndexOut) const
{
    const QString key = cardId.trimmed();
    if (key.isEmpty()) {
        return false;
    }
    for (int s = 0; s < board.stacks.size(); ++s) {
        const auto &cards = board.stacks.at(s).cards;
        for (int c = 0; c < cards.size(); ++c) {
            if (cards.at(c).id.compare(key, Qt::CaseInsensitive) == 0) {
                if (stackIndexOut) {
                    *stackIndexOut = s;
                }
                if (cardIndexOut) {
                    *cardIndexOut = c;
                }
                return true;
            }
        }
    }
    return false;
}

void KanbanManager::sortStacksAndCards(KanbanBoard &board)
{
    std::stable_sort(board.stacks.begin(), board.stacks.end(), [](const KanbanStack &a, const KanbanStack &b) {
        return a.order < b.order;
    });
    for (KanbanStack &stack : board.stacks) {
        std::stable_sort(stack.cards.begin(), stack.cards.end(), [](const KanbanCard &a, const KanbanCard &b) {
            return a.order < b.order;
        });
    }
}

void KanbanManager::reindexStacks(KanbanBoard &board)
{
    for (int i = 0; i < board.stacks.size(); ++i) {
        board.stacks[i].order = i;
    }
}

void KanbanManager::reindexCards(KanbanStack &stack)
{
    for (int i = 0; i < stack.cards.size(); ++i) {
        stack.cards[i].order = i;
    }
}

QString KanbanManager::generateId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString KanbanManager::nowIsoUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

bool KanbanManager::workspacePathsEqual(const QString &a, const QString &b)
{
#ifdef Q_OS_WIN
    return a.compare(b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}
