#pragma once

#include "KanbanManager.h"
#include "ProjectInfo.h"
#include "ProjectPlanManager.h"

#include <QDialog>
#include <QString>

QT_BEGIN_NAMESPACE
class QCloseEvent;
class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;
QT_END_NAMESPACE

class AppSettings;

// Offline-first multi-repo Project Hub dialog backed by ProjectPlanManager
// (<workspace>/.local/kore-deck/projects.json) and sibling KanbanManager.
class ProjectHubDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ProjectHubDialog(const QString &workspaceRoot,
                              const ProjectList &discoveredRepos,
                              AppSettings *settings = nullptr,
                              QWidget *parent = nullptr);
    ~ProjectHubDialog() override = default;

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;

private slots:
    void reloadFromDisk();
    void onProjectSelected(int index);
    void onNewProject();
    void onEditProject();
    void onExportMarkdown();

    // Overview & Repos
    void onAttachBoard();
    void onCreateBoard();
    void onSetDefaultBoard();
    void onUnlinkBoard();
    void onOpenBoard(const QString &boardId = QString());
    void onAddWorkspaceRepos();
    void onAddCustomRepo();
    void onEditRepo();
    void onRemoveRepo();

    // Specs
    void onSpecSelectionChanged();
    void onNewSpec();
    void onCreateLocalSpecFile();
    void onLinkExistingSpecFile();
    void onSaveSpec();
    void onDeleteSpec();

    // Versions & Milestones
    void onAddVersion();
    void onEditVersion();
    void onDeleteVersion();
    void onAddMilestone();
    void onEditMilestone();
    void onDeleteMilestone();

    // Features
    void onAddFeature();
    void onEditFeature();
    void onDeleteFeature();
    void onCreateKanbanCardFromFeature();

    // Task Board
    void onAddLinkedTask();
    void onToggleSelectedTaskDone();
    void onMoveSelectedTaskStack();
    void onOpenFullKanban();

private:
    void buildUi();
    QWidget *buildOverviewTab();
    QWidget *buildSpecsTab();
    QWidget *buildVersionsMilestonesTab();
    QWidget *buildFeaturesTab();
    QWidget *buildScheduleTab();
    QWidget *buildTaskBoardTab();

    void populateProjectCombo(const QString &preferredProjectId = QString());
    void refreshAllTabs();
    void refreshSummary();
    void refreshOverviewTab();
    void refreshSpecsTab();
    void loadSelectedSpecIntoEditor();
    void refreshVersionsMilestonesTab();
    void refreshMilestoneTable();
    void refreshFeatureFilters();
    void refreshFeaturesTab();
    void refreshScheduleTab();
    void refreshTaskBoardTab();

    bool saveProjects();
    bool saveKanban();
    bool isDarkMode() const;
    void applyTheme();
    QString currentProjectId() const;
    const ProjectInfo *matchDiscoveredRepo(const ProjectRepo &repo) const;
    QString repoDisplayName(const OfflineProject &project, const QString &repoId) const;
    QString versionDisplayName(const OfflineProject &project, const QString &versionId) const;
    QString milestoneDisplayName(const OfflineProject &project, const QString &milestoneId) const;
    QString featureDisplayName(const OfflineProject &project, const QString &featureId) const;

    QString m_workspaceRoot;
    ProjectList m_discoveredRepos;
    AppSettings *m_settings = nullptr;
    ProjectPlanManager m_plan;
    KanbanManager m_kanban;
    QString m_activeProjectId;
    QString m_selectedSpecId;
    bool m_populating = false;

    // Top bar
    QComboBox *m_projectCombo = nullptr;
    QPushButton *m_editProjectBtn = nullptr;
    QPushButton *m_exportBtn = nullptr;
    QLabel *m_progressLabel = nullptr;
    QTabWidget *m_tabs = nullptr;

    // Tab 1: Overview & Repos
    QLabel *m_overviewMetaLabel = nullptr;
    QLabel *m_overviewDescLabel = nullptr;
    QTableWidget *m_boardsTable = nullptr;
    QTableWidget *m_reposTable = nullptr;

    // Tab 2: Specs
    QListWidget *m_specsList = nullptr;
    QLineEdit *m_specTitleEdit = nullptr;
    QComboBox *m_specStatusCombo = nullptr;
    QComboBox *m_specVersionCombo = nullptr;
    QLineEdit *m_specFilePathEdit = nullptr;
    QLineEdit *m_specSummaryEdit = nullptr;
    QPlainTextEdit *m_specContentEdit = nullptr;

    // Tab 3: Versions & Milestones
    QTableWidget *m_versionsTable = nullptr;
    QComboBox *m_milestoneVersionFilter = nullptr;
    QTableWidget *m_milestonesTable = nullptr;

    // Tab 4: Features
    QComboBox *m_featureVersionFilter = nullptr;
    QComboBox *m_featureMilestoneFilter = nullptr;
    QComboBox *m_featureRepoFilter = nullptr;
    QComboBox *m_featureStatusFilter = nullptr;
    QTableWidget *m_featuresTable = nullptr;

    // Tab 5: Schedule
    QComboBox *m_scheduleModeCombo = nullptr;
    QComboBox *m_scheduleVersionFilter = nullptr;
    QLabel *m_scheduleSummaryLabel = nullptr;
    QTableWidget *m_scheduleTable = nullptr;

    // Tab 6: Task Board
    QComboBox *m_taskScopeCombo = nullptr;
    QLabel *m_taskSummaryLabel = nullptr;
    QTableWidget *m_tasksTable = nullptr;
};
