#include "MainWindow.h"
#include "BackupCenterDialog.h"
#include "ConfigViewerDialog.h"
#include "GitConfigManager.h"
#include "GitRemoteDialog.h"
#include "ForgeBrowserDialog.h"
#include "KanbanDialog.h"
#include "PendingPushDialog.h"
#include "PendingPushManager.h"
#include "ProjectHubDialog.h"
#include "ProjectScanner.h"
#include "SettingsDialog.h"
#include "WorkspaceResolver.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileIconProvider>
#include <QFont>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QPainter>
#include <QPalette>
#include <QProcess>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QStyledItemDelegate>
#include <QThread>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

namespace {
constexpr int kPathDataRole = Qt::UserRole + 1;
constexpr int kGroupDataRole = Qt::UserRole + 2;
constexpr int kNumericSortRole = Qt::UserRole + 3;

// Preserves the Git Status column's semantic color even when a row is selected.
class GitStatusDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);

        if ((opt.state & QStyle::State_Selected) && !opt.text.isEmpty()) {
            const QVariant fg = index.data(Qt::ForegroundRole);
            if (fg.canConvert<QBrush>()) {
                QColor statusColor = fg.value<QBrush>().color();
                if (statusColor.isValid()) {
                    const QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
                    const QString text = opt.text;
                    opt.text.clear();
                    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

                    // Ensure high-contrast vivid tint on the dark pill when selected
                    if (statusColor.lightness() < 185) {
                        int h = 0, s = 0, l = 0, a = 255;
                        statusColor.getHsl(&h, &s, &l, &a);
                        statusColor = QColor::fromHsl(h, qMin(255, s + 20), 185, a);
                    }

                    const int textWidth = opt.fontMetrics.horizontalAdvance(text);
                    const int padX = 6;
                    const int maxPillWidth = qMax(0, opt.rect.width() - 4);
                    const int pillWidth = qMin(maxPillWidth, textWidth + padX * 2);
                    const QRect pillRect(
                        opt.rect.left() + 2,
                        opt.rect.center().y() - (opt.fontMetrics.height() + 4) / 2,
                        pillWidth,
                        opt.fontMetrics.height() + 4);

                    painter->save();
                    painter->setRenderHint(QPainter::Antialiasing, true);
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(QColor(15, 23, 42, 165));
                    painter->drawRoundedRect(pillRect, 5.0, 5.0);

                    painter->setPen(statusColor);
                    painter->setFont(opt.font);
                    const int innerWidth = qMax(0, pillRect.width() - padX * 2);
                    const QString displayText = (textWidth <= innerWidth)
                                                    ? text
                                                    : opt.fontMetrics.elidedText(text, Qt::ElideRight, innerWidth);
                    painter->drawText(pillRect.adjusted(padX, 0, -padX, 0), Qt::AlignVCenter | Qt::AlignLeft, displayText);
                    painter->restore();
                    return;
                }
            }
        }

        QStyledItemDelegate::paint(painter, option, index);
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        return QStyledItemDelegate::sizeHint(option, index) + QSize(16, 0);
    }
};

QString vscodeCommand()
{
    if (!QStandardPaths::findExecutable(QStringLiteral("code")).isEmpty()) {
        return QStringLiteral("code %1");
    }
#if defined(Q_OS_MACOS)
    if (QFileInfo::exists(QStringLiteral("/Applications/Visual Studio Code.app"))) {
        return QStringLiteral("open -a \"Visual Studio Code\" %1");
    }
#endif
    return QStringLiteral("code %1");
}

QString extractRemoteDomain(const QString &remoteUrl)
{
    const QString trimmed = remoteUrl.trimmed();
    if (trimmed.isEmpty()) {
        return QString();
    }
    if (trimmed.contains(QStringLiteral("://"))) {
        return QUrl(trimmed).host();
    }
    const int at = trimmed.indexOf(QLatin1Char('@'));
    const int colon = trimmed.indexOf(QLatin1Char(':'), at + 1);
    if (colon != -1) {
        const int start = (at != -1) ? (at + 1) : 0;
        return trimmed.mid(start, colon - start);
    }
    return QString();
}
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_iconProvider(new QFileIconProvider())
{
    qRegisterMetaType<ProjectList>("ProjectList");
    m_navKeys = m_settings.navigationKeybindings();
    buildUi();
    const QByteArray savedGeometry = m_settings.windowGeometry(QStringLiteral("main"));
    if (!savedGeometry.isEmpty()) {
        restoreGeometry(savedGeometry);
    }
    const QByteArray savedSplitter = m_settings.windowState(QStringLiteral("mainSplitter"));
    if (m_mainSplitter && !savedSplitter.isEmpty()) {
        m_mainSplitter->restoreState(savedSplitter);
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme) {
        updateActionIcons();
        populateProjectList();
        if (m_fileMode) {
            populateFileTree();
        }
    });
#endif
    refresh();
}

MainWindow::~MainWindow()
{
    ++m_scanGeneration;
    delete m_iconProvider;
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::PaletteChange
        || event->type() == QEvent::ApplicationPaletteChange
        || event->type() == QEvent::StyleChange) {
        updateActionIcons();
        populateProjectList();
        if (m_fileMode) {
            populateFileTree();
        }
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    m_settings.setWindowGeometry(QStringLiteral("main"), saveGeometry());
    if (m_mainSplitter) {
        m_settings.setWindowState(QStringLiteral("mainSplitter"), m_mainSplitter->saveState());
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::buildUi()
{
    setWindowTitle(tr("kore - Workspace & Backup Manager"));
    resize(1080, 680);

    // Top toolbar
    QToolBar *toolBar = addToolBar(tr("Main"));
    toolBar->setMovable(false);
    toolBar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    QAction *refreshAction = toolBar->addAction(tr("Refresh"));
    refreshAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
    refreshAction->setShortcutContext(Qt::WindowShortcut);
    refreshAction->setToolTip(tr("Refresh workspace (%1)").arg(refreshAction->shortcut().toString(QKeySequence::NativeText)));
    addAction(refreshAction);
    connect(refreshAction, &QAction::triggered, this, &MainWindow::refresh);

    // Unified Backup Utils button with dropdown menu
    auto *backupMenu = new QMenu(this);
    backupMenu->addAction(tr("Repo List & Clone Script..."), this, [this]() {
        openBackupCenter(BackupCenterDialog::TabRepos);
    });
    backupMenu->addAction(tr("SSH (~/.ssh)..."), this, [this]() {
        openBackupCenter(BackupCenterDialog::TabSsh);
    });
    backupMenu->addAction(tr("Shell & Git (.bashrc, .zshrc, .gitconfig)..."), this, [this]() {
        openBackupCenter(BackupCenterDialog::TabDotfiles);
    });
    backupMenu->addAction(tr("RustDesk Client..."), this, [this]() {
        openBackupCenter(BackupCenterDialog::TabRustDesk);
    });

    auto *backupButton = new QToolButton(this);
    backupButton->setText(tr("Backup Utils"));
    backupButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    backupButton->setPopupMode(QToolButton::MenuButtonPopup);
    backupButton->setMenu(backupMenu);
    backupButton->setToolTip(tr("Backup & restore Repos, SSH, Shell/Git configs, and RustDesk"));
    connect(backupButton, &QToolButton::clicked, this, [this]() {
        openBackupCenter(BackupCenterDialog::TabRepos);
    });
    toolBar->addWidget(backupButton);

    QAction *viewerAction = toolBar->addAction(tr("View Configs"));
    viewerAction->setToolTip(tr("Inspect .zshrc, .bashrc, .gitconfig, ~/.ssh/config, or any file"));
    connect(viewerAction, &QAction::triggered, this, &MainWindow::openConfigViewer);

    QAction *forgeAction = toolBar->addAction(tr("Git Hosting"));
    forgeAction->setToolTip(tr("Browse projects from authenticated GitHub and GitLab CLI accounts"));
    connect(forgeAction, &QAction::triggered, this, &MainWindow::openForgeBrowser);

    m_fileModeAction = toolBar->addAction(tr("File Mode (F)"));
    m_fileModeAction->setCheckable(true);
    m_fileModeAction->setToolTip(tr("Toggle Finder/Dolphin-style file browser with Git status (F)"));
    connect(m_fileModeAction, &QAction::toggled, this, &MainWindow::toggleFileMode);

    m_remoteModeAction = toolBar->addAction(tr("Remote (R)"));
    m_remoteModeAction->setCheckable(true);
    m_remoteModeAction->setToolTip(tr("Browse SSH hosts grouped by ~/.ssh/config.d/* (R)"));
    connect(m_remoteModeAction, &QAction::toggled, this, &MainWindow::toggleRemoteMode);

    m_pendingAction = toolBar->addAction(tr("Pending (P)"));
    m_pendingAction->setToolTip(tr("Review and approve pending pushes in .local/pendings/ (P)"));
    connect(m_pendingAction, &QAction::triggered, this, &MainWindow::openPendingPushDialog);

    m_kanbanAction = toolBar->addAction(tr("Kanban (K)"));
    m_kanbanAction->setToolTip(tr("Open local Kanban boards for this workspace (K)"));
    connect(m_kanbanAction, &QAction::triggered, this, &MainWindow::openKanbanDialog);

    m_projectsHubAction = toolBar->addAction(tr("Projects (M)"));
    m_projectsHubAction->setToolTip(tr("Open offline multi-repo Projects Hub (M)"));
    connect(m_projectsHubAction, &QAction::triggered, this, &MainWindow::openProjectHubDialog);

    QAction *settingsAction = toolBar->addAction(tr("Settings"));
#if defined(Q_OS_MACOS)
    settingsAction->setShortcut(QKeySequence::Preferences);
    settingsAction->setMenuRole(QAction::PreferencesRole);
#else
    settingsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Comma));
#endif
    connect(settingsAction, &QAction::triggered, this, &MainWindow::openSettingsDialog);

    // Main horizontal splitter: Left Sidebar | Center List View
    auto *splitter = new QSplitter(Qt::Horizontal, this);
    m_mainSplitter = splitter;

    // Left sidebar: Groups + Recently Opened
    auto *sidebar = new QWidget(splitter);
    auto *sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(8, 8, 4, 8);
    sidebarLayout->setSpacing(6);

    auto *groupsTitle = new QLabel(tr("Groups"), sidebar);
    QFont boldFont = groupsTitle->font();
    boldFont.setBold(true);
    groupsTitle->setFont(boldFont);
    sidebarLayout->addWidget(groupsTitle);

    m_groupIndex = new QListWidget(sidebar);
    m_groupIndex->setAlternatingRowColors(false);
    connect(m_groupIndex, &QListWidget::itemClicked, this, &MainWindow::onGroupSelected);
    sidebarLayout->addWidget(m_groupIndex, 2);

    auto *recentTitle = new QLabel(tr("Recently Opened"), sidebar);
    recentTitle->setFont(boldFont);
    sidebarLayout->addWidget(recentTitle);

    m_recentList = new QListWidget(sidebar);
    m_recentList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_recentList, &QListWidget::customContextMenuRequested, this, &MainWindow::showRecentContextMenu);
    connect(m_recentList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        if (item) {
            m_selectedProjectPath = item->data(kPathDataRole).toString();
            openInIde();
        }
    });
    sidebarLayout->addWidget(m_recentList, 1);

    // Center panel: Filter bar + Project List View
    auto *centerPanel = new QWidget(splitter);
    auto *centerLayout = new QVBoxLayout(centerPanel);
    centerLayout->setContentsMargins(4, 8, 8, 8);
    centerLayout->setSpacing(6);

    auto *filterRow = new QHBoxLayout;
    m_searchEdit = new QLineEdit(centerPanel);
    m_searchEdit->setPlaceholderText(tr("Filter projects by name, path, group, or git branch..."));
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &MainWindow::filterProjects);

    auto *findShortcut = new QShortcut(QKeySequence::Find, this);
    connect(findShortcut, &QShortcut::activated, this, [this]() {
        m_searchEdit->setFocus();
        m_searchEdit->selectAll();
    });

