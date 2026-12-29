#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

class KanbanManager;

struct ProjectRepo
{
    QString id;
    QString name;
    QString path;
    QString role;
    QString defaultBranch = QStringLiteral("main");
    QString notes;
};

struct ProjectSpec
{
    QString id;
    QString title;
    QString status = QStringLiteral("draft"); // draft | active | approved | deprecated
    QString filePath;                         // relative to workspaceRoot (or absolute)
    QString summary;
    QString content;
    QString versionId;
    QStringList repoIds;
    QString createdAt; // ISO-8601 UTC
    QString updatedAt; // ISO-8601 UTC
};

struct ProjectVersion
{
    QString id;
    QString name;
    QString status = QStringLiteral("planned"); // planned | in_progress | released | archived
    QString startDate;                          // ISO-8601 YYYY-MM-DD
    QString releaseDate;                        // ISO-8601 YYYY-MM-DD
    QString summary;
    QMap<QString, QString> repoRefs; // repoId -> branch/tag/commit ref
    int order = 0;
    QString createdAt;
    QString updatedAt;
};

struct ProjectMilestone
{
    QString id;
    QString title;
    QString description;
    QString versionId;
    QString status = QStringLiteral("planned"); // planned | active | completed | blocked
    QString startDate;                          // ISO-8601 YYYY-MM-DD
    QString dueDate;                            // ISO-8601 YYYY-MM-DD
    int order = 0;
    QString createdAt;
    QString updatedAt;
};

struct ProjectFeature
{
    QString id;
    QString title;
    QString description;
    QString status = QStringLiteral("planned");  // proposed | planned | in_progress | done | blocked | cut
    QString priority = QStringLiteral("medium"); // low | medium | high | critical
    QString versionId;
    QString milestoneId;
    QString specId;
    QStringList repoIds;
    QString boardId;
    QStringList cardIds;
    QString startDate; // ISO-8601 YYYY-MM-DD
    QString dueDate;   // ISO-8601 YYYY-MM-DD
    int order = 0;
    QString createdAt;
    QString updatedAt;
};

struct OfflineProject
{
    QString id;
    QString slug;
    QString name;
    QString description;
    QString status = QStringLiteral("active"); // planning | active | on_hold | completed | archived
    QString color = QStringLiteral("3b82f6");  // hex without '#'
    bool archived = false;
    QString workspacePath;
    QString defaultBoardId;
    QStringList boardIds;
    QList<ProjectRepo> repos;
    QList<ProjectSpec> specs;
    QList<ProjectVersion> versions;
    QList<ProjectMilestone> milestones;
    QList<ProjectFeature> features;
    QString createdAt;
    QString updatedAt;
};

struct ScheduleItem
{
    QString kind;        // version | milestone | feature | card
    QString id;
    QString boardId;     // populated for card items
    QString title;
    QString status;
    QString startDate;
    QString dueDate;     // releaseDate for versions
    QString versionId;
    QString versionName;
    QString milestoneId;
    bool done = false;
    bool overdue = false;
    QString summary;
};

struct ProjectProgress
{
    int featureTotal = 0;
    int featureDone = 0;
    int featureInProgress = 0;
    int featureBlocked = 0;
    int milestoneTotal = 0;
    int milestoneCompleted = 0;
    int cardTotal = 0;
    int cardDone = 0;
    int cardOverdue = 0;

    double featurePercent() const
    {
        return featureTotal > 0 ? (100.0 * featureDone / featureTotal) : 0.0;
    }

    double cardPercent() const
    {
        return cardTotal > 0 ? (100.0 * cardDone / cardTotal) : 0.0;
    }
};

// Local JSON-backed offline multi-repo project store (<Workspace>/.local/kore-deck/projects.json)
// with atomic QSaveFile persistence. Shared schema with the kore-deck Python CLI.
class ProjectPlanManager
{
public:
    explicit ProjectPlanManager(const QString &storagePath = QString());

