#include "MainWindow.h"
#include "BackupCenterDialog.h"
#include "ProjectScanner.h"
#include "SettingsDialog.h"
#include "WorkspaceResolver.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMetaObject>
#include <QPalette>
#include <QProcess>
#include <QShortcut>
#include <QSplitter>
#include <QStatusBar>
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
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    qRegisterMetaType<ProjectList>("ProjectList");
    m_navKeys = m_settings.navigationKeybindings();
    buildUi();
    refresh();
}

MainWindow::~MainWindow()
{
    ++m_scanGeneration;
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) {
        updateActionIcons();
        populateProjectList();
    }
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
#if defined(Q_OS_MACOS)
    refreshAction->setShortcut(QKeySequence(Qt::META | Qt::Key_R));
#else
    refreshAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
#endif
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
    backupButton->setIcon(QIcon(QStringLiteral(":/icons/repo-backup.svg")));
    backupButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    backupButton->setPopupMode(QToolButton::MenuButtonPopup);
    backupButton->setMenu(backupMenu);
    backupButton->setToolTip(tr("Backup & restore Repos, SSH, Shell/Git configs, and RustDesk"));
    connect(backupButton, &QToolButton::clicked, this, [this]() {
        openBackupCenter(BackupCenterDialog::TabRepos);
    });
    toolBar->addWidget(backupButton);

    QAction *settingsAction = toolBar->addAction(tr("Settings"));
#if defined(Q_OS_MACOS)
    settingsAction->setShortcut(QKeySequence(Qt::META | Qt::Key_Comma));
#else
    settingsAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Comma));
#endif
    connect(settingsAction, &QAction::triggered, this, &MainWindow::openSettingsDialog);

    // Main horizontal splitter: Left Sidebar | Center List View
    auto *splitter = new QSplitter(Qt::Horizontal, this);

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
    connect(findShortcut, &QShortcut::activated, m_searchEdit, qOverload<>(&QLineEdit::setFocus));

    m_statusFilterCombo = new QComboBox(centerPanel);
    m_statusFilterCombo->addItem(tr("All Statuses"), QStringLiteral("all"));
    m_statusFilterCombo->addItem(tr("Dirty Only"), QStringLiteral("dirty"));
    m_statusFilterCombo->addItem(tr("Clean Only"), QStringLiteral("clean"));
    connect(m_statusFilterCombo, &QComboBox::currentIndexChanged, this, &MainWindow::filterProjects);

    filterRow->addWidget(m_searchEdit, 1);
    filterRow->addWidget(m_statusFilterCombo, 0);
    centerLayout->addLayout(filterRow);

    m_projectTree = new QTreeWidget(centerPanel);
    m_projectTree->setColumnCount(5);
    m_projectTree->setHeaderLabels({tr("Project"), tr("Git Status"), tr("Updated"), tr("Size"), tr("Quick Open")});
    m_projectTree->setRootIsDecorated(false);
    m_projectTree->setItemsExpandable(false);
    m_projectTree->setUniformRowHeights(true);
    m_projectTree->setAlternatingRowColors(true);
    m_projectTree->setSortingEnabled(true);
    m_projectTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_projectTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_projectTree->setStyleSheet(QStringLiteral(
        "QTreeWidget::item { padding: 4px 2px; min-height: 32px; }"));

    QHeaderView *header = m_projectTree->header();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(0, QHeaderView::Stretch);
    header->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    header->setSectionResizeMode(4, QHeaderView::Fixed);
    header->resizeSection(4, 168);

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

    centerLayout->addWidget(m_projectTree, 1);

    m_navHintLabel = new QLabel(centerPanel);
    m_navHintLabel->setStyleSheet(QStringLiteral(
        "QLabel { color: palette(mid); font-size: 11px; padding: 2px 4px; }"));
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
    m_recentList->installEventFilter(this);
    m_searchEdit->installEventFilter(this);
    m_statusFilterCombo->installEventFilter(this);

    updateNavHintBar();
    m_projectTree->setFocus();
}

