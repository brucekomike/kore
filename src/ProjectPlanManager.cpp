#include "ProjectPlanManager.h"

#include "KanbanManager.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>

namespace {

constexpr int kSchemaVersion = 1;

QJsonArray stringListToJson(const QStringList &list)
{
    QJsonArray arr;
    for (const QString &item : list) {
        arr.append(item);
    }
    return arr;
}

QStringList stringListFromJson(const QJsonValue &val)
{
    QStringList result;
    const QJsonArray arr = val.toArray();
    for (const QJsonValue &v : arr) {
        const QString s = v.toString().trimmed();
        if (!s.isEmpty() && !result.contains(s)) {
            result.append(s);
        }
    }
    return result;
}

QJsonObject stringMapToJson(const QMap<QString, QString> &map)
{
    QJsonObject obj;
    for (auto it = map.cbegin(); it != map.cend(); ++it) {
        const QString key = it.key().trimmed();
        if (!key.isEmpty()) {
            obj.insert(key, it.value().trimmed());
        }
    }
    return obj;
}

QMap<QString, QString> stringMapFromJson(const QJsonValue &val)
{
    QMap<QString, QString> result;
    if (!val.isObject()) {
        return result;
    }
    const QJsonObject obj = val.toObject();
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        const QString key = it.key().trimmed();
        if (!key.isEmpty()) {
            result.insert(key, it.value().toString().trimmed());
        }
    }
    return result;
}

QString normalizePathField(const QString &path)
{
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty()) {
        return QString();
    }
    return QDir::cleanPath(QDir::fromNativeSeparators(trimmed));
}

QJsonObject repoToJson(const ProjectRepo &r)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), r.id);
    obj.insert(QStringLiteral("name"), r.name);
    obj.insert(QStringLiteral("path"), r.path);
    obj.insert(QStringLiteral("role"), r.role);
    obj.insert(QStringLiteral("defaultBranch"), r.defaultBranch);
    obj.insert(QStringLiteral("notes"), r.notes);
    return obj;
}

ProjectRepo repoFromJson(const QJsonObject &obj)
{
    ProjectRepo r;
    r.id = obj.value(QStringLiteral("id")).toString().trimmed();
    r.name = obj.value(QStringLiteral("name")).toString();
    r.path = normalizePathField(obj.value(QStringLiteral("path")).toString());
    r.role = obj.value(QStringLiteral("role")).toString();
    r.defaultBranch = obj.value(QStringLiteral("defaultBranch")).toString().trimmed();
    if (r.defaultBranch.isEmpty()) {
        r.defaultBranch = QStringLiteral("main");
    }
    r.notes = obj.value(QStringLiteral("notes")).toString();
    return r;
}

QJsonObject specToJson(const ProjectSpec &s)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), s.id);
    obj.insert(QStringLiteral("title"), s.title);
    obj.insert(QStringLiteral("status"), s.status);
    obj.insert(QStringLiteral("filePath"), s.filePath);
    obj.insert(QStringLiteral("summary"), s.summary);
    obj.insert(QStringLiteral("content"), s.content);
    obj.insert(QStringLiteral("versionId"), s.versionId);
    obj.insert(QStringLiteral("repoIds"), stringListToJson(s.repoIds));
    obj.insert(QStringLiteral("createdAt"), s.createdAt);
    obj.insert(QStringLiteral("updatedAt"), s.updatedAt);
    return obj;
}

ProjectSpec specFromJson(const QJsonObject &obj)
{
    ProjectSpec s;
    s.id = obj.value(QStringLiteral("id")).toString().trimmed();
    s.title = obj.value(QStringLiteral("title")).toString();
    s.status = ProjectPlanManager::normalizeStatus(obj.value(QStringLiteral("status")).toString(),
                                                   ProjectPlanManager::specStatuses(),
                                                   QStringLiteral("draft"));
    s.filePath = normalizePathField(obj.value(QStringLiteral("filePath")).toString());
    s.summary = obj.value(QStringLiteral("summary")).toString();
    s.content = obj.value(QStringLiteral("content")).toString();
    s.versionId = obj.value(QStringLiteral("versionId")).toString().trimmed();
    s.repoIds = stringListFromJson(obj.value(QStringLiteral("repoIds")));
    s.createdAt = obj.value(QStringLiteral("createdAt")).toString().trimmed();
    s.updatedAt = obj.value(QStringLiteral("updatedAt")).toString().trimmed();
    return s;
}

QJsonObject versionToJson(const ProjectVersion &v)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), v.id);
    obj.insert(QStringLiteral("name"), v.name);
    obj.insert(QStringLiteral("status"), v.status);
    obj.insert(QStringLiteral("startDate"), v.startDate);
    obj.insert(QStringLiteral("releaseDate"), v.releaseDate);
    obj.insert(QStringLiteral("summary"), v.summary);
    obj.insert(QStringLiteral("repoRefs"), stringMapToJson(v.repoRefs));
    obj.insert(QStringLiteral("order"), v.order);
    obj.insert(QStringLiteral("createdAt"), v.createdAt);
    obj.insert(QStringLiteral("updatedAt"), v.updatedAt);
    return obj;
}

ProjectVersion versionFromJson(const QJsonObject &obj)
{
    ProjectVersion v;
    v.id = obj.value(QStringLiteral("id")).toString().trimmed();
    v.name = obj.value(QStringLiteral("name")).toString();
    v.status = ProjectPlanManager::normalizeStatus(obj.value(QStringLiteral("status")).toString(),
                                                   ProjectPlanManager::versionStatuses(),
                                                   QStringLiteral("planned"));
    v.startDate = obj.value(QStringLiteral("startDate")).toString().trimmed();
    v.releaseDate = obj.value(QStringLiteral("releaseDate")).toString().trimmed();
    v.summary = obj.value(QStringLiteral("summary")).toString();
    v.repoRefs = stringMapFromJson(obj.value(QStringLiteral("repoRefs")));
    v.order = obj.value(QStringLiteral("order")).toInt(0);
    v.createdAt = obj.value(QStringLiteral("createdAt")).toString().trimmed();
    v.updatedAt = obj.value(QStringLiteral("updatedAt")).toString().trimmed();
    return v;
}

QJsonObject milestoneToJson(const ProjectMilestone &m)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), m.id);
    obj.insert(QStringLiteral("title"), m.title);
    obj.insert(QStringLiteral("description"), m.description);
    obj.insert(QStringLiteral("versionId"), m.versionId);
    obj.insert(QStringLiteral("status"), m.status);
    obj.insert(QStringLiteral("startDate"), m.startDate);
    obj.insert(QStringLiteral("dueDate"), m.dueDate);
    obj.insert(QStringLiteral("order"), m.order);
    obj.insert(QStringLiteral("createdAt"), m.createdAt);
    obj.insert(QStringLiteral("updatedAt"), m.updatedAt);
    return obj;
}

ProjectMilestone milestoneFromJson(const QJsonObject &obj)
{
    ProjectMilestone m;
    m.id = obj.value(QStringLiteral("id")).toString().trimmed();
    m.title = obj.value(QStringLiteral("title")).toString();
    m.description = obj.value(QStringLiteral("description")).toString();
    m.versionId = obj.value(QStringLiteral("versionId")).toString().trimmed();
    m.status = ProjectPlanManager::normalizeStatus(obj.value(QStringLiteral("status")).toString(),
                                                   ProjectPlanManager::milestoneStatuses(),
                                                   QStringLiteral("planned"));
    m.startDate = obj.value(QStringLiteral("startDate")).toString().trimmed();
    m.dueDate = obj.value(QStringLiteral("dueDate")).toString().trimmed();
    m.order = obj.value(QStringLiteral("order")).toInt(0);
    m.createdAt = obj.value(QStringLiteral("createdAt")).toString().trimmed();
    m.updatedAt = obj.value(QStringLiteral("updatedAt")).toString().trimmed();
    return m;
}