#if defined(Q_OS_MACOS)
    QMenu *fileMenu = menuBar()->addMenu(tr("File"));
    QAction *openIdeAction = fileMenu->addAction(tr("Open in IDE"), this, &MainWindow::openInIde);
    openIdeAction->setShortcut(QKeySequence::Open);
    fileMenu->addAction(tr("Open in Terminal"), this, &MainWindow::openInTerminal);
    fileMenu->addAction(tr("Reveal in Finder"), this, &MainWindow::openInFileManager);
    fileMenu->addSeparator();
    fileMenu->addAction(refreshAction);
    fileMenu->addAction(viewerAction);
    fileMenu->addAction(settingsAction);
    fileMenu->addSeparator();
    QAction *closeAction = fileMenu->addAction(tr("Close Window"), this, &QWidget::close);
    closeAction->setShortcut(QKeySequence::Close);
    QAction *quitAction = fileMenu->addAction(tr("Quit"), qApp, &QApplication::quit);
    quitAction->setShortcut(QKeySequence::Quit);
    quitAction->setMenuRole(QAction::QuitRole);

    QMenu *viewMenu = menuBar()->addMenu(tr("View"));
    QAction *projectModeAction = viewMenu->addAction(tr("Project Mode"), this, [this]() {
        m_fileModeAction->setChecked(false);
        m_remoteModeAction->setChecked(false);
    });
    projectModeAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    m_fileModeAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
    viewMenu->addAction(m_fileModeAction);
    m_remoteModeAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_3));
    viewMenu->addAction(m_remoteModeAction);
    viewMenu->addSeparator();
    m_showHiddenAction = viewMenu->addAction(tr("Show Hidden Files"), this, &MainWindow::toggleHiddenFiles);
    m_showHiddenAction->setCheckable(true);
    m_showHiddenAction->setChecked(m_showHiddenFiles);
    m_showHiddenAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Period));

    QMenu *windowMenu = menuBar()->addMenu(tr("Window"));
    QAction *minimizeAction = windowMenu->addAction(tr("Minimize"), this, &QWidget::showMinimized);
    minimizeAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_M));
#endif

    m_statusFilterCombo = new QComboBox(centerPanel);
    m_statusFilterCombo->addItem(tr("All Statuses"), QStringLiteral("all"));
    m_statusFilterCombo->addItem(tr("Dirty Only"), QStringLiteral("dirty"));
    m_statusFilterCombo->addItem(tr("Clean Only"), QStringLiteral("clean"));
    connect(m_statusFilterCombo, &QComboBox::currentIndexChanged, this, &MainWindow::filterProjects);

    filterRow->addWidget(m_searchEdit, 1);
    filterRow->addWidget(m_statusFilterCombo, 0);
    centerLayout->addLayout(filterRow);

    m_projectTree = new QTreeWidget(centerPanel);
    m_projectTree->setColumnCount(6);
    m_projectTree->setHeaderLabels({tr("Project"), tr("Git Status"), tr("Remote"), tr("Updated"), tr("Size"), tr("Quick Open")});
    m_projectTree->setRootIsDecorated(false);
    m_projectTree->setItemsExpandable(false);
    m_projectTree->setUniformRowHeights(true);
    m_projectTree->setAlternatingRowColors(true);
    m_projectTree->setSortingEnabled(true);
    m_projectTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_projectTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_projectTree->setItemDelegateForColumn(1, new GitStatusDelegate(m_projectTree));
    m_projectTree->setStyleSheet(QStringLiteral(
        "QTreeWidget::item { padding: 4px 2px; min-height: 32px; }"));

    QHeaderView *header = m_projectTree->header();
    header->setStretchLastSection(false);
    header->setMinimumSectionSize(50);
    header->setSectionResizeMode(0, QHeaderView::Interactive);
    header->setSectionResizeMode(1, QHeaderView::Interactive);
    header->setSectionResizeMode(2, QHeaderView::Interactive);
    header->setSectionResizeMode(3, QHeaderView::Interactive);
    header->setSectionResizeMode(4, QHeaderView::Interactive);
    header->setSectionResizeMode(5, QHeaderView::Fixed);
    header->resizeSection(0, 230);
    header->resizeSection(1, 280);
    header->resizeSection(2, 120);
    header->resizeSection(3, 130);
    header->resizeSection(4, 80);
    header->resizeSection(5, 168);

    connect(m_projectTree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::showProjectContextMenu);
    connect(m_projectTree, &QTreeWidget::itemSelectionChanged, this, [this]() {
        if (QTreeWidgetItem *item = m_projectTree->currentItem()) {
            m_selectedProjectPath = item->data(0, kPathDataRole).toString();
        }
        updateSelectedActionHighlight();
    });
    connect(m_projectTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int) {
        if (item) {
            m_selectedProjectPath = item->data(0, kPathDataRole).toString();
            openInIde();
        }
    });

    m_centerStack = new QStackedWidget(centerPanel);
    m_centerStack->addWidget(m_projectTree);

    m_fileTree = new QTreeWidget(centerPanel);
    m_fileTree->setColumnCount(4);
    m_fileTree->setHeaderLabels({tr("Name"), tr("Git Status"), tr("Modified"), tr("Size")});
    m_fileTree->setRootIsDecorated(true);
    m_fileTree->setItemsExpandable(true);
    m_fileTree->setUniformRowHeights(true);
    m_fileTree->setAlternatingRowColors(true);
    m_fileTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_fileTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_fileTree->setItemDelegateForColumn(1, new GitStatusDelegate(m_fileTree));
    m_fileTree->setStyleSheet(QStringLiteral(
        "QTreeWidget::item { padding: 3px 2px; min-height: 26px; }"));
    QHeaderView *fileHeader = m_fileTree->header();
    fileHeader->setStretchLastSection(false);
    fileHeader->setMinimumSectionSize(50);
    fileHeader->setSectionResizeMode(0, QHeaderView::Interactive);
    fileHeader->setSectionResizeMode(1, QHeaderView::Interactive);
    fileHeader->setSectionResizeMode(2, QHeaderView::Interactive);
    fileHeader->setSectionResizeMode(3, QHeaderView::Interactive);
    fileHeader->resizeSection(0, 300);
    fileHeader->resizeSection(1, 300);
    fileHeader->resizeSection(2, 140);
    fileHeader->resizeSection(3, 90);

    connect(m_fileTree, &QTreeWidget::itemExpanded, this, &MainWindow::onFileItemExpanded);
    connect(m_fileTree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::showFileContextMenu);
    connect(m_fileTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int) {
        if (!item) {
            return;
        }
        const QString path = item->data(0, kPathDataRole).toString();
        if (QFileInfo(path).isDir()) {
            item->setExpanded(!item->isExpanded());
        } else {
            ConfigViewerDialog dlg(path, this);
            dlg.exec();
        }
    });

    m_centerStack->addWidget(m_fileTree);

    m_remoteTree = new QTreeWidget(centerPanel);
    m_remoteTree->setColumnCount(5);
    m_remoteTree->setHeaderLabels({tr("Host"), tr("Group"), tr("Address"), tr("Identity / Source"), tr("Connect")});
    m_remoteTree->setRootIsDecorated(false);
    m_remoteTree->setItemsExpandable(false);
    m_remoteTree->setUniformRowHeights(true);
    m_remoteTree->setAlternatingRowColors(true);
    m_remoteTree->setSortingEnabled(true);
    m_remoteTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_remoteTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_remoteTree->setStyleSheet(QStringLiteral(
        "QTreeWidget::item { padding: 4px 2px; min-height: 30px; }"));
    QHeaderView *remoteHeader = m_remoteTree->header();
    remoteHeader->setStretchLastSection(false);
    remoteHeader->setMinimumSectionSize(50);
    remoteHeader->setSectionResizeMode(0, QHeaderView::Interactive);
    remoteHeader->setSectionResizeMode(1, QHeaderView::Interactive);
    remoteHeader->setSectionResizeMode(2, QHeaderView::Interactive);
    remoteHeader->setSectionResizeMode(3, QHeaderView::Interactive);
    remoteHeader->setSectionResizeMode(4, QHeaderView::Fixed);
    remoteHeader->resizeSection(0, 170);
    remoteHeader->resizeSection(1, 130);
    remoteHeader->resizeSection(2, 240);
    remoteHeader->resizeSection(3, 180);
    remoteHeader->resizeSection(4, 110);

    connect(m_remoteTree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::showRemoteContextMenu);
    connect(m_remoteTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int) {
        if (item) {
            openSshHost(item->data(0, kPathDataRole).toString());
        }
    });
    m_centerStack->addWidget(m_remoteTree);

    centerLayout->addWidget(m_centerStack, 1);

    m_navHintLabel = new QLabel(centerPanel);
    m_navHintLabel->setWordWrap(false);
    m_navHintLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_navHintLabel->setStyleSheet(QStringLiteral(
        "QLabel { font-size: 11px; padding: 2px 4px; }"));
    centerLayout->addWidget(m_navHintLabel, 0);

    splitter->addWidget(sidebar);
    splitter->addWidget(centerPanel);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({230, 850});

    setCentralWidget(splitter);

    m_statusLabel = new QLabel(this);
    statusBar()->addWidget(m_statusLabel);

    m_groupIndex->installEventFilter(this);
    m_projectTree->installEventFilter(this);
    m_fileTree->installEventFilter(this);
    m_remoteTree->installEventFilter(this);
    m_recentList->installEventFilter(this);
    m_searchEdit->installEventFilter(this);
    m_statusFilterCombo->installEventFilter(this);

    updateNavHintBar();
    m_projectTree->setFocus();
}

