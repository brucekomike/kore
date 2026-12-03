#pragma once

#include "AppSettings.h"
#include "ProjectInfo.h"

#include <QHash>
#include <QList>
#include <QMainWindow>
#include <QPair>

QT_BEGIN_NAMESPACE
class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;
QT_END_NAMESPACE

// Main workspace window:
// - Left sidebar with group filters and recently opened projects
// - Center list view with git branch/status indicators and inline quick-open actions
// - Toolbar with Refresh, Backup Utils (Repos, SSH, Dotfiles, RustDesk), and Settings
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void refresh();
    void onScanFinished(int generation, const QString &workspaceRoot, const ProjectList &projects);
    void openSettingsDialog();
    void openBackupCenter(int initialTab = 0);
    void filterProjects();
    void onGroupSelected(QListWidgetItem *item);
    void showProjectContextMenu(const QPoint &pos);
    void showRecentContextMenu(const QPoint &pos);
    void removeRecentProject();
    void openInIde();
    void openInTerminal();
    void openInOpenCode();
    void openInFileManager();
    void openRemoteInBrowser();
    void copySelectedPath();

private:
    void buildUi();
    void populateGroups();
    void populateProjectList();
    void populateRecentList();
    QWidget *makeQuickOpenWidget(const ProjectInfo &info);
    QString selectedProjectPath() const;
    void openProjectWithCommand(const QString &path, const QString &commandTemplate);
    void updateActionIcons();
    void updateSelectedActionHighlight();
    void updateNavHintBar();
    void updateStatusBarSummary();
    void executeSelectedAction();
    void moveSelectionInList(int delta);
    void stepGroupSelection(int delta);
    void focusPane(bool groupsPane);

    static QString formatSize(qint64 bytes);
    static QString formatTimestamp(const QDateTime &dt);
    static QString formatGitStatusText(const ProjectInfo &info);
    static QString formatGitStatusTooltip(const ProjectInfo &info);
    static QString normalizeRemoteWebUrl(const QString &remoteUrl);
    static QString shellQuote(const QString &path);

    AppSettings m_settings;
    QString m_workspaceRoot;
    ProjectList m_projects;
    QHash<QString, ProjectInfo> m_projectsByPath;
    QString m_activeGroupFilter;
    int m_scanGeneration = 0;

    QLineEdit *m_searchEdit = nullptr;
    QComboBox *m_statusFilterCombo = nullptr;
    QTreeWidget *m_projectTree = nullptr;
    QListWidget *m_groupIndex = nullptr;
    QListWidget *m_recentList = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_navHintLabel = nullptr;
    QString m_selectedProjectPath;
    int m_selectedActionIndex = 0; // 0=IDE, 1=CLI, 2=Agent, 3=Files
    NavigationKeybindings m_navKeys;
    QList<QPair<QToolButton *, QString>> m_iconButtons;
    QHash<QString, QList<QToolButton *>> m_rowActionButtons;
};