QJsonObject featureToJson(const ProjectFeature &f)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), f.id);
    obj.insert(QStringLiteral("title"), f.title);
    obj.insert(QStringLiteral("description"), f.description);
    obj.insert(QStringLiteral("status"), f.status);
    obj.insert(QStringLiteral("priority"), f.priority);
    obj.insert(QStringLiteral("versionId"), f.versionId);
    obj.insert(QStringLiteral("milestoneId"), f.milestoneId);
    obj.insert(QStringLiteral("specId"), f.specId);
    obj.insert(QStringLiteral("repoIds"), stringListToJson(f.repoIds));
    obj.insert(QStringLiteral("boardId"), f.boardId);
    obj.insert(QStringLiteral("cardIds"), stringListToJson(f.cardIds));
    obj.insert(QStringLiteral("startDate"), f.startDate);
    obj.insert(QStringLiteral("dueDate"), f.dueDate);
    obj.insert(QStringLiteral("order"), f.order);
    obj.insert(QStringLiteral("createdAt"), f.createdAt);
    obj.insert(QStringLiteral("updatedAt"), f.updatedAt);
    return obj;
}

ProjectFeature featureFromJson(const QJsonObject &obj)
{
    ProjectFeature f;
    f.id = obj.value(QStringLiteral("id")).toString().trimmed();
    f.title = obj.value(QStringLiteral("title")).toString();
    f.description = obj.value(QStringLiteral("description")).toString();
    f.status = ProjectPlanManager::normalizeStatus(obj.value(QStringLiteral("status")).toString(),
                                                   ProjectPlanManager::featureStatuses(),
                                                   QStringLiteral("planned"));
    f.priority = ProjectPlanManager::normalizeStatus(obj.value(QStringLiteral("priority")).toString(),
                                                     ProjectPlanManager::featurePriorities(),
                                                     QStringLiteral("medium"));
    f.versionId = obj.value(QStringLiteral("versionId")).toString().trimmed();
    f.milestoneId = obj.value(QStringLiteral("milestoneId")).toString().trimmed();
    f.specId = obj.value(QStringLiteral("specId")).toString().trimmed();
    f.repoIds = stringListFromJson(obj.value(QStringLiteral("repoIds")));
    f.boardId = obj.value(QStringLiteral("boardId")).toString().trimmed();
    f.cardIds = stringListFromJson(obj.value(QStringLiteral("cardIds")));
    f.startDate = obj.value(QStringLiteral("startDate")).toString().trimmed();
    f.dueDate = obj.value(QStringLiteral("dueDate")).toString().trimmed();
    f.order = obj.value(QStringLiteral("order")).toInt(0);
    f.createdAt = obj.value(QStringLiteral("createdAt")).toString().trimmed();
    f.updatedAt = obj.value(QStringLiteral("updatedAt")).toString().trimmed();
    return f;
}

QJsonObject projectToJson(const OfflineProject &p)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("id"), p.id);
    obj.insert(QStringLiteral("slug"), p.slug);
    obj.insert(QStringLiteral("name"), p.name);
    obj.insert(QStringLiteral("description"), p.description);
    obj.insert(QStringLiteral("status"), p.status);
    obj.insert(QStringLiteral("color"), p.color);
    obj.insert(QStringLiteral("archived"), p.archived);
    obj.insert(QStringLiteral("workspacePath"), p.workspacePath);
    obj.insert(QStringLiteral("defaultBoardId"), p.defaultBoardId);
    obj.insert(QStringLiteral("boardIds"), stringListToJson(p.boardIds));

    QJsonArray reposArr;
    for (const ProjectRepo &r : p.repos) {
        reposArr.append(repoToJson(r));
    }
    obj.insert(QStringLiteral("repos"), reposArr);

    QJsonArray specsArr;
    for (const ProjectSpec &s : p.specs) {
        specsArr.append(specToJson(s));
    }
    obj.insert(QStringLiteral("specs"), specsArr);

    QJsonArray versionsArr;
    for (const ProjectVersion &v : p.versions) {
        versionsArr.append(versionToJson(v));
    }
    obj.insert(QStringLiteral("versions"), versionsArr);

    QJsonArray milestonesArr;
    for (const ProjectMilestone &m : p.milestones) {
        milestonesArr.append(milestoneToJson(m));
    }
    obj.insert(QStringLiteral("milestones"), milestonesArr);

    QJsonArray featuresArr;
    for (const ProjectFeature &f : p.features) {
        featuresArr.append(featureToJson(f));
    }
    obj.insert(QStringLiteral("features"), featuresArr);

    obj.insert(QStringLiteral("createdAt"), p.createdAt);
    obj.insert(QStringLiteral("updatedAt"), p.updatedAt);
    return obj;
}

OfflineProject projectFromJson(const QJsonObject &obj)
{
    OfflineProject p;
    p.id = obj.value(QStringLiteral("id")).toString().trimmed();
    p.name = obj.value(QStringLiteral("name")).toString();
    const QString rawSlug = obj.value(QStringLiteral("slug")).toString().trimmed();
    p.slug = rawSlug.isEmpty() ? ProjectPlanManager::slugify(p.name, QStringLiteral("project")) : rawSlug;
    p.description = obj.value(QStringLiteral("description")).toString();
    p.status = ProjectPlanManager::normalizeStatus(obj.value(QStringLiteral("status")).toString(),
                                                   ProjectPlanManager::projectStatuses(),
                                                   QStringLiteral("active"));
    p.color = KanbanManager::normalizeColor(obj.value(QStringLiteral("color")).toString(),
                                            QStringLiteral("3b82f6"));
    p.archived = obj.value(QStringLiteral("archived")).toBool(false);
    p.workspacePath = KanbanManager::normalizeWorkspacePath(
        obj.value(QStringLiteral("workspacePath")).toString());
    p.defaultBoardId = obj.value(QStringLiteral("defaultBoardId")).toString().trimmed();
    p.boardIds = stringListFromJson(obj.value(QStringLiteral("boardIds")));
    if (!p.defaultBoardId.isEmpty() && !p.boardIds.contains(p.defaultBoardId)) {
        p.boardIds.append(p.defaultBoardId);
    }

    for (const QJsonValue &v : obj.value(QStringLiteral("repos")).toArray()) {
        if (v.isObject()) {
            ProjectRepo r = repoFromJson(v.toObject());
            if (!r.id.isEmpty()) {
                p.repos.append(r);
            }
        }
    }
    for (const QJsonValue &v : obj.value(QStringLiteral("specs")).toArray()) {
        if (v.isObject()) {
            ProjectSpec s = specFromJson(v.toObject());
            if (!s.id.isEmpty()) {
                p.specs.append(s);
            }
        }
    }
    for (const QJsonValue &v : obj.value(QStringLiteral("versions")).toArray()) {
        if (v.isObject()) {
            ProjectVersion ver = versionFromJson(v.toObject());
            if (!ver.id.isEmpty()) {
                p.versions.append(ver);
            }
        }
    }
    for (const QJsonValue &v : obj.value(QStringLiteral("milestones")).toArray()) {
        if (v.isObject()) {
            ProjectMilestone m = milestoneFromJson(v.toObject());
            if (!m.id.isEmpty()) {
                p.milestones.append(m);
            }
        }
    }
    for (const QJsonValue &v : obj.value(QStringLiteral("features")).toArray()) {
        if (v.isObject()) {
            ProjectFeature f = featureFromJson(v.toObject());
            if (!f.id.isEmpty()) {
                p.features.append(f);
            }
        }
    }

    std::stable_sort(p.versions.begin(), p.versions.end(), [](const ProjectVersion &a, const ProjectVersion &b) {
        return a.order < b.order;
    });
    std::stable_sort(p.milestones.begin(), p.milestones.end(), [](const ProjectMilestone &a, const ProjectMilestone &b) {
        return a.order < b.order;
    });
    std::stable_sort(p.features.begin(), p.features.end(), [](const ProjectFeature &a, const ProjectFeature &b) {
        return a.order < b.order;
    });

    p.createdAt = obj.value(QStringLiteral("createdAt")).toString().trimmed();
    p.updatedAt = obj.value(QStringLiteral("updatedAt")).toString().trimmed();
    return p;
}

int kindSortRank(const QString &kind)
{
    if (kind == QLatin1String("version")) {
        return 0;
    }
    if (kind == QLatin1String("milestone")) {
        return 1;
    }
    if (kind == QLatin1String("feature")) {
        return 2;
    }
    return 3;
}

QDate parseIsoDate(const QString &s)
{
    const QString trimmed = s.trimmed();
    if (trimmed.isEmpty()) {
        return QDate();
    }
    return QDate::fromString(trimmed, Qt::ISODate);
}