void MainWindow::refresh()
{
    if (m_remoteMode) {
        m_sshHosts = ConfigBackupManager::parseSshHosts();
        populateRemoteGroups();
        populateRemoteList();
    }
    const int gen = ++m_scanGeneration;
    const QString root = WorkspaceResolver::resolve(m_settings.workspaceOverride());
    const int depth = m_settings.scanDepth();
    m_workspaceRoot = root;
    updatePendingAction();
    m_statusLabel->setText(tr("Discovering repos (depth %1) in %2...").arg(depth).arg(root));

    QThread *worker = QThread::create([this, gen, root, depth]() {
        // Phase 1: fast filesystem discovery so groups & projects show up immediately
        ProjectList discovered = ProjectScanner::discoverProjects(root, depth);
        QMetaObject::invokeMethod(this, [this, gen, root, discovered]() {
            onDiscoveryFinished(gen, root, discovered);
        }, Qt::QueuedConnection);

        // Phase 2: populate git status, commit timestamps, and sizes
        for (ProjectInfo &info : discovered) {
            if (gen != m_scanGeneration) {
                return;
            }
            ProjectScanner::populateProjectDetails(info);
        }
        QMetaObject::invokeMethod(this, [this, gen, root, discovered]() {
            onScanFinished(gen, root, discovered);
        }, Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void MainWindow::onDiscoveryFinished(int generation, const QString &workspaceRoot, const ProjectList &projects)
{
    if (generation != m_scanGeneration) {
        return;
    }

    m_workspaceRoot = workspaceRoot;
    m_projects = projects;
    m_projectsByPath.clear();
    for (const ProjectInfo &info : m_projects) {
        ProjectInfo copy = info;
        copy.lastOpenTime = m_settings.lastOpenTime(info.path);
        m_projectsByPath.insert(info.path, copy);
    }

    populateGroups();
    populateProjectList();
    populateRecentList();
    m_statusLabel->setText(tr("Workspace: %1  |  %2 projects  |  checking git status...")
                               .arg(m_workspaceRoot)
                               .arg(m_projects.size()));
}

void MainWindow::onScanFinished(int generation, const QString &workspaceRoot, const ProjectList &projects)
{
    if (generation != m_scanGeneration) {
        return;
    }

    m_workspaceRoot = workspaceRoot;
    m_projects = projects;
    m_projectsByPath.clear();
    for (const ProjectInfo &info : m_projects) {
        ProjectInfo copy = info;
        copy.lastOpenTime = m_settings.lastOpenTime(info.path);
        m_projectsByPath.insert(info.path, copy);
    }

    populateGroups();
    populateProjectList();
    if (m_fileMode) {
        populateFileTree();
    }
    populateRecentList();
    updateStatusBarSummary();
}

void MainWindow::updateStatusBarSummary()
{
    int dirtyCount = 0;
    for (const ProjectInfo &info : m_projects) {
        if (info.isGitRepo && info.isGitDirty()) {
            ++dirtyCount;
        }
    }
    m_statusLabel->setText(tr("Workspace: %1  |  %2 projects  |  %3 dirty")
                               .arg(m_workspaceRoot)
                               .arg(m_projects.size())
                               .arg(dirtyCount));
}

void MainWindow::populateGroups()
{
    m_groupIndex->clear();

    QHash<QString, int> counts;
    int rootCount = 0;
    for (const ProjectInfo &info : m_projects) {
        if (info.group.isEmpty()) {
            ++rootCount;
        } else {
            counts[info.group] += 1;
        }
    }

    auto *allItem = new QListWidgetItem(tr("All Projects (%1)").arg(m_projects.size()), m_groupIndex);
    allItem->setData(kGroupDataRole, QString());

    if (rootCount > 0) {
        auto *rootItem = new QListWidgetItem(tr("(root) (%1)").arg(rootCount), m_groupIndex);
        rootItem->setData(kGroupDataRole, QStringLiteral("__root__"));
    }

    QStringList groupNames = counts.keys();
    groupNames.sort(Qt::CaseInsensitive);
    for (const QString &group : groupNames) {
        auto *item = new QListWidgetItem(QStringLiteral("%1 (%2)").arg(group).arg(counts.value(group)), m_groupIndex);
        item->setData(kGroupDataRole, group);
        item->setToolTip(group);
    }

    // Restore selection
    for (int i = 0; i < m_groupIndex->count(); ++i) {
        if (m_groupIndex->item(i)->data(kGroupDataRole).toString() == m_activeGroupFilter) {
            m_groupIndex->setCurrentRow(i);
            return;
        }
    }
    m_activeGroupFilter.clear();
    m_groupIndex->setCurrentRow(0);
}

void MainWindow::onGroupSelected(QListWidgetItem *item)
{
    if (!item) {
        return;
    }
    if (m_remoteMode) {
        m_activeRemoteGroup = item->data(kGroupDataRole).toString();
        populateRemoteList();
        return;
    }
    m_activeGroupFilter = item->data(kGroupDataRole).toString();
    populateProjectList();
    if (m_fileMode) {
        populateFileTree();
    }
}

void MainWindow::filterProjects()
{
    if (m_remoteMode) {
        populateRemoteList();
    } else if (m_fileMode) {
        populateFileTree();
    } else {
        populateProjectList();
    }
}

void MainWindow::populateProjectList()
{
    m_iconButtons.clear();
    m_rowActionButtons.clear();
    m_projectTree->setSortingEnabled(false);
    m_projectTree->clear();

    const QString query = m_searchEdit ? m_searchEdit->text().trimmed().toLower() : QString();
    const QString statusMode = m_statusFilterCombo ? m_statusFilterCombo->currentData().toString() : QStringLiteral("all");
    const bool darkMode = isDarkMode();

    for (const ProjectInfo &info : m_projectsByPath) {
        if (m_activeGroupFilter == QLatin1String("__root__")) {
            if (!info.group.isEmpty()) {
                continue;
            }
        } else if (!m_activeGroupFilter.isEmpty() && info.group != m_activeGroupFilter) {
            continue;
        }

        if (statusMode == QLatin1String("dirty") && (!info.isGitRepo || !info.isGitDirty())) {
            continue;
        }
        if (statusMode == QLatin1String("clean") && (!info.isGitRepo || info.isGitDirty())) {
            continue;
        }

        if (!query.isEmpty()) {
            const bool matches = info.name.toLower().contains(query)
                                 || info.relativePath.toLower().contains(query)
                                 || info.group.toLower().contains(query)
                                 || info.gitBranch.toLower().contains(query)
                                 || info.gitRemoteUrl.toLower().contains(query);
            if (!matches) {
                continue;
            }
        }

        auto *item = new QTreeWidgetItem(m_projectTree);
        const QString displayProject = info.group.isEmpty()
                                           ? info.name
                                           : QStringLiteral("%1  (%2)").arg(info.name, info.group);
        item->setText(0, displayProject);
        item->setData(0, kPathDataRole, info.path);
        item->setToolTip(0, info.path);

        QFont nameFont = item->font(0);
        nameFont.setBold(true);
        item->setFont(0, nameFont);

        item->setText(1, formatGitStatusText(info));
        item->setForeground(1, formatGitStatusColor(info, darkMode));
        item->setToolTip(1, formatGitStatusTooltip(info));

        const QString remoteDomain = extractRemoteDomain(info.gitRemoteUrl);
        item->setText(2, remoteDomain);
        if (!info.gitRemoteUrl.isEmpty()) {
            item->setToolTip(2, info.gitRemoteUrl);
        }

        item->setText(3, formatTimestamp(info.lastUpdateTime));
        item->setData(3, kNumericSortRole, info.lastUpdateTime.isValid() ? info.lastUpdateTime.toSecsSinceEpoch() : 0);

        item->setText(4, formatSize(info.sizeBytes));
        item->setTextAlignment(4, Qt::AlignRight | Qt::AlignVCenter);
        item->setData(4, kNumericSortRole, info.sizeBytes);

        m_projectTree->setItemWidget(item, 5, makeQuickOpenWidget(info));
    }

    m_projectTree->setSortingEnabled(true);
    m_projectTree->sortByColumn(0, Qt::AscendingOrder);
    if (m_projectTree->topLevelItemCount() > 0 && !m_projectTree->currentItem()) {
        m_projectTree->setCurrentItem(m_projectTree->topLevelItem(0));
    }
    updateActionIcons();
    updateSelectedActionHighlight();
}

QWidget *MainWindow::makeQuickOpenWidget(const ProjectInfo &info)
{
    auto *container = new QWidget(m_projectTree);
    auto *layout = new QHBoxLayout(container);
    layout->setContentsMargins(4, 2, 4, 2);
    layout->setSpacing(2);

    QList<QToolButton *> rowButtons;
    auto addBtn = [this, container, layout, &info, &rowButtons](const QString &tip, const QString &iconPath, int actionIndex, auto slot) {
        auto *button = new QToolButton(container);
        button->setFixedSize(26, 26);
        button->setIconSize(QSize(20, 20));
        button->setAutoRaise(true);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(tip);
        button->setAccessibleName(tip);
        button->setStyleSheet(QStringLiteral(
            "QToolButton { border: 1px solid transparent; border-radius: 4px; background: transparent; }"
            "QToolButton:hover { background: palette(alternate-base); }"
            "QToolButton:pressed { background: palette(midlight); }"));
        m_iconButtons.append({button, iconPath});
        rowButtons.append(button);
        connect(button, &QToolButton::clicked, this, [this, path = info.path, actionIndex, slot]() {
            m_selectedProjectPath = path;
            m_selectedActionIndex = actionIndex;
            updateSelectedActionHighlight();
            updateNavHintBar();
            (this->*slot)();
        });
        layout->addWidget(button);
    };

    addBtn(tr("Open in IDE"), QStringLiteral(":/icons/ide.svg"), 0, &MainWindow::openInIde);
    addBtn(tr("Open in CLI / Terminal"), QStringLiteral(":/icons/cli.svg"), 1, &MainWindow::openInTerminal);
    addBtn(tr("Open in Agent IDE"), QStringLiteral(":/icons/agent.svg"), 2, &MainWindow::openInOpenCode);
    addBtn(tr("Open in File Manager"), QStringLiteral(":/icons/files.svg"), 3, &MainWindow::openInFileManager);
    m_rowActionButtons.insert(info.path, rowButtons);

    auto *moreBtn = new QToolButton(container);
    moreBtn->setFixedSize(24, 26);
    moreBtn->setText(QStringLiteral("⋯"));
    moreBtn->setAutoRaise(true);
    moreBtn->setCursor(Qt::PointingHandCursor);
    moreBtn->setToolTip(tr("More quick open options"));
    connect(moreBtn, &QToolButton::clicked, this, [this, path = info.path, moreBtn]() {
        m_selectedProjectPath = path;
        QMenu menu(this);
        menu.addAction(tr("Open in IDE"), this, &MainWindow::openInIde);
        menu.addAction(tr("Open in CLI"), this, &MainWindow::openInTerminal);
        menu.addAction(tr("Open in Agent"), this, &MainWindow::openInOpenCode);
        menu.addAction(tr("Open in File Manager"), this, &MainWindow::openInFileManager);
        const ProjectInfo pInfo = m_projectsByPath.value(path);
        const QString webUrl = normalizeRemoteWebUrl(pInfo.gitRemoteUrl);
        if (!webUrl.isEmpty()) {
            menu.addSeparator();
            menu.addAction(tr("Open Remote in Browser"), this, &MainWindow::openRemoteInBrowser);
        }
        menu.addSeparator();
        menu.addAction(tr("Copy Path"), this, &MainWindow::copySelectedPath);
        menu.exec(moreBtn->mapToGlobal(QPoint(0, moreBtn->height())));
    });
    layout->addWidget(moreBtn);
    layout->addStretch();
    return container;
}

bool MainWindow::isDarkMode() const
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme != Qt::ColorScheme::Unknown) {
        return scheme == Qt::ColorScheme::Dark;
    }
#endif
    return palette().color(QPalette::Window).lightness() < 128;
}

void MainWindow::updateActionIcons()
{
    const bool darkMode = isDarkMode();
    for (const auto &[button, path] : m_iconButtons) {
        if (button) {
            QString iconPath = path;
            if (darkMode) {
                iconPath.replace(QStringLiteral(":/icons/"), QStringLiteral(":/icons/dark/"));
            }
            button->setIcon(QIcon(iconPath));
        }
    }
}

void MainWindow::populateRecentList()
{
    m_recentList->clear();
    const QStringList recent = m_settings.recentProjects(8);
    for (const QString &path : recent) {
        const ProjectInfo info = m_projectsByPath.value(path);
        const QString label = info.name.isEmpty() ? QFileInfo(path).fileName() : info.name;
        auto *item = new QListWidgetItem(label, m_recentList);
        item->setData(kPathDataRole, path);
        item->setToolTip(path);
    }
}

QString MainWindow::selectedProjectPath() const
{
    if (m_recentList && m_recentList->hasFocus() && m_recentList->currentItem()) {
        return m_recentList->currentItem()->data(kPathDataRole).toString();
    }
    if (!m_selectedProjectPath.isEmpty()) {
        return m_selectedProjectPath;
    }
    if (m_projectTree && m_projectTree->currentItem()) {
        return m_projectTree->currentItem()->data(0, kPathDataRole).toString();
    }
    if (m_recentList && m_recentList->currentItem()) {
        return m_recentList->currentItem()->data(kPathDataRole).toString();
    }
    return QString();
}

QStringList MainWindow::selectedProjectPaths() const
{
    if (m_recentList && m_recentList->hasFocus() && m_recentList->currentItem()) {
        const QString p = m_recentList->currentItem()->data(kPathDataRole).toString();
        return p.isEmpty() ? QStringList{} : QStringList{p};
    }
    if (m_projectTree && !m_projectTree->selectedItems().isEmpty()) {
        QStringList paths;
        const QList<QTreeWidgetItem *> items = m_projectTree->selectedItems();
        paths.reserve(items.size());
        for (QTreeWidgetItem *item : items) {
            const QString p = item->data(0, kPathDataRole).toString();
            if (!p.isEmpty() && !paths.contains(p)) {
                paths.append(p);
            }
        }
        if (!paths.isEmpty()) {
            return paths;
        }
    }
    const QString single = selectedProjectPath();
    return single.isEmpty() ? QStringList{} : QStringList{single};
}

void MainWindow::openProjectWithCommand(const QString &path, const QString &commandTemplate)
{
    if (path.isEmpty()) {
        return;
    }
    const QString command = QString(commandTemplate).arg(shellQuote(path));
#if defined(Q_OS_WIN)
    QProcess::startDetached(QStringLiteral("cmd"), {QStringLiteral("/C"), command});
#else
    QProcess::startDetached(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), command});
#endif
    m_settings.recordOpened(path);
    populateRecentList();
}

