#pragma once

#include "AppSettings.h"
#include "ConfigBackupManager.h"
#include "ProjectInfo.h"

#include <QColor>
#include <QHash>
#include <QList>
#include <QMainWindow>
#include <QPair>

QT_BEGIN_NAMESPACE
class QAction;
class QComboBox;
class QEvent;
class QFileIconProvider;
class QFileInfo;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QSplitter;
class QStackedWidget;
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
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void refresh();
    void onDiscoveryFinished(int generation, const QString &workspaceRoot, const ProjectList &projects);
    void onScanFinished(int generation, const QString &workspaceRoot, const ProjectList &projects);
    void openSettingsDialog();
    void openBackupCenter(int initialTab = 0);
    void openForgeBrowser();
    void openConfigViewer();
    void toggleFileMode(bool enabled);
    void toggleRemoteMode(bool enabled);
    void toggleHiddenFiles();
    void onFileItemExpanded(QTreeWidgetItem *item);
    void showFileContextMenu(const QPoint &pos);
    void showRemoteContextMenu(const QPoint &pos);
    void openSshHost(const QString &alias);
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
    void openGitRemoteDialog();
    void openPendingPushDialog();
    void openKanbanDialog();
    void openProjectHubDialog();
    void copySelectedPath();

private:
    void buildUi();
    void populateGroups();
    void populateProjectList();
    void populateFileTree(const QString &rootPath = QString());
    void populateFileChildren(QTreeWidgetItem *parentItem, const QString &dirPath);
    QTreeWidgetItem *makeFileTreeItem(const QFileInfo &fi);
    void populateRemoteGroups();
    void populateRemoteList();
    void populateRecentList();
    QWidget *makeQuickOpenWidget(const ProjectInfo &info);
    QString selectedProjectPath() const;
    QStringList selectedProjectPaths() const;
    void openProjectWithCommand(const QString &path, const QString &commandTemplate);
    bool isDarkMode() const;
    void updateActionIcons();
    void updateSelectedActionHighlight();
    void updateNavHintBar();
    void updatePendingAction();
    void updateStatusBarSummary();
    void executeSelectedAction();
    void moveSelectionInList(int delta);
    void stepGroupSelection(int delta);
    void focusPane(bool groupsPane);

    static QString formatSize(qint64 bytes);
    static QString formatTimestamp(const QDateTime &dt);
    static QString formatGitStatusText(const ProjectInfo &info);
    static QColor formatGitStatusColor(const ProjectInfo &info, bool darkMode);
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
    QStackedWidget *m_centerStack = nullptr;
    QSplitter *m_mainSplitter = nullptr;
    QTreeWidget *m_projectTree = nullptr;
    QTreeWidget *m_fileTree = nullptr;
    QTreeWidget *m_remoteTree = nullptr;
    QAction *m_fileModeAction = nullptr;
    QAction *m_remoteModeAction = nullptr;
    QAction *m_pendingAction = nullptr;
    QAction *m_kanbanAction = nullptr;
    QAction *m_projectsHubAction = nullptr;
    QAction *m_showHiddenAction = nullptr;
    QListWidget *m_groupIndex = nullptr;
    QListWidget *m_recentList = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_navHintLabel = nullptr;
    QString m_selectedProjectPath;
    int m_selectedActionIndex = 0; // 0=IDE, 1=CLI, 2=Agent, 3=Files
    bool m_fileMode = false;
    bool m_remoteMode = false;
    bool m_showHiddenFiles = false;
    QList<SshHostEntry> m_sshHosts;
    QString m_activeRemoteGroup;
    QFileIconProvider *m_iconProvider = nullptr;
    NavigationKeybindings m_navKeys;
    QList<QPair<QToolButton *, QString>> m_iconButtons;
    QHash<QString, QList<QToolButton *>> m_rowActionButtons;
};