QString effectiveWorkspaceRoot(const QString &explicitRoot,
                               const QString &projectWorkspace,
                               const QString &storagePath)
{
    if (!explicitRoot.trimmed().isEmpty()) {
        return KanbanManager::normalizeWorkspacePath(explicitRoot);
    }
    if (!projectWorkspace.trimmed().isEmpty()) {
        return KanbanManager::normalizeWorkspacePath(projectWorkspace);
    }
    const QFileInfo fi(storagePath);
    QDir dir = fi.dir();
    if (dir.dirName().compare(QStringLiteral("kore-deck"), Qt::CaseInsensitive) == 0
        && dir.cdUp()
        && dir.dirName().compare(QStringLiteral(".local"), Qt::CaseInsensitive) == 0
        && dir.cdUp()) {
        return QDir::cleanPath(dir.absolutePath());
    }
    return QDir::cleanPath(fi.absolutePath());
}

} // namespace

ProjectPlanManager::ProjectPlanManager(const QString &storagePath)
    : m_storagePath(storagePath.trimmed().isEmpty() ? defaultStoragePath() : QDir::cleanPath(storagePath.trimmed()))
{
}

QString ProjectPlanManager::defaultStoragePath(const QString &workspaceRoot)
{
    const QString normalized = KanbanManager::normalizeWorkspacePath(workspaceRoot);
    if (!normalized.isEmpty()) {
        return QDir::cleanPath(QDir(normalized).filePath(QStringLiteral(".local/kore-deck/projects.json")));
    }
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
        .filePath(QStringLiteral("projects.json"));
}

QString ProjectPlanManager::storagePathFromKanbanPath(const QString &kanbanPath)
{
    const QString trimmed = kanbanPath.trimmed();
    if (trimmed.isEmpty()) {
        return defaultStoragePath();
    }
    const QString cleaned = QDir::cleanPath(trimmed);
    const QFileInfo fi(cleaned);
    const bool isWindowsDrivePath = cleaned.size() >= 3
        && cleaned[0].isLetter()
        && cleaned[1] == QLatin1Char(':')
        && cleaned[2] == QLatin1Char('/');
    const QString dirPath = isWindowsDrivePath ? fi.path() : fi.absolutePath();
    return QDir::cleanPath(QDir(dirPath).filePath(QStringLiteral("projects.json")));
}

QString ProjectPlanManager::slugify(const QString &text, const QString &fallback)
{
    QString out;
    bool lastDash = false;
    for (const QChar c : text.trimmed().toLower()) {
        const ushort code = c.unicode();
        if ((code >= 'a' && code <= 'z') || (code >= '0' && code <= '9')) {
            out.append(c);
            lastDash = false;
        } else if (!out.isEmpty() && !lastDash) {
            out.append(QLatin1Char('-'));
            lastDash = true;
        }
    }
    while (out.endsWith(QLatin1Char('-'))) {
        out.chop(1);
    }
    return out.isEmpty() ? fallback : out;
}

QString ProjectPlanManager::normalizeStatus(const QString &raw,
                                            const QStringList &allowed,
                                            const QString &fallback)
{
    const QString key = raw.trimmed().toLower();
    if (allowed.contains(key)) {
        return key;
    }
    return fallback;
}

QString ProjectPlanManager::createLocalSpecFilePath(const QString &projectSlug, const QString &specTitle)
{
    const QString pSlug = slugify(projectSlug, QStringLiteral("project"));
    const QString sSlug = slugify(specTitle, QStringLiteral("spec"));
    return QStringLiteral(".local/kore-deck/specs/%1/%2.md").arg(pSlug, sSlug);
}

QString ProjectPlanManager::resolveSpecDiskPath(const QString &filePath, const QString &workspaceRoot)
{
    const QString normalized = normalizePathField(filePath);
    if (normalized.isEmpty()) {
        return QString();
    }
    const QFileInfo fi(normalized);
    if (fi.isAbsolute()) {
        return QDir::cleanPath(fi.absoluteFilePath());
    }
    const QString ws = KanbanManager::normalizeWorkspacePath(workspaceRoot);
    if (ws.isEmpty()) {
        return normalized;
    }
    return QDir::cleanPath(QDir(ws).filePath(normalized));
}

QStringList ProjectPlanManager::projectStatuses()
{
    return {
        QStringLiteral("planning"),
        QStringLiteral("active"),
        QStringLiteral("on_hold"),
        QStringLiteral("completed"),
        QStringLiteral("archived"),
    };
}

QStringList ProjectPlanManager::specStatuses()
{
    return {
        QStringLiteral("draft"),
        QStringLiteral("active"),
        QStringLiteral("approved"),
        QStringLiteral("deprecated"),
    };
}

QStringList ProjectPlanManager::versionStatuses()
{
    return {
        QStringLiteral("planned"),
        QStringLiteral("in_progress"),
        QStringLiteral("released"),
        QStringLiteral("archived"),
    };
}

QStringList ProjectPlanManager::milestoneStatuses()
{
    return {
        QStringLiteral("planned"),
        QStringLiteral("active"),
        QStringLiteral("completed"),
        QStringLiteral("blocked"),
    };
}

QStringList ProjectPlanManager::featureStatuses()
{
    return {
        QStringLiteral("proposed"),
        QStringLiteral("planned"),
        QStringLiteral("in_progress"),
        QStringLiteral("done"),
        QStringLiteral("blocked"),
        QStringLiteral("cut"),
    };
}

QStringList ProjectPlanManager::featurePriorities()
{
    return {
        QStringLiteral("low"),
        QStringLiteral("medium"),
        QStringLiteral("high"),
        QStringLiteral("critical"),
    };
}

QString ProjectPlanManager::storagePath() const
{
    return m_storagePath;
}

bool ProjectPlanManager::load(QString *errorOut)
{
    if (!QFileInfo::exists(m_storagePath)) {
        m_projects.clear();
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
                            : QStringLiteral("Invalid project store root in %1: expected JSON object").arg(m_storagePath);
        }
        return false;
    }

    const QJsonObject root = doc.object();
    const QJsonValue projectsVal = root.value(QStringLiteral("projects"));
    if (!projectsVal.isUndefined() && !projectsVal.isArray()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Invalid project store in %1: 'projects' must be an array").arg(m_storagePath);
        }
        return false;
    }

    QList<OfflineProject> loaded;
    const QJsonArray arr = projectsVal.toArray();
    loaded.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        if (!v.isObject()) {
            continue;
        }
        OfflineProject p = projectFromJson(v.toObject());
        if (!p.id.isEmpty()) {
            loaded.append(std::move(p));
        }
    }

    m_projects = std::move(loaded);
    return true;
}

bool ProjectPlanManager::save(QString *errorOut) const
{
    const QFileInfo fi(m_storagePath);
    const QString dirPath = fi.absolutePath();
    if (!dirPath.isEmpty() && !QDir().mkpath(dirPath)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Cannot create directory: %1").arg(dirPath);
        }
        return false;
    }

    QJsonArray projectsArr;
    for (const OfflineProject &p : m_projects) {
        projectsArr.append(projectToJson(p));
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), kSchemaVersion);
    root.insert(QStringLiteral("projects"), projectsArr);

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

QList<OfflineProject> ProjectPlanManager::projects(bool includeArchived) const
{
    if (includeArchived) {
        return m_projects;
    }
    QList<OfflineProject> result;
    for (const OfflineProject &p : m_projects) {
        if (!p.archived && p.status != QLatin1String("archived")) {
            result.append(p);
        }
    }
    return result;
}

QList<OfflineProject> ProjectPlanManager::projectsForWorkspace(const QString &workspacePath,
                                                               bool includeArchived) const
{
    const QString target = KanbanManager::normalizeWorkspacePath(workspacePath);
    QList<OfflineProject> result;
    for (const OfflineProject &p : m_projects) {
        if (!includeArchived && (p.archived || p.status == QLatin1String("archived"))) {
            continue;
        }
        if (target.isEmpty() || p.workspacePath.isEmpty() || workspacePathsEqual(p.workspacePath, target)) {
            result.append(p);
        }
    }
    return result;
}

const OfflineProject *ProjectPlanManager::findProject(const QString &idOrSlugOrName) const
{
    const int idx = findProjectIndex(idOrSlugOrName);
    return idx >= 0 ? &m_projects.at(idx) : nullptr;
}