void MainWindow::openInIde()
{
    for (const QString &path : selectedProjectPaths()) {
        openProjectWithCommand(path, m_settings.ideCommand());
    }
}

void MainWindow::openInTerminal()
{
    for (const QString &path : selectedProjectPaths()) {
        openProjectWithCommand(path, m_settings.terminalCommand());
    }
}

void MainWindow::openInOpenCode()
{
    for (const QString &path : selectedProjectPaths()) {
        openProjectWithCommand(path, m_settings.openCodeCommand());
    }
}

void MainWindow::openInFileManager()
{
    for (const QString &path : selectedProjectPaths()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    }
}

void MainWindow::openRemoteInBrowser()
{
    const ProjectInfo info = m_projectsByPath.value(selectedProjectPath());
    const QString webUrl = normalizeRemoteWebUrl(info.gitRemoteUrl);
    if (!webUrl.isEmpty()) {
        QDesktopServices::openUrl(QUrl(webUrl));
    }
}

void MainWindow::openGitRemoteDialog()
{
    ProjectInfo info;
    if (m_fileMode) {
        QTreeWidgetItem *cur = m_fileTree ? m_fileTree->currentItem() : nullptr;
        if (!cur) {
            return;
        }
        const QString rawPath = cur->data(0, kPathDataRole).toString();
        if (rawPath.isEmpty()) {
            return;
        }
        const QFileInfo fi(rawPath);
        QDir dir = fi.isDir() ? QDir(fi.absoluteFilePath()) : fi.dir();
        QString repoPath;
        while (true) {
            if (ProjectScanner::isGitRepository(dir.absolutePath())) {
                repoPath = dir.absolutePath();
                break;
            }
            if (!m_workspaceRoot.isEmpty() && dir.absolutePath() == QDir(m_workspaceRoot).absolutePath()) {
                break;
            }
            if (!dir.cdUp()) {
                break;
            }
        }
        if (repoPath.isEmpty()) {
            statusBar()->showMessage(tr("%1 is not inside a Git repository.").arg(fi.fileName()), 3000);
            return;
        }
        if (m_projectsByPath.contains(repoPath)) {
            info = m_projectsByPath.value(repoPath);
        } else {
            info.name = QFileInfo(repoPath).fileName();
            info.path = repoPath;
            info.relativePath = m_workspaceRoot.isEmpty()
                                    ? info.name
                                    : QDir(m_workspaceRoot).relativeFilePath(repoPath);
            info.isGitRepo = true;
            ProjectScanner::populateProjectDetails(info);
        }
    } else {
        const QString path = selectedProjectPath();
        if (path.isEmpty() || !m_projectsByPath.contains(path)) {
            return;
        }
        info = m_projectsByPath.value(path);
        if (!info.isGitRepo) {
            statusBar()->showMessage(tr("%1 is not a Git repository.").arg(info.name), 3000);
            return;
        }
    }

    GitRemoteDialog dialog(m_workspaceRoot, info, this);
    dialog.exec();
    if (dialog.hasChanges()) {
        refresh();
    }
}

void MainWindow::openPendingPushDialog()
{
    if (m_workspaceRoot.isEmpty()) {
        return;
    }
    PendingPushDialog dialog(m_workspaceRoot, this);
    dialog.exec();
    updatePendingAction();
    updateNavHintBar();
    if (dialog.hasChanges()) {
        refresh();
    }
}

void MainWindow::openKanbanDialog()
{
    KanbanDialog dialog(m_workspaceRoot, &m_settings, this);
    dialog.exec();
}

void MainWindow::openProjectHubDialog()
{
    ProjectHubDialog dialog(m_workspaceRoot, m_projects, &m_settings, this);
    dialog.exec();
}

void MainWindow::updatePendingAction()
{
    if (!m_pendingAction) {
        return;
    }
    const int count = PendingPushManager::countPendings(m_workspaceRoot);
    m_pendingAction->setText(count > 0 ? tr("Pending (P) [%1]").arg(count) : tr("Pending (P)"));
}

void MainWindow::copySelectedPath()
{
    const QStringList paths = selectedProjectPaths();
    if (!paths.isEmpty()) {
        QApplication::clipboard()->setText(paths.join(QLatin1Char('\n')));
        if (paths.size() == 1) {
            statusBar()->showMessage(tr("Copied path: %1").arg(paths.first()), 3000);
        } else {
            statusBar()->showMessage(tr("Copied %1 paths").arg(paths.size()), 3000);
        }
    }
}