    static QString defaultStoragePath(const QString &workspaceRoot = QString());
    static QString storagePathFromKanbanPath(const QString &kanbanPath);
    static QString slugify(const QString &text, const QString &fallback = QStringLiteral("project"));
    static QString normalizeStatus(const QString &raw,
                                   const QStringList &allowed,
                                   const QString &fallback);
    static QString createLocalSpecFilePath(const QString &projectSlug, const QString &specTitle);
    static QString resolveSpecDiskPath(const QString &filePath, const QString &workspaceRoot);

    static QStringList projectStatuses();
    static QStringList specStatuses();
    static QStringList versionStatuses();
    static QStringList milestoneStatuses();
    static QStringList featureStatuses();
    static QStringList featurePriorities();

    QString storagePath() const;
    bool load(QString *errorOut = nullptr);
    bool save(QString *errorOut = nullptr) const;

    // Queries (case-insensitive id, slug, or name/title lookup)
    QList<OfflineProject> projects(bool includeArchived = false) const;
    QList<OfflineProject> projectsForWorkspace(const QString &workspacePath,
                                               bool includeArchived = false) const;
    const OfflineProject *findProject(const QString &idOrSlugOrName) const;
    const ProjectRepo *findRepo(const QString &projectId, const QString &idOrNameOrPath) const;
    const ProjectSpec *findSpec(const QString &projectId, const QString &idOrTitle) const;
    const ProjectVersion *findVersion(const QString &projectId, const QString &idOrName) const;
    const ProjectMilestone *findMilestone(const QString &projectId, const QString &idOrTitle) const;
    const ProjectFeature *findFeature(const QString &projectId, const QString &idOrTitle) const;

    // Project CRUD
    QString createProject(const QString &name,
                          const QString &description = QString(),
                          const QString &status = QStringLiteral("active"),
                          const QString &color = QStringLiteral("3b82f6"),
                          const QString &workspacePath = QString(),
                          const QString &slugOverride = QString());
    bool updateProject(const QString &projectId,
                       const QString &name,
                       const QString &description,
                       const QString &status,
                       const QString &color,
                       const QString &workspacePath,
                       const QString &slugOverride = QString());
    bool setProjectArchived(const QString &projectId, bool archived);
    bool deleteProject(const QString &projectId);

    // Board links
    bool linkBoard(const QString &projectId, const QString &boardId, bool makeDefault = false);
    bool unlinkBoard(const QString &projectId, const QString &boardId);
    bool setDefaultBoard(const QString &projectId, const QString &boardId);

    // Repo CRUD
    QString addRepo(const QString &projectId,
                    const QString &name,
                    const QString &path,
                    const QString &role = QString(),
                    const QString &defaultBranch = QStringLiteral("main"),
                    const QString &notes = QString());
    bool updateRepo(const QString &projectId,
                    const QString &repoId,
                    const QString &name,
                    const QString &path,
                    const QString &role,
                    const QString &defaultBranch,
                    const QString &notes);
    bool removeRepo(const QString &projectId, const QString &repoId);

    // Spec CRUD + local markdown file IO
    QString addSpec(const QString &projectId,
                    const QString &title,
                    const QString &status = QStringLiteral("draft"),
                    const QString &filePath = QString(),
                    const QString &summary = QString(),
                    const QString &content = QString(),
                    const QString &versionId = QString(),
                    const QStringList &repoIds = {});
    bool updateSpec(const QString &projectId,
                    const QString &specId,
                    const QString &title,
                    const QString &status,
                    const QString &filePath,
                    const QString &summary,
                    const QString &content,
                    const QString &versionId,
                    const QStringList &repoIds);
    bool deleteSpec(const QString &projectId, const QString &specId);
    QString readSpecContent(const QString &projectId,
                            const QString &specId,
                            const QString &workspaceRoot,
                            QString *errorOut = nullptr) const;
    bool writeSpecFile(const QString &projectId,
                       const QString &specId,
                       const QString &workspaceRoot,
                       const QString &markdown,
                       QString *errorOut = nullptr);