const ProjectRepo *ProjectPlanManager::findRepo(const QString &projectId, const QString &idOrNameOrPath) const
{
    const OfflineProject *p = findProject(projectId);
    if (!p) {
        return nullptr;
    }
    const int idx = findRepoIndex(*p, idOrNameOrPath);
    return idx >= 0 ? &p->repos.at(idx) : nullptr;
}

const ProjectSpec *ProjectPlanManager::findSpec(const QString &projectId, const QString &idOrTitle) const
{
    const OfflineProject *p = findProject(projectId);
    if (!p) {
        return nullptr;
    }
    const int idx = findSpecIndex(*p, idOrTitle);
    return idx >= 0 ? &p->specs.at(idx) : nullptr;
}

const ProjectVersion *ProjectPlanManager::findVersion(const QString &projectId, const QString &idOrName) const
{
    const OfflineProject *p = findProject(projectId);
    if (!p) {
        return nullptr;
    }
    const int idx = findVersionIndex(*p, idOrName);
    return idx >= 0 ? &p->versions.at(idx) : nullptr;
}

const ProjectMilestone *ProjectPlanManager::findMilestone(const QString &projectId, const QString &idOrTitle) const
{
    const OfflineProject *p = findProject(projectId);
    if (!p) {
        return nullptr;
    }
    const int idx = findMilestoneIndex(*p, idOrTitle);
    return idx >= 0 ? &p->milestones.at(idx) : nullptr;
}

const ProjectFeature *ProjectPlanManager::findFeature(const QString &projectId, const QString &idOrTitle) const
{
    const OfflineProject *p = findProject(projectId);
    if (!p) {
        return nullptr;
    }
    const int idx = findFeatureIndex(*p, idOrTitle);
    return idx >= 0 ? &p->features.at(idx) : nullptr;
}

QString ProjectPlanManager::createProject(const QString &name,
                                          const QString &description,
                                          const QString &status,
                                          const QString &color,
                                          const QString &workspacePath,
                                          const QString &slugOverride)
{
    const QString trimmedName = name.trimmed();
    if (trimmedName.isEmpty()) {
        return QString();
    }

    const QString now = nowIsoUtc();
    OfflineProject p;
    p.id = generateId();
    p.name = trimmedName;
    p.slug = slugOverride.trimmed().isEmpty()
                 ? slugify(trimmedName, QStringLiteral("project"))
                 : slugify(slugOverride, QStringLiteral("project"));
    p.description = description;
    p.status = normalizeStatus(status, projectStatuses(), QStringLiteral("active"));
    p.color = KanbanManager::normalizeColor(color, QStringLiteral("3b82f6"));
    p.archived = (p.status == QLatin1String("archived"));
    p.workspacePath = KanbanManager::normalizeWorkspacePath(workspacePath);
    p.createdAt = now;
    p.updatedAt = now;

    m_projects.append(std::move(p));
    return m_projects.last().id;
}

bool ProjectPlanManager::updateProject(const QString &projectId,
                                       const QString &name,
                                       const QString &description,
                                       const QString &status,
                                       const QString &color,
                                       const QString &workspacePath,
                                       const QString &slugOverride)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0 || name.trimmed().isEmpty()) {
        return false;
    }

    OfflineProject &p = m_projects[idx];
    p.name = name.trimmed();
    if (!slugOverride.trimmed().isEmpty()) {
        p.slug = slugify(slugOverride, p.slug);
    }
    p.description = description;
    p.status = normalizeStatus(status, projectStatuses(), p.status);
    p.color = KanbanManager::normalizeColor(color, p.color);
    p.workspacePath = KanbanManager::normalizeWorkspacePath(workspacePath);
    if (p.status == QLatin1String("archived")) {
        p.archived = true;
    }
    p.updatedAt = nowIsoUtc();
    return true;
}

bool ProjectPlanManager::setProjectArchived(const QString &projectId, bool archived)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    p.archived = archived;
    if (archived && p.status != QLatin1String("archived")) {
        p.status = QStringLiteral("archived");
    } else if (!archived && p.status == QLatin1String("archived")) {
        p.status = QStringLiteral("active");
    }
    p.updatedAt = nowIsoUtc();
    return true;
}

bool ProjectPlanManager::deleteProject(const QString &projectId)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0) {
        return false;
    }
    m_projects.removeAt(idx);
    return true;
}

bool ProjectPlanManager::linkBoard(const QString &projectId, const QString &boardId, bool makeDefault)
{
    const int idx = findProjectIndex(projectId);
    const QString bId = boardId.trimmed();
    if (idx < 0 || bId.isEmpty()) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    if (!p.boardIds.contains(bId)) {
        p.boardIds.append(bId);
    }
    if (makeDefault || p.defaultBoardId.isEmpty()) {
        p.defaultBoardId = bId;
    }
    p.updatedAt = nowIsoUtc();
    return true;
}

bool ProjectPlanManager::unlinkBoard(const QString &projectId, const QString &boardId)
{
    const int idx = findProjectIndex(projectId);
    const QString bId = boardId.trimmed();
    if (idx < 0 || bId.isEmpty()) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int removed = p.boardIds.removeAll(bId);
    bool changed = removed > 0;
    if (p.defaultBoardId == bId) {
        p.defaultBoardId = p.boardIds.isEmpty() ? QString() : p.boardIds.first();
        changed = true;
    }
    if (changed) {
        p.updatedAt = nowIsoUtc();
    }
    return changed;
}

bool ProjectPlanManager::setDefaultBoard(const QString &projectId, const QString &boardId)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const QString bId = boardId.trimmed();
    if (bId.isEmpty()) {
        p.defaultBoardId.clear();
        p.updatedAt = nowIsoUtc();
        return true;
    }
    if (!p.boardIds.contains(bId)) {
        p.boardIds.append(bId);
    }
    p.defaultBoardId = bId;
    p.updatedAt = nowIsoUtc();
    return true;
}

QString ProjectPlanManager::addRepo(const QString &projectId,
                                    const QString &name,
                                    const QString &path,
                                    const QString &role,
                                    const QString &defaultBranch,
                                    const QString &notes)
{
    const int idx = findProjectIndex(projectId);
    const QString trimmedName = name.trimmed();
    if (idx < 0 || trimmedName.isEmpty()) {
        return QString();
    }
    OfflineProject &p = m_projects[idx];
    ProjectRepo r;
    r.id = generateId();
    r.name = trimmedName;
    r.path = normalizePathField(path);
    r.role = role.trimmed();
    r.defaultBranch = defaultBranch.trimmed().isEmpty() ? QStringLiteral("main") : defaultBranch.trimmed();
    r.notes = notes;
    p.repos.append(std::move(r));
    p.updatedAt = nowIsoUtc();
    return p.repos.last().id;
}

bool ProjectPlanManager::updateRepo(const QString &projectId,
                                    const QString &repoId,
                                    const QString &name,
                                    const QString &path,
                                    const QString &role,
                                    const QString &defaultBranch,
                                    const QString &notes)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0 || name.trimmed().isEmpty()) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int rIdx = findRepoIndex(p, repoId);
    if (rIdx < 0) {
        return false;
    }
    ProjectRepo &r = p.repos[rIdx];
    r.name = name.trimmed();
    r.path = normalizePathField(path);
    r.role = role.trimmed();
    r.defaultBranch = defaultBranch.trimmed().isEmpty() ? QStringLiteral("main") : defaultBranch.trimmed();
    r.notes = notes;
    p.updatedAt = nowIsoUtc();
    return true;
}

bool ProjectPlanManager::removeRepo(const QString &projectId, const QString &repoId)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int rIdx = findRepoIndex(p, repoId);
    if (rIdx < 0) {
        return false;
    }
    const QString resolvedId = p.repos.at(rIdx).id;
    p.repos.removeAt(rIdx);

    for (ProjectSpec &s : p.specs) {
        s.repoIds.removeAll(resolvedId);
    }
    for (ProjectFeature &f : p.features) {
        f.repoIds.removeAll(resolvedId);
    }
    for (ProjectVersion &v : p.versions) {
        v.repoRefs.remove(resolvedId);
    }
    p.updatedAt = nowIsoUtc();
    return true;
}