void MainWindow::showProjectContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_projectTree->itemAt(pos);
    if (!item) {
        return;
    }
    if (!item->isSelected()) {
        m_projectTree->setCurrentItem(item);
    }
    m_selectedProjectPath = item->data(0, kPathDataRole).toString();

    QMenu menu(this);
    menu.addAction(tr("Open in IDE"), this, &MainWindow::openInIde);
    menu.addAction(tr("Open in CLI"), this, &MainWindow::openInTerminal);
    menu.addAction(tr("Open in Agent"), this, &MainWindow::openInOpenCode);
    menu.addAction(tr("Open in File Manager"), this, &MainWindow::openInFileManager);

    const ProjectInfo info = m_projectsByPath.value(m_selectedProjectPath);
    if (info.isGitRepo) {
        menu.addSeparator();
        menu.addAction(tr("Remote Config && Push... (G)"), this, &MainWindow::openGitRemoteDialog);
        if (!normalizeRemoteWebUrl(info.gitRemoteUrl).isEmpty()) {
            menu.addAction(tr("Open Remote in Browser"), this, &MainWindow::openRemoteInBrowser);
        }
        QAction *skipRepoAct = menu.addAction(tr("Skip Repo in workspace-clean"));
        skipRepoAct->setCheckable(true);
        skipRepoAct->setChecked(GitConfigManager::isRepoSkipped(m_workspaceRoot, info.relativePath, WorkspaceSkipRuleType::SkipRepo));
        connect(skipRepoAct, &QAction::toggled, this, [this, info](bool checked) {
            QString err;
            if (!GitConfigManager::setRepoSkipEntry(m_workspaceRoot, info.relativePath, WorkspaceSkipRuleType::SkipRepo, checked, &err)) {
                QMessageBox::warning(this, tr("Skip Config Error"), err);
            } else {
                statusBar()->showMessage(checked ? tr("Added skip-repo %1").arg(info.relativePath) : tr("Removed skip-repo %1").arg(info.relativePath), 3000);
            }
        });
        QAction *skipBranchAct = menu.addAction(tr("Skip Branch Review in workspace-clean"));
        skipBranchAct->setCheckable(true);
        skipBranchAct->setChecked(GitConfigManager::isRepoSkipped(m_workspaceRoot, info.relativePath, WorkspaceSkipRuleType::SkipBranchReview));
        connect(skipBranchAct, &QAction::toggled, this, [this, info](bool checked) {
            QString err;
            if (!GitConfigManager::setRepoSkipEntry(m_workspaceRoot, info.relativePath, WorkspaceSkipRuleType::SkipBranchReview, checked, &err)) {
                QMessageBox::warning(this, tr("Skip Config Error"), err);
            } else {
                statusBar()->showMessage(checked ? tr("Added skip-branch-review %1").arg(info.relativePath) : tr("Removed skip-branch-review %1").arg(info.relativePath), 3000);
            }
        });
    }
    menu.addSeparator();
    menu.addAction(tr("Copy Path"), this, &MainWindow::copySelectedPath);
    menu.exec(m_projectTree->viewport()->mapToGlobal(pos));
}

void MainWindow::showRecentContextMenu(const QPoint &pos)
{
    QListWidgetItem *item = m_recentList->itemAt(pos);
    if (!item) {
        return;
    }
    m_recentList->setCurrentItem(item);
    m_selectedProjectPath = item->data(kPathDataRole).toString();

    QMenu menu(this);
    menu.addAction(tr("Open in IDE"), this, &MainWindow::openInIde);
    menu.addAction(tr("Open in CLI"), this, &MainWindow::openInTerminal);
    menu.addAction(tr("Open in Agent"), this, &MainWindow::openInOpenCode);
    menu.addAction(tr("Open in File Manager"), this, &MainWindow::openInFileManager);
    menu.addSeparator();
    menu.addAction(tr("Remove from Recent"), this, &MainWindow::removeRecentProject);
    menu.exec(m_recentList->viewport()->mapToGlobal(pos));
}

void MainWindow::removeRecentProject()
{
    if (!m_recentList->currentItem()) {
        return;
    }
    m_settings.removeRecentProject(m_recentList->currentItem()->data(kPathDataRole).toString());
    populateRecentList();
}

void MainWindow::openSettingsDialog()
{
    SettingsDialog dialog(&m_settings, m_workspaceRoot, this);
    if (dialog.exec() == QDialog::Accepted) {
        m_navKeys = m_settings.navigationKeybindings();
        updateNavHintBar();
        refresh();
    }
}

void MainWindow::openBackupCenter(int initialTab)
{
    BackupCenterDialog dialog(m_workspaceRoot, m_projects, initialTab, this);
    dialog.exec();
}

void MainWindow::openForgeBrowser()
{
    ForgeBrowserDialog dialog(this);
    dialog.exec();
}

void MainWindow::openConfigViewer()
{
    ConfigViewerDialog dialog(QString(), this);
    dialog.exec();
}