    // Version CRUD
    QString addVersion(const QString &projectId,
                       const QString &name,
                       const QString &status = QStringLiteral("planned"),
                       const QString &startDate = QString(),
                       const QString &releaseDate = QString(),
                       const QString &summary = QString(),
                       const QMap<QString, QString> &repoRefs = {});
    bool updateVersion(const QString &projectId,
                       const QString &versionId,
                       const QString &name,
                       const QString &status,
                       const QString &startDate,
                       const QString &releaseDate,
                       const QString &summary,
                       const QMap<QString, QString> &repoRefs);
    bool setVersionRepoRef(const QString &projectId,
                           const QString &versionId,
                           const QString &repoId,
                           const QString &ref);
    bool deleteVersion(const QString &projectId, const QString &versionId);

    // Milestone CRUD
    QString addMilestone(const QString &projectId,
                         const QString &title,
                         const QString &description = QString(),
                         const QString &versionId = QString(),
                         const QString &status = QStringLiteral("planned"),
                         const QString &startDate = QString(),
                         const QString &dueDate = QString());
    bool updateMilestone(const QString &projectId,
                         const QString &milestoneId,
                         const QString &title,
                         const QString &description,
                         const QString &versionId,
                         const QString &status,
                         const QString &startDate,
                         const QString &dueDate);
    bool deleteMilestone(const QString &projectId, const QString &milestoneId);

    // Feature CRUD
    QString addFeature(const QString &projectId,
                       const QString &title,
                       const QString &description = QString(),
                       const QString &status = QStringLiteral("planned"),
                       const QString &priority = QStringLiteral("medium"),
                       const QString &versionId = QString(),
                       const QString &milestoneId = QString(),
                       const QString &specId = QString(),
                       const QStringList &repoIds = {},
                       const QString &startDate = QString(),
                       const QString &dueDate = QString(),
                       const QString &boardId = QString(),
                       const QStringList &cardIds = {});
    bool updateFeature(const QString &projectId,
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
                       const QStringList &cardIds);
    bool deleteFeature(const QString &projectId, const QString &featureId);

    // Cross-integration with KanbanManager
    QString createLinkedKanbanCard(const QString &projectId,
                                   const QString &featureId,
                                   KanbanManager &kanban,
                                   const QString &boardId = QString(),
                                   const QString &stackId = QString(),
                                   QString *errorOut = nullptr);

    // Derived views & exports
    QList<ScheduleItem> buildSchedule(const QString &projectId,
                                      const KanbanManager *kanban = nullptr,
                                      const QString &versionFilter = QString(),
                                      bool includeCards = true) const;
    ProjectProgress computeProgress(const QString &projectId,
                                    const KanbanManager *kanban = nullptr) const;
    QString exportProjectMarkdown(const QString &projectId,
                                  const KanbanManager *kanban = nullptr,
                                  const QString &workspaceRoot = QString()) const;

private:
    int findProjectIndex(const QString &idOrSlugOrName) const;
    int findRepoIndex(const OfflineProject &project, const QString &idOrNameOrPath) const;
    int findSpecIndex(const OfflineProject &project, const QString &idOrTitle) const;
    int findVersionIndex(const OfflineProject &project, const QString &idOrName) const;
    int findMilestoneIndex(const OfflineProject &project, const QString &idOrTitle) const;
    int findFeatureIndex(const OfflineProject &project, const QString &idOrTitle) const;

    static QString generateId();
    static QString nowIsoUtc();
    static bool workspacePathsEqual(const QString &a, const QString &b);
    static QStringList deduplicateIds(const QStringList &ids);

    QString m_storagePath;
    QList<OfflineProject> m_projects;
};