QString ProjectPlanManager::addSpec(const QString &projectId,
                                    const QString &title,
                                    const QString &status,
                                    const QString &filePath,
                                    const QString &summary,
                                    const QString &content,
                                    const QString &versionId,
                                    const QStringList &repoIds)
{
    const int idx = findProjectIndex(projectId);
    const QString trimmedTitle = title.trimmed();
    if (idx < 0 || trimmedTitle.isEmpty()) {
        return QString();
    }
    const QString now = nowIsoUtc();
    OfflineProject &p = m_projects[idx];
    ProjectSpec s;
    s.id = generateId();
    s.title = trimmedTitle;
    s.status = normalizeStatus(status, specStatuses(), QStringLiteral("draft"));
    s.filePath = normalizePathField(filePath);
    s.summary = summary;
    s.content = content;
    s.versionId = versionId.trimmed();
    s.repoIds = deduplicateIds(repoIds);
    s.createdAt = now;
    s.updatedAt = now;
    p.specs.append(std::move(s));
    p.updatedAt = now;
    return p.specs.last().id;
}

bool ProjectPlanManager::updateSpec(const QString &projectId,
                                    const QString &specId,
                                    const QString &title,
                                    const QString &status,
                                    const QString &filePath,
                                    const QString &summary,
                                    const QString &content,
                                    const QString &versionId,
                                    const QStringList &repoIds)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0 || title.trimmed().isEmpty()) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int sIdx = findSpecIndex(p, specId);
    if (sIdx < 0) {
        return false;
    }
    const QString now = nowIsoUtc();
    ProjectSpec &s = p.specs[sIdx];
    s.title = title.trimmed();
    s.status = normalizeStatus(status, specStatuses(), s.status);
    s.filePath = normalizePathField(filePath);
    s.summary = summary;
    s.content = content;
    s.versionId = versionId.trimmed();
    s.repoIds = deduplicateIds(repoIds);
    s.updatedAt = now;
    p.updatedAt = now;
    return true;
}

bool ProjectPlanManager::deleteSpec(const QString &projectId, const QString &specId)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int sIdx = findSpecIndex(p, specId);
    if (sIdx < 0) {
        return false;
    }
    const QString resolvedId = p.specs.at(sIdx).id;
    p.specs.removeAt(sIdx);
    for (ProjectFeature &f : p.features) {
        if (f.specId == resolvedId) {
            f.specId.clear();
        }
    }
    p.updatedAt = nowIsoUtc();
    return true;
}

QString ProjectPlanManager::readSpecContent(const QString &projectId,
                                            const QString &specId,
                                            const QString &workspaceRoot,
                                            QString *errorOut) const
{
    const OfflineProject *p = findProject(projectId);
    if (!p) {
        if (errorOut) {
            *errorOut = QStringLiteral("Project not found: %1").arg(projectId);
        }
        return QString();
    }
    const int sIdx = findSpecIndex(*p, specId);
    if (sIdx < 0) {
        if (errorOut) {
            *errorOut = QStringLiteral("Spec not found: %1").arg(specId);
        }
        return QString();
    }
    const ProjectSpec &s = p->specs.at(sIdx);
    if (s.filePath.isEmpty()) {
        return s.content;
    }
    const QString ws = effectiveWorkspaceRoot(workspaceRoot, p->workspacePath, m_storagePath);
    const QString diskPath = resolveSpecDiskPath(s.filePath, ws);
    QFile file(diskPath);
    if (!file.exists()) {
        return s.content;
    }
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Cannot open spec file %1: %2").arg(diskPath, file.errorString());
        }
        return s.content;
    }
    return QString::fromUtf8(file.readAll());
}

bool ProjectPlanManager::writeSpecFile(const QString &projectId,
                                       const QString &specId,
                                       const QString &workspaceRoot,
                                       const QString &markdown,
                                       QString *errorOut)
{
    const int pIdx = findProjectIndex(projectId);
    if (pIdx < 0) {
        if (errorOut) {
            *errorOut = QStringLiteral("Project not found: %1").arg(projectId);
        }
        return false;
    }
    OfflineProject &p = m_projects[pIdx];
    const int sIdx = findSpecIndex(p, specId);
    if (sIdx < 0) {
        if (errorOut) {
            *errorOut = QStringLiteral("Spec not found: %1").arg(specId);
        }
        return false;
    }

    ProjectSpec &s = p.specs[sIdx];
    const QString now = nowIsoUtc();
    if (s.filePath.isEmpty()) {
        s.content = markdown;
        s.updatedAt = now;
        p.updatedAt = now;
        return true;
    }

    const QString ws = effectiveWorkspaceRoot(workspaceRoot, p.workspacePath, m_storagePath);
    const QString diskPath = resolveSpecDiskPath(s.filePath, ws);
    const QFileInfo fi(diskPath);
    const QString dirPath = fi.absolutePath();
    if (!dirPath.isEmpty() && !QDir().mkpath(dirPath)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Cannot create spec directory: %1").arg(dirPath);
        }
        return false;
    }

    const QByteArray bytes = markdown.toUtf8();
    QSaveFile file(diskPath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Cannot write spec file %1: %2").arg(diskPath, file.errorString());
        }
        return false;
    }
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to write spec file %1: %2").arg(diskPath, file.errorString());
        }
        return false;
    }
    if (!file.commit()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to commit spec file %1: %2").arg(diskPath, file.errorString());
        }
        return false;
    }

    s.updatedAt = now;
    p.updatedAt = now;
    return true;
}

QString ProjectPlanManager::addVersion(const QString &projectId,
                                       const QString &name,
                                       const QString &status,
                                       const QString &startDate,
                                       const QString &releaseDate,
                                       const QString &summary,
                                       const QMap<QString, QString> &repoRefs)
{
    const int idx = findProjectIndex(projectId);
    const QString trimmedName = name.trimmed();
    if (idx < 0 || trimmedName.isEmpty()) {
        return QString();
    }
    const QString now = nowIsoUtc();
    OfflineProject &p = m_projects[idx];
    ProjectVersion v;
    v.id = generateId();
    v.name = trimmedName;
    v.status = normalizeStatus(status, versionStatuses(), QStringLiteral("planned"));
    v.startDate = startDate.trimmed();
    v.releaseDate = releaseDate.trimmed();
    v.summary = summary;
    v.repoRefs = repoRefs;
    v.order = p.versions.size();
    v.createdAt = now;
    v.updatedAt = now;
    p.versions.append(std::move(v));
    p.updatedAt = now;
    return p.versions.last().id;
}

bool ProjectPlanManager::updateVersion(const QString &projectId,
                                       const QString &versionId,
                                       const QString &name,
                                       const QString &status,
                                       const QString &startDate,
                                       const QString &releaseDate,
                                       const QString &summary,
                                       const QMap<QString, QString> &repoRefs)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0 || name.trimmed().isEmpty()) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int vIdx = findVersionIndex(p, versionId);
    if (vIdx < 0) {
        return false;
    }
    const QString now = nowIsoUtc();
    ProjectVersion &v = p.versions[vIdx];
    v.name = name.trimmed();
    v.status = normalizeStatus(status, versionStatuses(), v.status);
    v.startDate = startDate.trimmed();
    v.releaseDate = releaseDate.trimmed();
    v.summary = summary;
    v.repoRefs = repoRefs;
    v.updatedAt = now;
    p.updatedAt = now;
    return true;
}

bool ProjectPlanManager::setVersionRepoRef(const QString &projectId,
                                           const QString &versionId,
                                           const QString &repoId,
                                           const QString &ref)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0 || repoId.trimmed().isEmpty()) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int vIdx = findVersionIndex(p, versionId);
    if (vIdx < 0) {
        return false;
    }
    const QString trimmedRef = ref.trimmed();
    if (trimmedRef.isEmpty()) {
        p.versions[vIdx].repoRefs.remove(repoId.trimmed());
    } else {
        p.versions[vIdx].repoRefs.insert(repoId.trimmed(), trimmedRef);
    }
    const QString now = nowIsoUtc();
    p.versions[vIdx].updatedAt = now;
    p.updatedAt = now;
    return true;
}

bool ProjectPlanManager::deleteVersion(const QString &projectId, const QString &versionId)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int vIdx = findVersionIndex(p, versionId);
    if (vIdx < 0) {
        return false;
    }
    const QString resolvedId = p.versions.at(vIdx).id;
    p.versions.removeAt(vIdx);
    for (int i = 0; i < p.versions.size(); ++i) {
        p.versions[i].order = i;
    }
    for (ProjectSpec &s : p.specs) {
        if (s.versionId == resolvedId) {
            s.versionId.clear();
        }
    }
    for (ProjectMilestone &m : p.milestones) {
        if (m.versionId == resolvedId) {
            m.versionId.clear();
        }
    }
    for (ProjectFeature &f : p.features) {
        if (f.versionId == resolvedId) {
            f.versionId.clear();
        }
    }
    p.updatedAt = nowIsoUtc();
    return true;
}