QString MainWindow::formatSize(qint64 bytes)
{
    constexpr qint64 kKiB = 1024;
    constexpr qint64 kMiB = kKiB * 1024;
    constexpr qint64 kGiB = kMiB * 1024;

    if (bytes >= kGiB) {
        return QStringLiteral("%1 GiB").arg(static_cast<double>(bytes) / kGiB, 0, 'f', 2);
    }
    if (bytes >= kMiB) {
        return QStringLiteral("%1 MiB").arg(static_cast<double>(bytes) / kMiB, 0, 'f', 2);
    }
    if (bytes >= kKiB) {
        return QStringLiteral("%1 KiB").arg(static_cast<double>(bytes) / kKiB, 0, 'f', 1);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

QString MainWindow::formatTimestamp(const QDateTime &dt)
{
    if (!dt.isValid()) {
        return tr("never");
    }
    return dt.toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QString MainWindow::formatGitStatusText(const ProjectInfo &info)
{
    if (!info.isGitRepo) {
        return tr("not a git repo");
    }
    const QString branch = info.gitBranch.isEmpty() ? QStringLiteral("HEAD") : info.gitBranch;
    QStringList changeParts;
    if (info.gitStagedCount > 0) {
        changeParts.append(tr("%1 staged").arg(info.gitStagedCount));
    }
    if (info.gitModifiedCount > 0) {
        changeParts.append(tr("%1 modified").arg(info.gitModifiedCount));
    }
    if (info.gitUntrackedCount > 0) {
        changeParts.append(tr("%1 untracked").arg(info.gitUntrackedCount));
    }

    QStringList syncParts;
    if (info.gitAhead > 0) {
        syncParts.append(tr("↑%1 ahead").arg(info.gitAhead));
    }
    if (info.gitBehind > 0) {
        syncParts.append(tr("↓%1 behind").arg(info.gitBehind));
    }

    if (changeParts.isEmpty()) {
        if (syncParts.isEmpty()) {
            return tr("%1  •  ✓ clean").arg(branch);
        }
        return tr("%1  •  ✓ clean  •  %2").arg(branch, syncParts.join(QStringLiteral(", ")));
    }
    QStringList allParts = changeParts + syncParts;
    return tr("%1  •  ● %2").arg(branch, allParts.join(QStringLiteral(", ")));
}

QColor MainWindow::formatGitStatusColor(const ProjectInfo &info, bool darkMode)
{
    if (!info.isGitRepo) {
        return darkMode ? QColor(0x8e, 0x8e, 0x93) : QColor(0x6e, 0x6e, 0x73);
    }
    if (info.gitModifiedCount > 0) {
        return darkMode ? QColor(0xff, 0xb3, 0x40) : QColor(0xc2, 0x62, 0x00);
    }
    if (info.gitUntrackedCount > 0) {
        return darkMode ? QColor(0xff, 0x78, 0x75) : QColor(0xc9, 0x3b, 0x3b);
    }
    if (info.gitStagedCount > 0) {
        return darkMode ? QColor(0x4d, 0xd0, 0xe1) : QColor(0x00, 0x7c, 0x91);
    }
    if (info.gitBehind > 0) {
        return darkMode ? QColor(0xb3, 0x88, 0xff) : QColor(0x6b, 0x3f, 0xa0);
    }
    if (info.gitAhead > 0) {
        return darkMode ? QColor(0x64, 0xb5, 0xf6) : QColor(0x15, 0x65, 0xc0);
    }
    return darkMode ? QColor(0x66, 0xbb, 0x6a) : QColor(0x1e, 0x7e, 0x34);
}

QString MainWindow::formatGitStatusTooltip(const ProjectInfo &info)
{
    if (!info.isGitRepo) {
        return tr("Not a Git repository");
    }
    QStringList lines;
    lines << tr("Branch: %1").arg(info.gitBranch.isEmpty() ? QStringLiteral("HEAD") : info.gitBranch);
    if (!info.gitCommit.isEmpty()) {
        lines << tr("Commit: %1").arg(info.gitCommit);
    }
    lines << tr("Staged: %1 | Modified: %2 | Untracked: %3")
                 .arg(info.gitStagedCount)
                 .arg(info.gitModifiedCount)
                 .arg(info.gitUntrackedCount);
    if (info.gitAhead > 0 || info.gitBehind > 0) {
        lines << tr("Tracking: ahead %1, behind %2").arg(info.gitAhead).arg(info.gitBehind);
    }
    if (!info.gitRemoteUrl.isEmpty()) {
        lines << tr("Remote: %1").arg(info.gitRemoteUrl);
    }
    return lines.join(QLatin1Char('\n'));
}

QString MainWindow::normalizeRemoteWebUrl(const QString &remoteUrl)
{
    QString url = remoteUrl.trimmed();
    if (url.isEmpty()) {
        return QString();
    }
    if (url.startsWith(QStringLiteral("git@"))) {
        // git@github.com:user/repo.git -> https://github.com/user/repo
        url = url.mid(4);
        const int colon = url.indexOf(QLatin1Char(':'));
        if (colon != -1) {
            url.replace(colon, 1, QLatin1Char('/'));
            url.prepend(QStringLiteral("https://"));
        }
    }
    if (url.endsWith(QStringLiteral(".git"))) {
        url.chop(4);
    }
    if (url.startsWith(QStringLiteral("http://")) || url.startsWith(QStringLiteral("https://"))) {
        return url;
    }
    return QString();
}

QString MainWindow::shellQuote(const QString &path)
{
#if defined(Q_OS_WIN)
    QString escaped = path;
    escaped.replace(QLatin1String("\""), QLatin1String("\"\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
#else
    QString escaped = path;
    escaped.replace(QLatin1String("'"), QLatin1String("'\\''"));
    return QLatin1Char('\'') + escaped + QLatin1Char('\'');
#endif
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::KeyPress) {
        return QMainWindow::eventFilter(watched, event);
    }

    auto *keyEvent = static_cast<QKeyEvent *>(event);
    const int key = keyEvent->key();
    const Qt::KeyboardModifiers mods = keyEvent->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);

    // Inside search box: let normal typing through; Esc or Enter/Down returns to project list.
    if (watched == m_searchEdit) {
        if (key == Qt::Key_Escape) {
            if (!m_searchEdit->text().isEmpty()) {
                m_searchEdit->clear();
            } else {
                focusPane(false);
            }
            return true;
        }
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Down) {
            focusPane(false);
            return true;
        }
        return QMainWindow::eventFilter(watched, event);
    }

    if (keyEvent->matches(QKeySequence::Copy)) {
        if (m_remoteMode) {
            QStringList cmds;
            const QList<QTreeWidgetItem *> selected = m_remoteTree->selectedItems();
            for (QTreeWidgetItem *item : selected) {
                const QString alias = item->data(0, kPathDataRole).toString();
                if (!alias.isEmpty()) {
                    cmds.append(QStringLiteral("ssh %1").arg(alias));
                }
            }
            if (cmds.isEmpty()) {
                if (QTreeWidgetItem *cur = m_remoteTree->currentItem()) {
                    cmds.append(QStringLiteral("ssh %1").arg(cur->data(0, kPathDataRole).toString()));
                }
            }
            if (!cmds.isEmpty()) {
                QApplication::clipboard()->setText(cmds.join(QLatin1Char('\n')));
                statusBar()->showMessage(
                    cmds.size() == 1 ? tr("Copied: %1").arg(cmds.first()) : tr("Copied %1 SSH commands").arg(cmds.size()),
                    3000);
            }
            return true;
        }
        if (m_fileMode) {
            QStringList paths;
            const QList<QTreeWidgetItem *> selected = m_fileTree->selectedItems();
            for (QTreeWidgetItem *item : selected) {
                const QString path = item->data(0, kPathDataRole).toString();
                if (!path.isEmpty() && !paths.contains(path)) {
                    paths.append(path);
                }
            }
            if (paths.isEmpty()) {
                if (QTreeWidgetItem *cur = m_fileTree->currentItem()) {
                    const QString path = cur->data(0, kPathDataRole).toString();
                    if (!path.isEmpty()) {
                        paths.append(path);
                    }
                }
            }
            if (!paths.isEmpty()) {
                QApplication::clipboard()->setText(paths.join(QLatin1Char('\n')));
                statusBar()->showMessage(
                    paths.size() == 1 ? tr("Copied path: %1").arg(paths.first()) : tr("Copied %1 paths").arg(paths.size()),
                    3000);
            }
            return true;
        }
        copySelectedPath();
        return true;
    }

    if ((mods == Qt::ControlModifier || mods == Qt::MetaModifier)
        && (key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Left || key == Qt::Key_Right)) {
        if (!m_groupIndex->hasFocus() && !m_recentList->hasFocus()) {
            QTreeWidget *activeTree = m_remoteMode ? m_remoteTree : (m_fileMode ? m_fileTree : m_projectTree);
            if (activeTree) {
                if (key == Qt::Key_Up || key == Qt::Key_Down) {
                    const int delta = (key == Qt::Key_Up) ? -1 : 1;
                    QTreeWidgetItem *cur = activeTree->currentItem();
                    QTreeWidgetItem *nextItem = !cur
                                                    ? activeTree->topLevelItem(0)
                                                    : ((delta < 0) ? activeTree->itemAbove(cur) : activeTree->itemBelow(cur));
                    if (nextItem) {
                        activeTree->setCurrentItem(nextItem, 0, QItemSelectionModel::Select);
                        activeTree->scrollToItem(nextItem);
                    }
                } else {
                    if (QTreeWidgetItem *cur = activeTree->currentItem()) {
                        activeTree->setCurrentItem(cur, 0, QItemSelectionModel::Select);
                    } else if (activeTree->topLevelItemCount() > 0) {
                        activeTree->setCurrentItem(activeTree->topLevelItem(0), 0, QItemSelectionModel::Select);
                    }
                }
                return true;
            }
        }
    }

    if (mods != Qt::NoModifier) {
        return QMainWindow::eventFilter(watched, event);
    }

    const QKeySequence pressed(key);
    auto matches = [&pressed](const QKeySequence &binding) {
        return !binding.isEmpty() && pressed == binding;
    };

    if (key == Qt::Key_Slash) {
        m_searchEdit->setFocus();
        m_searchEdit->selectAll();
        return true;
    }

    if (key == Qt::Key_F) {
        m_fileModeAction->toggle();
        return true;
    }

    if (key == Qt::Key_R) {
        m_remoteModeAction->toggle();
        return true;
    }

    if (key == Qt::Key_P) {
        openPendingPushDialog();
        return true;
    }

    if (key == Qt::Key_K) {
        openKanbanDialog();
        return true;
    }

    if (key == Qt::Key_M) {
        openProjectHubDialog();
        return true;
    }

    if (m_remoteMode) {
        if (key == Qt::Key_Escape) {
            m_remoteModeAction->setChecked(false);
            return true;
        }

    if (matches(m_navKeys.paneGroups)) {
            focusPane(true);
            return true;
        }
        if (matches(m_navKeys.paneProjects)) {
            focusPane(false);
            return true;
        }
        if (matches(m_navKeys.prevGroup)) {
            stepGroupSelection(-1);
            return true;
        }
        if (matches(m_navKeys.nextGroup)) {
            stepGroupSelection(1);
            return true;
        }
        if (matches(m_navKeys.moveUp)) {
            moveSelectionInList(-1);
            return true;
        }
        if (matches(m_navKeys.moveDown)) {
            moveSelectionInList(1);
            return true;
        }
        if (matches(m_navKeys.confirm) || key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (m_groupIndex->hasFocus()) {
                focusPane(false);
            } else if (QTreeWidgetItem *cur = m_remoteTree->currentItem()) {
                openSshHost(cur->data(0, kPathDataRole).toString());
            }
            return true;
        }
        return QMainWindow::eventFilter(watched, event);
    }

    if (m_fileMode) {
        if (key == Qt::Key_G) {
            openGitRemoteDialog();
            return true;
        }
        if (key == Qt::Key_H) {
            toggleHiddenFiles();
            return true;
        }
        if (key == Qt::Key_V) {
            const bool openInVSCode = (keyEvent->modifiers() & Qt::ShiftModifier) != 0;
            QStringList pathsToOpen;
            QList<QTreeWidgetItem *> targets = m_fileTree->selectedItems();
            if (targets.isEmpty()) {
                if (QTreeWidgetItem *cur = m_fileTree->currentItem()) {
                    targets.append(cur);
                }
            }
            for (QTreeWidgetItem *item : targets) {
                const QString path = item->data(0, kPathDataRole).toString();
                if (path.isEmpty()) {
                    continue;
                }
                const QFileInfo fi(path);
                const QString targetPath = openInVSCode
                                               ? fi.absoluteFilePath()
                                               : (fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath());
                if (!pathsToOpen.contains(targetPath)) {
                    pathsToOpen.append(targetPath);
                }
            }
            const QString command = openInVSCode ? vscodeCommand() : m_settings.terminalCommand();
            for (const QString &targetPath : pathsToOpen) {
                openProjectWithCommand(targetPath, command);
            }
            return true;
        }
        if (key == Qt::Key_Escape) {
            m_fileModeAction->setChecked(false);
            return true;
        }

    if (matches(m_navKeys.paneGroups)) {
            focusPane(true);
            return true;
        }
        if (matches(m_navKeys.paneProjects)) {
            focusPane(false);
            return true;
        }
        if (matches(m_navKeys.prevGroup)) {
            stepGroupSelection(-1);
            return true;
        }
        if (matches(m_navKeys.nextGroup)) {
            stepGroupSelection(1);
            return true;
        }
        if (matches(m_navKeys.moveUp)) {
            moveSelectionInList(-1);
            return true;
        }
        if (matches(m_navKeys.moveDown)) {
            moveSelectionInList(1);
            return true;
        }
        if (!m_groupIndex->hasFocus()) {
            QTreeWidgetItem *cur = m_fileTree->currentItem();
            if (matches(m_navKeys.prevAction) || key == Qt::Key_Left) {
                if (cur) {
                    if (cur->isExpanded()) {
                        cur->setExpanded(false);
                    } else if (cur->parent()) {
                        m_fileTree->setCurrentItem(cur->parent());
                        m_fileTree->scrollToItem(cur->parent());
                    }
                }
                return true;
            }
            if (matches(m_navKeys.nextAction) || key == Qt::Key_Right) {
                if (cur) {
                    const QString path = cur->data(0, kPathDataRole).toString();
                    if (QFileInfo(path).isDir()) {
                        if (!cur->isExpanded()) {
                            cur->setExpanded(true);
                        } else if (cur->childCount() > 0) {
                            m_fileTree->setCurrentItem(cur->child(0));
                            m_fileTree->scrollToItem(cur->child(0));
                        }
                    }
                }
                return true;
            }
            if (matches(m_navKeys.confirm)) {
                if (cur) {
                    const QString path = cur->data(0, kPathDataRole).toString();
                    if (QFileInfo(path).isDir()) {
                        cur->setExpanded(!cur->isExpanded());
                    } else {
                        ConfigViewerDialog dlg(path, this);
                        dlg.exec();
                    }
                }
                return true;
            }
            if (key == Qt::Key_Return || key == Qt::Key_Enter) {
                if (cur) {
                    const QString path = cur->data(0, kPathDataRole).toString();
                    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
                }
                return true;
            }
        }
        if (m_groupIndex->hasFocus() && (matches(m_navKeys.confirm) || key == Qt::Key_Return || key == Qt::Key_Enter)) {
            focusPane(false);
            return true;
        }
        return QMainWindow::eventFilter(watched, event);
    }

    if (key == Qt::Key_G && !m_remoteMode && !m_fileMode) {
        openGitRemoteDialog();
        return true;
    }

    if (matches(m_navKeys.paneGroups)) {
        focusPane(true);
        return true;
    }
    if (matches(m_navKeys.paneProjects)) {
        focusPane(false);
        return true;
    }
    if (matches(m_navKeys.prevGroup)) {
        stepGroupSelection(-1);
        return true;
    }
    if (matches(m_navKeys.nextGroup)) {
        stepGroupSelection(1);
        return true;
    }
    if (matches(m_navKeys.moveUp)) {
        moveSelectionInList(-1);
        return true;
    }
    if (matches(m_navKeys.moveDown)) {
        moveSelectionInList(1);
        return true;
    }
    if (matches(m_navKeys.prevAction) || key == Qt::Key_Left) {
        m_selectedActionIndex = (m_selectedActionIndex + 3) % 4;
        updateSelectedActionHighlight();
        updateNavHintBar();
        return true;
    }
    if (matches(m_navKeys.nextAction) || key == Qt::Key_Right) {
        m_selectedActionIndex = (m_selectedActionIndex + 1) % 4;
        updateSelectedActionHighlight();
        updateNavHintBar();
        return true;
    }
    if (matches(m_navKeys.confirm) || key == Qt::Key_Return || key == Qt::Key_Enter) {
        if (m_groupIndex->hasFocus()) {
            focusPane(false);
        } else {
            executeSelectedAction();
        }
        return true;
    }

    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::focusPane(bool groupsPane)
{
    if (groupsPane) {
        m_groupIndex->setFocus();
        if (m_groupIndex->count() > 0 && !m_groupIndex->currentItem()) {
            m_groupIndex->setCurrentRow(0);
        }
    } else if (m_remoteMode) {
        m_remoteTree->setFocus();
        if (m_remoteTree->topLevelItemCount() > 0 && !m_remoteTree->currentItem()) {
            m_remoteTree->setCurrentItem(m_remoteTree->topLevelItem(0));
        }
    } else if (m_fileMode) {
        m_fileTree->setFocus();
        if (m_fileTree->topLevelItemCount() > 0 && !m_fileTree->currentItem()) {
            m_fileTree->setCurrentItem(m_fileTree->topLevelItem(0));
        }
    } else {
        m_projectTree->setFocus();
        if (m_projectTree->topLevelItemCount() > 0 && !m_projectTree->currentItem()) {
            m_projectTree->setCurrentItem(m_projectTree->topLevelItem(0));
        }
    }
    updateSelectedActionHighlight();
}

void MainWindow::moveSelectionInList(int delta)
{
    if (m_groupIndex->hasFocus()) {
        stepGroupSelection(delta);
        return;
    }
    if (m_recentList->hasFocus()) {
        const int count = m_recentList->count();
        if (count == 0) {
            return;
        }
        const int cur = m_recentList->currentRow();
        const int next = qBound(0, (cur < 0 ? 0 : cur + delta), count - 1);
        m_recentList->setCurrentRow(next);
        if (QListWidgetItem *item = m_recentList->currentItem()) {
            m_selectedProjectPath = item->data(kPathDataRole).toString();
        }
        return;
    }

    if (m_remoteMode) {
        const int count = m_remoteTree->topLevelItemCount();
        if (count == 0) {
            return;
        }
        int cur = -1;
        if (QTreeWidgetItem *item = m_remoteTree->currentItem()) {
            cur = m_remoteTree->indexOfTopLevelItem(item);
        }
        const int next = qBound(0, (cur < 0 ? 0 : cur + delta), count - 1);
        QTreeWidgetItem *nextItem = m_remoteTree->topLevelItem(next);
        m_remoteTree->setCurrentItem(nextItem);
        m_remoteTree->scrollToItem(nextItem);
        return;
    }

    if (m_fileMode) {
        if (m_fileTree->topLevelItemCount() == 0) {
            return;
        }
        QTreeWidgetItem *cur = m_fileTree->currentItem();
        if (!cur) {
            cur = m_fileTree->topLevelItem(0);
            m_fileTree->setCurrentItem(cur);
            return;
        }
        QTreeWidgetItem *nextItem = (delta < 0) ? m_fileTree->itemAbove(cur) : m_fileTree->itemBelow(cur);
        if (nextItem) {
            m_fileTree->setCurrentItem(nextItem);
            m_fileTree->scrollToItem(nextItem);
        }
        return;
    }

    const int count = m_projectTree->topLevelItemCount();
    if (count == 0) {
        return;
    }
    int cur = -1;
    if (QTreeWidgetItem *item = m_projectTree->currentItem()) {
        cur = m_projectTree->indexOfTopLevelItem(item);
    }
    const int next = qBound(0, (cur < 0 ? 0 : cur + delta), count - 1);
    QTreeWidgetItem *nextItem = m_projectTree->topLevelItem(next);
    m_projectTree->setCurrentItem(nextItem);
    m_projectTree->scrollToItem(nextItem);
}

void MainWindow::stepGroupSelection(int delta)
{
    const int count = m_groupIndex->count();
    if (count == 0) {
        return;
    }
    const int cur = m_groupIndex->currentRow();
    const int next = (cur < 0) ? 0 : (cur + delta + count) % count;
    m_groupIndex->setCurrentRow(next);
    onGroupSelected(m_groupIndex->item(next));
}

void MainWindow::executeSelectedAction()
{
    if (selectedProjectPath().isEmpty()) {
        return;
    }
    switch (m_selectedActionIndex) {
    case 0:
        openInIde();
        break;
    case 1:
        openInTerminal();
        break;
    case 2:
        openInOpenCode();
        break;
    case 3:
        openInFileManager();
        break;
    default:
        openInIde();
        break;
    }
}

void MainWindow::updateSelectedActionHighlight()
{
    static const QString kNormalStyle = QStringLiteral(
        "QToolButton { border: 1px solid transparent; border-radius: 4px; background: transparent; }"
        "QToolButton:hover { background: palette(alternate-base); }"
        "QToolButton:pressed { background: palette(midlight); }");
    static const QString kActiveStyle = QStringLiteral(
        "QToolButton { border: 2px solid palette(highlight); border-radius: 4px; background: palette(alternate-base); }");

    const QString activePath = m_projectTree->currentItem()
                                   ? m_projectTree->currentItem()->data(0, kPathDataRole).toString()
                                   : QString();

    for (auto it = m_rowActionButtons.cbegin(); it != m_rowActionButtons.cend(); ++it) {
        const bool isRowActive = (it.key() == activePath);
        const QList<QToolButton *> &buttons = it.value();
        for (int i = 0; i < buttons.size(); ++i) {
            if (QToolButton *btn = buttons.at(i)) {
                btn->setStyleSheet((isRowActive && i == m_selectedActionIndex) ? kActiveStyle : kNormalStyle);
            }
        }
    }
}

void MainWindow::updateNavHintBar()
{
    if (!m_navHintLabel) {
        return;
    }
    auto keyText = [](const QKeySequence &seq) {
        return seq.toString(QKeySequence::NativeText);
    };

    const int pendingCount = PendingPushManager::countPendings(m_workspaceRoot);
    const QString pendingHint = pendingCount > 0 ? tr("[P] Pending (%1)").arg(pendingCount) : tr("[P] Pending");

    if (m_remoteMode) {
        m_navHintLabel->setText(
            tr("[R/Esc] Project Mode   •   %1   •   [K] Kanban   •   [M] Projects   •   [/] Search\n"
               "[%2/%3] Pane   •   [%4/%5] Move   •   [%6] Connect SSH   •   [%7/%8] Group")
                .arg(pendingHint,
                     keyText(m_navKeys.paneGroups),
                     keyText(m_navKeys.paneProjects),
                     keyText(m_navKeys.moveUp),
                     keyText(m_navKeys.moveDown),
                     keyText(m_navKeys.confirm),
                     keyText(m_navKeys.prevGroup),
                     keyText(m_navKeys.nextGroup)));
        return;
    }

    if (m_fileMode) {
        m_navHintLabel->setText(
            tr("[F/Esc] Project Mode   •   [G] Git Push   •   %1   •   [K] Kanban   •   [M] Projects   •   [H] Hidden: %7   •   [/] Filter\n"
               "[%2/%3] Move   •   [%4] Expand/Preview   •   [%5/%6] Collapse/Expand   •   [V] CLI   •   [Shift+V] VS Code")
                .arg(pendingHint,
                     keyText(m_navKeys.moveUp),
                     keyText(m_navKeys.moveDown),
                     keyText(m_navKeys.confirm),
                     keyText(m_navKeys.prevAction),
                     keyText(m_navKeys.nextAction),
                     m_showHiddenFiles ? tr("ON") : tr("OFF")));
        return;
    }

    static const QStringList actionNames = {tr("IDE"), tr("CLI"), tr("Agent"), tr("Files")};
    const QString activeAction = actionNames.value(m_selectedActionIndex, tr("IDE"));

    m_navHintLabel->setText(
        tr("[F] File Mode   •   [R] Remote   •   [G] Git Push   •   %1   •   [K] Kanban   •   [M] Projects   •   [/] Search\n"
           "[%2/%3] Pane   •   [%4/%5] Move   •   [%6/%7] Action: %8   •   [%9] Open   •   [%10/%11] Group")
            .arg(pendingHint,
                 keyText(m_navKeys.paneGroups),
                 keyText(m_navKeys.paneProjects),
                 keyText(m_navKeys.moveUp),
                 keyText(m_navKeys.moveDown),
                 keyText(m_navKeys.prevAction),
                 keyText(m_navKeys.nextAction),
                 activeAction,
                 keyText(m_navKeys.confirm),
                 keyText(m_navKeys.prevGroup),
                 keyText(m_navKeys.nextGroup)));
}

void MainWindow::toggleFileMode(bool enabled)
{
    m_fileMode = enabled;
    if (enabled && m_remoteMode) {
        m_remoteModeAction->setChecked(false);
    }
    m_statusFilterCombo->setVisible(!enabled && !m_remoteMode);
    if (enabled) {
        m_centerStack->setCurrentIndex(1);
        populateGroups();
        populateFileTree();
        m_fileTree->setFocus();
    } else if (!m_remoteMode) {
        m_centerStack->setCurrentIndex(0);
        populateGroups();
        m_projectTree->setFocus();
    }
    updateNavHintBar();
}

void MainWindow::toggleRemoteMode(bool enabled)
{
    m_remoteMode = enabled;
    if (enabled && m_fileMode) {
        m_fileModeAction->setChecked(false);
    }
    m_statusFilterCombo->setVisible(!enabled && !m_fileMode);
    if (enabled) {
        m_sshHosts = ConfigBackupManager::parseSshHosts();
        m_centerStack->setCurrentIndex(2);
        populateRemoteGroups();
        populateRemoteList();
        m_remoteTree->setFocus();
    } else if (!m_fileMode) {
        m_centerStack->setCurrentIndex(0);
        populateGroups();
        populateProjectList();
        m_projectTree->setFocus();
    }
    updateNavHintBar();
}

void MainWindow::toggleHiddenFiles()
{
    m_showHiddenFiles = !m_showHiddenFiles;
    if (m_showHiddenAction) {
        m_showHiddenAction->setChecked(m_showHiddenFiles);
    }
    if (m_fileMode) {
        populateFileTree();
    }
    updateNavHintBar();
}

void MainWindow::populateFileTree(const QString &rootPath)
{
    m_fileTree->clear();

    QString baseDir = rootPath;
    if (baseDir.isEmpty()) {
        if (!m_activeGroupFilter.isEmpty() && m_activeGroupFilter != QLatin1String("__root__")) {
            baseDir = QDir(m_workspaceRoot).filePath(m_activeGroupFilter);
        } else {
            baseDir = m_workspaceRoot;
        }
    }

    QDir dir(baseDir);
    if (!dir.exists()) {
        return;
    }

    QDir::Filters filters = QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot;
    if (m_showHiddenFiles) {
        filters |= QDir::Hidden;
    }

    const QString query = m_searchEdit ? m_searchEdit->text().trimmed().toLower() : QString();
    const QFileInfoList entries = dir.entryInfoList(filters, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &fi : entries) {
        if (!query.isEmpty() && !fi.fileName().toLower().contains(query)) {
            continue;
        }
        m_fileTree->addTopLevelItem(makeFileTreeItem(fi));
    }

    if (m_fileTree->topLevelItemCount() > 0) {
        m_fileTree->setCurrentItem(m_fileTree->topLevelItem(0));
    }
}

QTreeWidgetItem *MainWindow::makeFileTreeItem(const QFileInfo &fi)
{
    const QString path = fi.absoluteFilePath();
    auto *item = new QTreeWidgetItem();
    item->setText(0, fi.fileName());
    item->setIcon(0, m_iconProvider->icon(fi));
    item->setData(0, kPathDataRole, path);
    item->setToolTip(0, path);
    item->setText(2, formatTimestamp(fi.lastModified()));

    if (fi.isDir()) {
        const bool isRepo = m_projectsByPath.contains(path) || ProjectScanner::isGitRepository(path);
        if (isRepo) {
            ProjectInfo info = m_projectsByPath.value(path);
            if (!info.isGitRepo) {
                info = ProjectScanner::discoverProjects(path, 1).value(0);
                ProjectScanner::populateProjectDetails(info);
            }
            item->setText(1, formatGitStatusText(info));
            item->setForeground(1, formatGitStatusColor(info, isDarkMode()));
            item->setToolTip(1, formatGitStatusTooltip(info));
            if (info.sizeBytes > 0) {
                item->setText(3, formatSize(info.sizeBytes));
            }
        } else {
            item->setText(3, QStringLiteral("--"));
        }
        item->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);

        // Lazy-load placeholder child
        auto *placeholder = new QTreeWidgetItem();
        placeholder->setText(0, tr("Loading..."));
        item->addChild(placeholder);
    } else {
        item->setText(3, formatSize(fi.size()));
        item->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
    }
    return item;
}

void MainWindow::onFileItemExpanded(QTreeWidgetItem *item)
{
    if (!item) {
        return;
    }
    // Check if it only has the lazy placeholder
    if (item->childCount() == 1 && item->child(0)->data(0, kPathDataRole).toString().isEmpty()) {
        delete item->takeChild(0);
        populateFileChildren(item, item->data(0, kPathDataRole).toString());
    }
}

void MainWindow::populateFileChildren(QTreeWidgetItem *parentItem, const QString &dirPath)
{
    QDir dir(dirPath);
    if (!dir.exists()) {
        return;
    }

    QDir::Filters filters = QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot;
    if (m_showHiddenFiles) {
        filters |= QDir::Hidden;
    }

    const QFileInfoList entries = dir.entryInfoList(filters, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &fi : entries) {
        parentItem->addChild(makeFileTreeItem(fi));
    }
}

void MainWindow::showFileContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_fileTree->itemAt(pos);
    if (!item) {
        return;
    }
    if (!item->isSelected()) {
        m_fileTree->setCurrentItem(item);
    }
    const QString path = item->data(0, kPathDataRole).toString();
    const bool isDir = QFileInfo(path).isDir();

    QMenu menu(this);
    if (isDir) {
        menu.addAction(item->isExpanded() ? tr("Collapse") : tr("Expand"), [item]() {
            item->setExpanded(!item->isExpanded());
        });
        menu.addSeparator();
        menu.addAction(tr("Open in IDE"), [this, path]() {
            openProjectWithCommand(path, m_settings.ideCommand());
        });
        menu.addAction(tr("Open in VS Code (Shift+V)"), [this, path]() {
            openProjectWithCommand(path, vscodeCommand());
        });
        menu.addAction(tr("Open in CLI (V)"), [this, path]() {
            openProjectWithCommand(path, m_settings.terminalCommand());
        });
        menu.addAction(tr("Open in Agent"), [this, path]() {
            openProjectWithCommand(path, m_settings.openCodeCommand());
        });
    } else {
        menu.addAction(tr("Preview in Viewer"), [this, path]() {
            ConfigViewerDialog dlg(path, this);
            dlg.exec();
        });
        menu.addAction(tr("Open in VS Code (Shift+V)"), [this, path]() {
            openProjectWithCommand(path, vscodeCommand());
        });
        menu.addAction(tr("Open Folder in CLI (V)"), [this, path]() {
            openProjectWithCommand(QFileInfo(path).absolutePath(), m_settings.terminalCommand());
        });
    }
    menu.addAction(tr("Open in System File Manager"), [path]() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
    menu.addSeparator();
    menu.addAction(tr("Copy Path"), [this, path]() {
        QApplication::clipboard()->setText(path);
        statusBar()->showMessage(tr("Copied path: %1").arg(path), 3000);
    });
    menu.exec(m_fileTree->viewport()->mapToGlobal(pos));
}

void MainWindow::populateRemoteGroups()
{
    m_groupIndex->clear();

    QHash<QString, int> counts;
    for (const SshHostEntry &host : m_sshHosts) {
        counts[host.group] += 1;
    }

    auto *allItem = new QListWidgetItem(tr("All Hosts (%1)").arg(m_sshHosts.size()), m_groupIndex);
    allItem->setData(kGroupDataRole, QString());

    QStringList groups = counts.keys();
    groups.sort(Qt::CaseInsensitive);
    for (const QString &group : groups) {
        auto *item = new QListWidgetItem(QStringLiteral("%1 (%2)").arg(group).arg(counts.value(group)), m_groupIndex);
        item->setData(kGroupDataRole, group);
        item->setToolTip(group);
    }

    for (int i = 0; i < m_groupIndex->count(); ++i) {
        if (m_groupIndex->item(i)->data(kGroupDataRole).toString() == m_activeRemoteGroup) {
            m_groupIndex->setCurrentRow(i);
            return;
        }
    }
    m_activeRemoteGroup.clear();
    m_groupIndex->setCurrentRow(0);
}

void MainWindow::populateRemoteList()
{
    m_remoteTree->setSortingEnabled(false);
    m_remoteTree->clear();

    const QString query = m_searchEdit ? m_searchEdit->text().trimmed().toLower() : QString();

    for (const SshHostEntry &host : m_sshHosts) {
        if (!m_activeRemoteGroup.isEmpty() && host.group != m_activeRemoteGroup) {
            continue;
        }
        if (!query.isEmpty()) {
            const bool match = host.alias.toLower().contains(query)
                               || host.group.toLower().contains(query)
                               || host.hostName.toLower().contains(query)
                               || host.user.toLower().contains(query);
            if (!match) {
                continue;
            }
        }

        auto *item = new QTreeWidgetItem(m_remoteTree);
        item->setText(0, host.alias);
        item->setData(0, kPathDataRole, host.alias);
        item->setData(0, kGroupDataRole, host.sourceFile);
        QFont f = item->font(0);
        f.setBold(true);
        item->setFont(0, f);

        item->setText(1, host.group);

        QString addr = host.hostName.isEmpty() ? host.alias : host.hostName;
        if (!host.user.isEmpty()) {
            addr.prepend(host.user + QLatin1Char('@'));
        }
        if (!host.port.isEmpty() && host.port != QLatin1String("22")) {
            addr.append(QLatin1Char(':') + host.port);
        }
        item->setText(2, addr);

        const QString idOrSource = host.identityFile.isEmpty()
                                       ? QFileInfo(host.sourceFile).fileName()
                                       : host.identityFile;
        item->setText(3, idOrSource);
        item->setToolTip(3, host.sourceFile);

        auto *btnContainer = new QWidget(m_remoteTree);
        auto *btnLayout = new QHBoxLayout(btnContainer);
        btnLayout->setContentsMargins(4, 2, 4, 2);
        btnLayout->setSpacing(4);

        auto *sshBtn = new QToolButton(btnContainer);
        sshBtn->setText(tr("SSH"));
        sshBtn->setAutoRaise(true);
        sshBtn->setCursor(Qt::PointingHandCursor);
        sshBtn->setToolTip(tr("Connect: ssh %1").arg(host.alias));
        connect(sshBtn, &QToolButton::clicked, this, [this, alias = host.alias]() {
            openSshHost(alias);
        });

        auto *viewBtn = new QToolButton(btnContainer);
        viewBtn->setText(tr("Cfg"));
        viewBtn->setAutoRaise(true);
        viewBtn->setCursor(Qt::PointingHandCursor);
        viewBtn->setToolTip(tr("Inspect %1").arg(host.sourceFile));
        connect(viewBtn, &QToolButton::clicked, this, [this, src = host.sourceFile]() {
            ConfigViewerDialog dlg(src, this);
            dlg.exec();
        });

        btnLayout->addWidget(sshBtn);
        btnLayout->addWidget(viewBtn);
        btnLayout->addStretch();
        m_remoteTree->setItemWidget(item, 4, btnContainer);
    }

    m_remoteTree->setSortingEnabled(true);
    m_remoteTree->sortByColumn(0, Qt::AscendingOrder);
    if (m_remoteTree->topLevelItemCount() > 0) {
        m_remoteTree->setCurrentItem(m_remoteTree->topLevelItem(0));
    }
}

void MainWindow::openSshHost(const QString &alias)
{
    if (alias.isEmpty()) {
        return;
    }
    const QString sshCmd = QStringLiteral("ssh %1").arg(shellQuote(alias));
#if defined(Q_OS_MACOS)
    QString appleCmd = sshCmd;
    appleCmd.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    appleCmd.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    QProcess::startDetached(QStringLiteral("osascript"),
                            {QStringLiteral("-e"), QStringLiteral("tell application \"Terminal\" to activate"),
                             QStringLiteral("-e"), QStringLiteral("tell application \"Terminal\" to do script \"%1\"").arg(appleCmd)});
#elif defined(Q_OS_WIN)
    QProcess::startDetached(QStringLiteral("cmd"), {QStringLiteral("/C"), QStringLiteral("start"), QStringLiteral("cmd"), QStringLiteral("/K"), sshCmd});
#else
    QProcess::startDetached(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), QStringLiteral("x-terminal-emulator -e %1").arg(sshCmd)});
#endif
    statusBar()->showMessage(tr("Connecting to %1...").arg(alias), 3000);
}

void MainWindow::showRemoteContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_remoteTree->itemAt(pos);
    if (!item) {
        return;
    }
    m_remoteTree->setCurrentItem(item);
    const QString alias = item->data(0, kPathDataRole).toString();
    const QString sourceFile = item->data(0, kGroupDataRole).toString();

    QMenu menu(this);
    menu.addAction(tr("Connect via SSH (ssh %1)").arg(alias), [this, alias]() {
        openSshHost(alias);
    });
    menu.addAction(tr("Inspect Config File"), [this, sourceFile]() {
        ConfigViewerDialog dlg(sourceFile, this);
        dlg.exec();
    });
    menu.addSeparator();
    menu.addAction(tr("Copy SSH Command"), [this, alias]() {
        const QString cmd = QStringLiteral("ssh %1").arg(alias);
        QApplication::clipboard()->setText(cmd);
        statusBar()->showMessage(tr("Copied: %1").arg(cmd), 3000);
    });
    menu.exec(m_remoteTree->viewport()->mapToGlobal(pos));
}