void MainWindow::refresh()
{
    const int gen = ++m_scanGeneration;
    const QString root = WorkspaceResolver::resolve(m_settings.workspaceOverride());
    m_workspaceRoot = root;
    m_statusLabel->setText(tr("Scanning %1...").arg(root));

    QThread *worker = QThread::create([this, gen, root]() {
        const ProjectList scanned = ProjectScanner::scan(root);
        QMetaObject::invokeMethod(this, [this, gen, root, scanned]() {
            onScanFinished(gen, root, scanned);
        }, Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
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
    m_activeGroupFilter = item->data(kGroupDataRole).toString();
    populateProjectList();
}

void MainWindow::filterProjects()
{
    populateProjectList();
}

void MainWindow::populateProjectList()
{
    m_iconButtons.clear();
    m_rowActionButtons.clear();
    m_projectTree->setSortingEnabled(false);
    m_projectTree->clear();

    const QString query = m_searchEdit ? m_searchEdit->text().trimmed().toLower() : QString();
    const QString statusMode = m_statusFilterCombo ? m_statusFilterCombo->currentData().toString() : QStringLiteral("all");
    const bool darkMode = palette().color(QPalette::Window).lightness() < 128;

    const QColor cleanColor = darkMode ? QColor(74, 222, 128) : QColor(22, 163, 74);
    const QColor dirtyColor = darkMode ? QColor(251, 191, 36) : QColor(217, 119, 6);
    const QColor mutedColor = darkMode ? QColor(156, 163, 175) : QColor(107, 114, 128);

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
                                 || info.gitBranch.toLower().contains(query);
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
        item->setToolTip(1, formatGitStatusTooltip(info));
        if (!info.isGitRepo) {
            item->setForeground(1, mutedColor);
        } else if (info.isGitDirty() || info.gitAhead > 0 || info.gitBehind > 0) {
            item->setForeground(1, dirtyColor);
        } else {
            item->setForeground(1, cleanColor);
        }

        item->setText(2, formatTimestamp(info.lastUpdateTime));
        item->setData(2, kNumericSortRole, info.lastUpdateTime.isValid() ? info.lastUpdateTime.toSecsSinceEpoch() : 0);

        item->setText(3, formatSize(info.sizeBytes));
        item->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
        item->setData(3, kNumericSortRole, info.sizeBytes);

        m_projectTree->setItemWidget(item, 4, makeQuickOpenWidget(info));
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

void MainWindow::updateActionIcons()
{
    const bool darkMode = palette().color(QPalette::Window).lightness() < 128;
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
    openProjectWithCommand(selectedProjectPath(), m_settings.ideCommand());
}

void MainWindow::openInTerminal()
{
    openProjectWithCommand(selectedProjectPath(), m_settings.terminalCommand());
}

void MainWindow::openInOpenCode()
{
    openProjectWithCommand(selectedProjectPath(), m_settings.openCodeCommand());
}

void MainWindow::openInFileManager()
{
    const QString path = selectedProjectPath();
    if (!path.isEmpty()) {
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

void MainWindow::copySelectedPath()
{
    const QString path = selectedProjectPath();
    if (!path.isEmpty()) {
        QApplication::clipboard()->setText(path);
        statusBar()->showMessage(tr("Copied path: %1").arg(path), 3000);
    }
}

void MainWindow::showProjectContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = m_projectTree->itemAt(pos);
    if (!item) {
        return;
    }
    m_projectTree->setCurrentItem(item);
    m_selectedProjectPath = item->data(0, kPathDataRole).toString();

    QMenu menu(this);
    menu.addAction(tr("Open in IDE"), this, &MainWindow::openInIde);
    menu.addAction(tr("Open in CLI"), this, &MainWindow::openInTerminal);
    menu.addAction(tr("Open in Agent"), this, &MainWindow::openInOpenCode);
    menu.addAction(tr("Open in File Manager"), this, &MainWindow::openInFileManager);

    const ProjectInfo info = m_projectsByPath.value(m_selectedProjectPath);
    if (!normalizeRemoteWebUrl(info.gitRemoteUrl).isEmpty()) {
        menu.addSeparator();
        menu.addAction(tr("Open Remote in Browser"), this, &MainWindow::openRemoteInBrowser);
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
    SettingsDialog dialog(&m_settings, this);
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
        return tr("not git");
    }
    const QString branch = info.gitBranch.isEmpty() ? QStringLiteral("HEAD") : info.gitBranch;
    QStringList parts;
    if (info.gitStagedCount > 0) {
        parts.append(QStringLiteral("%1+").arg(info.gitStagedCount));
    }
    if (info.gitModifiedCount > 0) {
        parts.append(QStringLiteral("%1M").arg(info.gitModifiedCount));
    }
    if (info.gitUntrackedCount > 0) {
        parts.append(QStringLiteral("%1?").arg(info.gitUntrackedCount));
    }
    if (info.gitAhead > 0) {
        parts.append(QStringLiteral("↑%1").arg(info.gitAhead));
    }
    if (info.gitBehind > 0) {
        parts.append(QStringLiteral("↓%1").arg(info.gitBehind));
    }

    if (parts.isEmpty()) {
        return QStringLiteral("%1  •  ✓ clean").arg(branch);
    }
    return QStringLiteral("%1  •  ● %2").arg(branch, parts.join(QLatin1Char(' ')));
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
    static const QStringList actionNames = {tr("IDE"), tr("CLI"), tr("Agent"), tr("Files")};
    const QString activeAction = actionNames.value(m_selectedActionIndex, tr("IDE"));

    auto keyText = [](const QKeySequence &seq) {
        return seq.toString(QKeySequence::NativeText);
    };

    m_navHintLabel->setText(
        tr("[%1/%2] Pane   •   [%3/%4] Move   •   [%5/%6] Action: %7   •   [%8] Open   •   [%9/%10] Group   •   [/] Search")
            .arg(keyText(m_navKeys.paneGroups),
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