QString ProjectPlanManager::addMilestone(const QString &projectId,
                                         const QString &title,
                                         const QString &description,
                                         const QString &versionId,
                                         const QString &status,
                                         const QString &startDate,
                                         const QString &dueDate)
{
    const int idx = findProjectIndex(projectId);
    const QString trimmedTitle = title.trimmed();
    if (idx < 0 || trimmedTitle.isEmpty()) {
        return QString();
    }
    const QString now = nowIsoUtc();
    OfflineProject &p = m_projects[idx];
    ProjectMilestone m;
    m.id = generateId();
    m.title = trimmedTitle;
    m.description = description;
    m.versionId = versionId.trimmed();
    m.status = normalizeStatus(status, milestoneStatuses(), QStringLiteral("planned"));
    m.startDate = startDate.trimmed();
    m.dueDate = dueDate.trimmed();
    m.order = p.milestones.size();
    m.createdAt = now;
    m.updatedAt = now;
    p.milestones.append(std::move(m));
    p.updatedAt = now;
    return p.milestones.last().id;
}

bool ProjectPlanManager::updateMilestone(const QString &projectId,
                                         const QString &milestoneId,
                                         const QString &title,
                                         const QString &description,
                                         const QString &versionId,
                                         const QString &status,
                                         const QString &startDate,
                                         const QString &dueDate)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0 || title.trimmed().isEmpty()) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int mIdx = findMilestoneIndex(p, milestoneId);
    if (mIdx < 0) {
        return false;
    }
    const QString now = nowIsoUtc();
    ProjectMilestone &m = p.milestones[mIdx];
    m.title = title.trimmed();
    m.description = description;
    m.versionId = versionId.trimmed();
    m.status = normalizeStatus(status, milestoneStatuses(), m.status);
    m.startDate = startDate.trimmed();
    m.dueDate = dueDate.trimmed();
    m.updatedAt = now;
    p.updatedAt = now;
    return true;
}

bool ProjectPlanManager::deleteMilestone(const QString &projectId, const QString &milestoneId)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int mIdx = findMilestoneIndex(p, milestoneId);
    if (mIdx < 0) {
        return false;
    }
    const QString resolvedId = p.milestones.at(mIdx).id;
    p.milestones.removeAt(mIdx);
    for (int i = 0; i < p.milestones.size(); ++i) {
        p.milestones[i].order = i;
    }
    for (ProjectFeature &f : p.features) {
        if (f.milestoneId == resolvedId) {
            f.milestoneId.clear();
        }
    }
    p.updatedAt = nowIsoUtc();
    return true;
}

QString ProjectPlanManager::addFeature(const QString &projectId,
                                       const QString &title,
                                       const QString &description,
                                       const QString &status,
                                       const QString &priority,
                                       const QString &versionId,
                                       const QString &milestoneId,
                                       const QString &specId,
                                       const QStringList &repoIds,
                                       const QString &startDate,
                                       const QString &dueDate,
                                       const QString &boardId,
                                       const QStringList &cardIds)
{
    const int idx = findProjectIndex(projectId);
    const QString trimmedTitle = title.trimmed();
    if (idx < 0 || trimmedTitle.isEmpty()) {
        return QString();
    }
    const QString now = nowIsoUtc();
    OfflineProject &p = m_projects[idx];
    ProjectFeature f;
    f.id = generateId();
    f.title = trimmedTitle;
    f.description = description;
    f.status = normalizeStatus(status, featureStatuses(), QStringLiteral("planned"));
    f.priority = normalizeStatus(priority, featurePriorities(), QStringLiteral("medium"));
    f.versionId = versionId.trimmed();
    f.milestoneId = milestoneId.trimmed();
    f.specId = specId.trimmed();
    f.repoIds = deduplicateIds(repoIds);
    f.boardId = boardId.trimmed();
    f.cardIds = deduplicateIds(cardIds);
    f.startDate = startDate.trimmed();
    f.dueDate = dueDate.trimmed();
    f.order = p.features.size();
    f.createdAt = now;
    f.updatedAt = now;
    p.features.append(std::move(f));
    p.updatedAt = now;
    return p.features.last().id;
}

bool ProjectPlanManager::updateFeature(const QString &projectId,
                                       const QString &featureId,
                                       const QString &title,
                                       const QString &description,
                                       const QString &status,
                                       const QString &priority,
                                       const QString &versionId,
                                       const QString &milestoneId,
                                       const QString &specId,
                                       const QStringList &repoIds,
                                       const QString &startDate,
                                       const QString &dueDate,
                                       const QString &boardId,
                                       const QStringList &cardIds)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0 || title.trimmed().isEmpty()) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int fIdx = findFeatureIndex(p, featureId);
    if (fIdx < 0) {
        return false;
    }
    const QString now = nowIsoUtc();
    ProjectFeature &f = p.features[fIdx];
    f.title = title.trimmed();
    f.description = description;
    f.status = normalizeStatus(status, featureStatuses(), f.status);
    f.priority = normalizeStatus(priority, featurePriorities(), f.priority);
    f.versionId = versionId.trimmed();
    f.milestoneId = milestoneId.trimmed();
    f.specId = specId.trimmed();
    f.repoIds = deduplicateIds(repoIds);
    f.startDate = startDate.trimmed();
    f.dueDate = dueDate.trimmed();
    f.boardId = boardId.trimmed();
    f.cardIds = deduplicateIds(cardIds);
    f.updatedAt = now;
    p.updatedAt = now;
    return true;
}

bool ProjectPlanManager::deleteFeature(const QString &projectId, const QString &featureId)
{
    const int idx = findProjectIndex(projectId);
    if (idx < 0) {
        return false;
    }
    OfflineProject &p = m_projects[idx];
    const int fIdx = findFeatureIndex(p, featureId);
    if (fIdx < 0) {
        return false;
    }
    p.features.removeAt(fIdx);
    for (int i = 0; i < p.features.size(); ++i) {
        p.features[i].order = i;
    }
    p.updatedAt = nowIsoUtc();
    return true;
}

QString ProjectPlanManager::createLinkedKanbanCard(const QString &projectId,
                                                   const QString &featureId,
                                                   KanbanManager &kanban,
                                                   const QString &boardId,
                                                   const QString &stackId,
                                                   QString *errorOut)
{
    const int pIdx = findProjectIndex(projectId);
    if (pIdx < 0) {
        if (errorOut) {
            *errorOut = QStringLiteral("Project not found: %1").arg(projectId);
        }
        return QString();
    }
    OfflineProject &p = m_projects[pIdx];
    const int fIdx = findFeatureIndex(p, featureId);
    if (fIdx < 0) {
        if (errorOut) {
            *errorOut = QStringLiteral("Feature not found: %1").arg(featureId);
        }
        return QString();
    }
    ProjectFeature &f = p.features[fIdx];

    QString targetBoardId = boardId.trimmed();
    if (targetBoardId.isEmpty()) {
        targetBoardId = f.boardId.trimmed();
    }
    if (targetBoardId.isEmpty()) {
        targetBoardId = p.defaultBoardId.trimmed();
    }
    if (targetBoardId.isEmpty() && !p.boardIds.isEmpty()) {
        targetBoardId = p.boardIds.first();
    }

    const KanbanBoard *board = kanban.findBoard(targetBoardId);
    if (!board) {
        if (errorOut) {
            *errorOut = QStringLiteral("No linked Kanban board found. Attach or create a board first.");
        }
        return QString();
    }
    targetBoardId = board->id;

    const QString cardId = kanban.createCard(targetBoardId,
                                             stackId,
                                             f.title,
                                             f.description,
                                             f.dueDate);
    if (cardId.isEmpty()) {
        if (errorOut) {
            *errorOut = QStringLiteral("Failed to create card on board '%1' (check that it has an active stack).").arg(board->title);
        }
        return QString();
    }

    const QString primaryRepoId = f.repoIds.isEmpty() ? QString() : f.repoIds.first();
    kanban.setCardLinks(targetBoardId,
                        cardId,
                        p.id,
                        f.versionId,
                        f.milestoneId,
                        f.id,
                        primaryRepoId);

    if (!f.cardIds.contains(cardId)) {
        f.cardIds.append(cardId);
    }
    if (f.boardId.isEmpty()) {
        f.boardId = targetBoardId;
    }
    if (!p.boardIds.contains(targetBoardId)) {
        p.boardIds.append(targetBoardId);
    }
    if (p.defaultBoardId.isEmpty()) {
        p.defaultBoardId = targetBoardId;
    }
    const QString now = nowIsoUtc();
    f.updatedAt = now;
    p.updatedAt = now;
    return cardId;
}

QList<ScheduleItem> ProjectPlanManager::buildSchedule(const QString &projectId,
                                                      const KanbanManager *kanban,
                                                      const QString &versionFilter,
                                                      bool includeCards) const
{
    QList<ScheduleItem> items;
    const OfflineProject *p = findProject(projectId);
    if (!p) {
        return items;
    }

    QString filterVerId;
    if (!versionFilter.trimmed().isEmpty()) {
        if (const ProjectVersion *ver = findVersion(p->id, versionFilter)) {
            filterVerId = ver->id;
        } else {
            return items;
        }
    }

    QMap<QString, QString> versionNames;
    for (const ProjectVersion &v : p->versions) {
        versionNames.insert(v.id, v.name);
    }

    const QDate today = QDate::currentDate();

    for (const ProjectVersion &v : p->versions) {
        if (!filterVerId.isEmpty() && v.id != filterVerId) {
            continue;
        }
        ScheduleItem item;
        item.kind = QStringLiteral("version");
        item.id = v.id;
        item.title = v.name;
        item.status = v.status;
        item.startDate = v.startDate;
        item.dueDate = v.releaseDate;
        item.versionId = v.id;
        item.versionName = v.name;
        item.done = (v.status == QLatin1String("released") || v.status == QLatin1String("archived"));
        const QDate d = parseIsoDate(v.releaseDate);
        item.overdue = (!item.done && d.isValid() && d < today);
        item.summary = v.summary;
        items.append(std::move(item));
    }

    for (const ProjectMilestone &m : p->milestones) {
        if (!filterVerId.isEmpty() && m.versionId != filterVerId) {
            continue;
        }
        ScheduleItem item;
        item.kind = QStringLiteral("milestone");
        item.id = m.id;
        item.title = m.title;
        item.status = m.status;
        item.startDate = m.startDate;
        item.dueDate = m.dueDate;
        item.versionId = m.versionId;
        item.versionName = versionNames.value(m.versionId);
        item.milestoneId = m.id;
        item.done = (m.status == QLatin1String("completed"));
        const QDate d = parseIsoDate(m.dueDate);
        item.overdue = (!item.done && d.isValid() && d < today);
        item.summary = m.description;
        items.append(std::move(item));
    }

    for (const ProjectFeature &f : p->features) {
        if (!filterVerId.isEmpty() && f.versionId != filterVerId) {
            continue;
        }
        ScheduleItem item;
        item.kind = QStringLiteral("feature");
        item.id = f.id;
        item.title = f.title;
        item.status = f.status;
        item.startDate = f.startDate;
        item.dueDate = f.dueDate;
        item.versionId = f.versionId;
        item.versionName = versionNames.value(f.versionId);
        item.milestoneId = f.milestoneId;
        item.done = (f.status == QLatin1String("done") || f.status == QLatin1String("cut"));
        const QDate d = parseIsoDate(f.dueDate);
        item.overdue = (!item.done && d.isValid() && d < today);
        item.summary = f.description;
        items.append(std::move(item));
    }

    if (includeCards && kanban) {
        QSet<QString> seenCardKeys;
        const QList<KanbanCardRef> refs = kanban->findCardsByProject(p->id);
        for (const KanbanCardRef &ref : refs) {
            const QString key = ref.boardId + QLatin1Char(':') + ref.card.id;
            if (seenCardKeys.contains(key)) {
                continue;
            }
            seenCardKeys.insert(key);
            if (!filterVerId.isEmpty() && ref.card.versionId != filterVerId) {
                continue;
            }
            ScheduleItem item;
            item.kind = QStringLiteral("card");
            item.id = ref.card.id;
            item.boardId = ref.boardId;
            item.title = ref.card.title;
            item.status = ref.card.done ? QStringLiteral("done") : ref.stackTitle;
            item.dueDate = ref.card.dueDate;
            item.versionId = ref.card.versionId;
            item.versionName = versionNames.value(ref.card.versionId);
            item.milestoneId = ref.card.milestoneId;
            item.done = ref.card.done;
            const QDate d = parseIsoDate(ref.card.dueDate);
            item.overdue = (!item.done && d.isValid() && d < today);
            item.summary = ref.boardTitle + QStringLiteral(" / ") + ref.stackTitle;
            items.append(std::move(item));
        }
    }

    std::stable_sort(items.begin(), items.end(), [](const ScheduleItem &a, const ScheduleItem &b) {
        const QDate da = parseIsoDate(a.dueDate).isValid() ? parseIsoDate(a.dueDate) : parseIsoDate(a.startDate);
        const QDate db = parseIsoDate(b.dueDate).isValid() ? parseIsoDate(b.dueDate) : parseIsoDate(b.startDate);
        if (da.isValid() != db.isValid()) {
            return da.isValid();
        }
        if (da.isValid() && da != db) {
            return da < db;
        }
        const int ka = kindSortRank(a.kind);
        const int kb = kindSortRank(b.kind);
        if (ka != kb) {
            return ka < kb;
        }
        return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
    });

    return items;
}

ProjectProgress ProjectPlanManager::computeProgress(const QString &projectId,
                                                    const KanbanManager *kanban) const
{
    ProjectProgress prog;
    const OfflineProject *p = findProject(projectId);
    if (!p) {
        return prog;
    }

    for (const ProjectFeature &f : p->features) {
        ++prog.featureTotal;
        if (f.status == QLatin1String("done")) {
            ++prog.featureDone;
        } else if (f.status == QLatin1String("in_progress")) {
            ++prog.featureInProgress;
        } else if (f.status == QLatin1String("blocked")) {
            ++prog.featureBlocked;
        }
    }

    for (const ProjectMilestone &m : p->milestones) {
        ++prog.milestoneTotal;
        if (m.status == QLatin1String("completed")) {
            ++prog.milestoneCompleted;
        }
    }

    if (kanban) {
        const QDate today = QDate::currentDate();
        QSet<QString> seen;
        const QList<KanbanCardRef> refs = kanban->findCardsByProject(p->id);
        for (const KanbanCardRef &ref : refs) {
            const QString key = ref.boardId + QLatin1Char(':') + ref.card.id;
            if (seen.contains(key)) {
                continue;
            }
            seen.insert(key);
            ++prog.cardTotal;
            if (ref.card.done) {
                ++prog.cardDone;
            } else {
                const QDate due = parseIsoDate(ref.card.dueDate);
                if (due.isValid() && due < today) {
                    ++prog.cardOverdue;
                }
            }
        }
    }

    return prog;
}

QString ProjectPlanManager::exportProjectMarkdown(const QString &projectId,
                                                  const KanbanManager *kanban,
                                                  const QString &workspaceRoot) const
{
    const OfflineProject *p = findProject(projectId);
    if (!p) {
        return QString();
    }

    QMap<QString, QString> repoNames;
    for (const ProjectRepo &r : p->repos) {
        repoNames.insert(r.id, r.name);
    }
    QMap<QString, QString> versionNames;
    for (const ProjectVersion &v : p->versions) {
        versionNames.insert(v.id, v.name);
    }
    QMap<QString, QString> milestoneTitles;
    for (const ProjectMilestone &m : p->milestones) {
        milestoneTitles.insert(m.id, m.title);
    }

    const ProjectProgress prog = computeProgress(p->id, kanban);
    QStringList lines;
    lines << QStringLiteral("# %1").arg(p->name);
    lines << QString();
    lines << QStringLiteral("- **Slug:** `%1`").arg(p->slug);
    lines << QStringLiteral("- **Status:** `%1`").arg(p->status);
    if (!p->workspacePath.isEmpty()) {
        lines << QStringLiteral("- **Workspace:** `%1`").arg(p->workspacePath);
    }
    if (!p->boardIds.isEmpty()) {
        lines << QStringLiteral("- **Linked Boards:** %1").arg(p->boardIds.join(QStringLiteral(", ")));
    }
    if (!p->description.trimmed().isEmpty()) {
        lines << QString();
        lines << p->description.trimmed();
    }

    lines << QString();
    lines << QStringLiteral("## Progress");
    lines << QStringLiteral("- Features: %1 / %2 done (%3 in progress, %4 blocked)")
                 .arg(prog.featureDone)
                 .arg(prog.featureTotal)
                 .arg(prog.featureInProgress)
                 .arg(prog.featureBlocked);
    lines << QStringLiteral("- Milestones: %1 / %2 completed")
                 .arg(prog.milestoneCompleted)
                 .arg(prog.milestoneTotal);
    if (kanban) {
        lines << QStringLiteral("- Kanban Cards: %1 / %2 done (%3 overdue)")
                     .arg(prog.cardDone)
                     .arg(prog.cardTotal)
                     .arg(prog.cardOverdue);
    }

    lines << QString();
    lines << QStringLiteral("## Repositories");
    if (p->repos.isEmpty()) {
        lines << QStringLiteral("_None_");
    } else {
        lines << QStringLiteral("| Name | Path | Role | Branch |");
        lines << QStringLiteral("| --- | --- | --- | --- |");
        for (const ProjectRepo &r : p->repos) {
            lines << QStringLiteral("| %1 | `%2` | %3 | `%4` |")
                         .arg(r.name, r.path, r.role, r.defaultBranch);
        }
    }

    lines << QString();
    lines << QStringLiteral("## Versions");
    if (p->versions.isEmpty()) {
        lines << QStringLiteral("_None_");
    } else {
        for (const ProjectVersion &v : p->versions) {
            QString header = QStringLiteral("- **%1** (`%2`)").arg(v.name, v.status);
            if (!v.startDate.isEmpty() || !v.releaseDate.isEmpty()) {
                header += QStringLiteral(" [%1 -> %2]")
                              .arg(v.startDate.isEmpty() ? QStringLiteral("?") : v.startDate,
                                   v.releaseDate.isEmpty() ? QStringLiteral("?") : v.releaseDate);
            }
            lines << header;
            if (!v.summary.trimmed().isEmpty()) {
                lines << QStringLiteral("  %1").arg(v.summary.trimmed());
            }
        }
    }

    lines << QString();
    lines << QStringLiteral("## Milestones");
    if (p->milestones.isEmpty()) {
        lines << QStringLiteral("_None_");
    } else {
        for (const ProjectMilestone &m : p->milestones) {
            QString meta = QStringLiteral("`%1`").arg(m.status);
            if (!m.versionId.isEmpty()) {
                meta += QStringLiteral(", %1").arg(versionNames.value(m.versionId, m.versionId));
            }
            if (!m.dueDate.isEmpty()) {
                meta += QStringLiteral(", due %1").arg(m.dueDate);
            }
            lines << QStringLiteral("- **%1** (%2)").arg(m.title, meta);
        }
    }

    lines << QString();
    lines << QStringLiteral("## Features");
    if (p->features.isEmpty()) {
        lines << QStringLiteral("_None_");
    } else {
        lines << QStringLiteral("| Title | Status | Priority | Version | Milestone | Repos | Due | Cards |");
        lines << QStringLiteral("| --- | --- | --- | --- | --- | --- | --- | --- |");
        for (const ProjectFeature &f : p->features) {
            QStringList rLabels;
            for (const QString &rid : f.repoIds) {
                rLabels.append(repoNames.value(rid, rid));
            }
            lines << QStringLiteral("| %1 | `%2` | `%3` | %4 | %5 | %6 | %7 | %8 |")
                         .arg(f.title,
                              f.status,
                              f.priority,
                              versionNames.value(f.versionId),
                              milestoneTitles.value(f.milestoneId),
                              rLabels.join(QStringLiteral(", ")),
                              f.dueDate,
                              QString::number(f.cardIds.size()));
        }
    }

    lines << QString();
    lines << QStringLiteral("## Specs");
    if (p->specs.isEmpty()) {
        lines << QStringLiteral("_None_");
    } else {
        for (const ProjectSpec &s : p->specs) {
            lines << QStringLiteral("### %1 (`%2`)").arg(s.title, s.status);
            if (!s.filePath.isEmpty()) {
                lines << QStringLiteral("- File: `%1`").arg(s.filePath);
            }
            if (!s.summary.trimmed().isEmpty()) {
                lines << QStringLiteral("- Summary: %1").arg(s.summary.trimmed());
            }
            const QString body = readSpecContent(p->id, s.id, workspaceRoot).trimmed();
            if (!body.isEmpty()) {
                lines << QString();
                lines << body;
            }
            lines << QString();
        }
    }

    const QList<ScheduleItem> schedule = buildSchedule(p->id, kanban);
    if (!schedule.isEmpty()) {
        lines << QStringLiteral("## Schedule");
        lines << QStringLiteral("| Date | Kind | Title | Status | Version | Overdue |");
        lines << QStringLiteral("| --- | --- | --- | --- | --- | --- |");
        for (const ScheduleItem &item : schedule) {
            const QString dateStr = !item.dueDate.isEmpty() ? item.dueDate : item.startDate;
            lines << QStringLiteral("| %1 | `%2` | %3 | `%4` | %5 | %6 |")
                         .arg(dateStr,
                              item.kind,
                              item.title,
                              item.status,
                              item.versionName,
                              item.overdue ? QStringLiteral("YES") : QString());
        }
    }

    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

int ProjectPlanManager::findProjectIndex(const QString &idOrSlugOrName) const
{
    const QString key = idOrSlugOrName.trimmed();
    if (key.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < m_projects.size(); ++i) {
        if (m_projects.at(i).id.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    for (int i = 0; i < m_projects.size(); ++i) {
        if (m_projects.at(i).slug.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    for (int i = 0; i < m_projects.size(); ++i) {
        if (m_projects.at(i).name.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

int ProjectPlanManager::findRepoIndex(const OfflineProject &project, const QString &idOrNameOrPath) const
{
    const QString key = idOrNameOrPath.trimmed();
    if (key.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < project.repos.size(); ++i) {
        if (project.repos.at(i).id.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    for (int i = 0; i < project.repos.size(); ++i) {
        if (project.repos.at(i).name.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    const QString normKey = normalizePathField(key);
    for (int i = 0; i < project.repos.size(); ++i) {
        if (workspacePathsEqual(project.repos.at(i).path, normKey)) {
            return i;
        }
    }
    return -1;
}

int ProjectPlanManager::findSpecIndex(const OfflineProject &project, const QString &idOrTitle) const
{
    const QString key = idOrTitle.trimmed();
    if (key.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < project.specs.size(); ++i) {
        if (project.specs.at(i).id.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    for (int i = 0; i < project.specs.size(); ++i) {
        if (project.specs.at(i).title.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

int ProjectPlanManager::findVersionIndex(const OfflineProject &project, const QString &idOrName) const
{
    const QString key = idOrName.trimmed();
    if (key.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < project.versions.size(); ++i) {
        if (project.versions.at(i).id.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    for (int i = 0; i < project.versions.size(); ++i) {
        if (project.versions.at(i).name.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

int ProjectPlanManager::findMilestoneIndex(const OfflineProject &project, const QString &idOrTitle) const
{
    const QString key = idOrTitle.trimmed();
    if (key.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < project.milestones.size(); ++i) {
        if (project.milestones.at(i).id.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    for (int i = 0; i < project.milestones.size(); ++i) {
        if (project.milestones.at(i).title.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

int ProjectPlanManager::findFeatureIndex(const OfflineProject &project, const QString &idOrTitle) const
{
    const QString key = idOrTitle.trimmed();
    if (key.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < project.features.size(); ++i) {
        if (project.features.at(i).id.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    for (int i = 0; i < project.features.size(); ++i) {
        if (project.features.at(i).title.compare(key, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

QString ProjectPlanManager::generateId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString ProjectPlanManager::nowIsoUtc()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

bool ProjectPlanManager::workspacePathsEqual(const QString &a, const QString &b)
{
#ifdef Q_OS_WIN
    return a.compare(b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}

QStringList ProjectPlanManager::deduplicateIds(const QStringList &ids)
{
    QStringList out;
    for (const QString &raw : ids) {
        const QString s = raw.trimmed();
        if (!s.isEmpty() && !out.contains(s)) {
            out.append(s);
        }
    }
    return out;
}
