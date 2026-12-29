#include "ProjectHubDialog.h"

#include "AppSettings.h"
#include "KanbanDialog.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QShortcut>
#include <QSplitter>
#include <QStyleHints>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace {

constexpr const char *kGeometryKey = "project_hub";

const QStringList kColorSwatches = {
    QStringLiteral("3b82f6"),
    QStringLiteral("31cc7c"),
    QStringLiteral("f59e0b"),
    QStringLiteral("ef4444"),
    QStringLiteral("8b5cf6"),
    QStringLiteral("06b6d4"),
    QStringLiteral("ec4899"),
    QStringLiteral("64748b"),
};

void configureTable(QTableWidget *table)
{
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(true);
}

QDateEdit *makeDatePicker(const QString &isoDate, QCheckBox *&enableCheck, QWidget *parent)
{
    enableCheck = new QCheckBox(QObject::tr("Set"), parent);
    auto *edit = new QDateEdit(QDate::currentDate(), parent);
    edit->setCalendarPopup(true);
    edit->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));

    const QDate parsed = QDate::fromString(isoDate.trimmed(), Qt::ISODate);
    const bool hasDate = parsed.isValid();
    if (hasDate) {
        edit->setDate(parsed);
    }
    enableCheck->setChecked(hasDate);
    edit->setEnabled(hasDate);
    QObject::connect(enableCheck, &QCheckBox::toggled, edit, &QWidget::setEnabled);
    return edit;
}

QWidget *wrapDateRow(QCheckBox *check, QDateEdit *edit, QWidget *parent)
{
    auto *w = new QWidget(parent);
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(6);
    l->addWidget(check);
    l->addWidget(edit);
    l->addStretch();
    return w;
}

QString formatRepoLiveStatus(const ProjectInfo *info)
{
    if (!info) {
        return QObject::tr("not matched in workspace");
    }
    if (!info->isGitRepo) {
        return QObject::tr("folder (non-git)");
    }
    const QString branch = info->gitBranch.isEmpty() ? QStringLiteral("HEAD") : info->gitBranch;
    if (!info->isGitDirty() && info->gitAhead == 0 && info->gitBehind == 0) {
        return QObject::tr("%1  •  clean").arg(branch);
    }
    QStringList parts;
    if (info->gitStagedCount > 0) {
        parts << QObject::tr("%1 staged").arg(info->gitStagedCount);
    }
    if (info->gitModifiedCount > 0) {
        parts << QObject::tr("%1 mod").arg(info->gitModifiedCount);
    }
    if (info->gitUntrackedCount > 0) {
        parts << QObject::tr("%1 untracked").arg(info->gitUntrackedCount);
    }
    if (info->gitAhead > 0) {
        parts << QObject::tr("↑%1").arg(info->gitAhead);
    }
    if (info->gitBehind > 0) {
        parts << QObject::tr("↓%1").arg(info->gitBehind);
    }
    return QObject::tr("%1  •  %2").arg(branch, parts.join(QStringLiteral(", ")));
}

class ProjectEditDialog final : public QDialog
{
public:
    ProjectEditDialog(const QString &title,
                      const QString &defaultWorkspace,
                      const OfflineProject *existing,
                      QWidget *parent = nullptr)
        : QDialog(parent)
        , m_isEdit(existing != nullptr)
    {
        setWindowTitle(title);
        resize(520, 360);

        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout();

        m_nameEdit = new QLineEdit(this);
        m_nameEdit->setPlaceholderText(tr("Project name (e.g. Qing Audio Suite)"));
        if (existing) {
            m_nameEdit->setText(existing->name);
        }
        form->addRow(tr("Name:"), m_nameEdit);

        m_slugEdit = new QLineEdit(this);
        m_slugEdit->setPlaceholderText(tr("Auto-generated from name if empty"));
        if (existing) {
            m_slugEdit->setText(existing->slug);
        }
        form->addRow(tr("Slug:"), m_slugEdit);

        m_statusCombo = new QComboBox(this);
        for (const QString &s : ProjectPlanManager::projectStatuses()) {
            m_statusCombo->addItem(s, s);
        }
        if (existing) {
            const int idx = m_statusCombo->findData(existing->status);
            if (idx >= 0) {
                m_statusCombo->setCurrentIndex(idx);
            }
        } else {
            m_statusCombo->setCurrentIndex(m_statusCombo->findData(QStringLiteral("active")));
        }
        form->addRow(tr("Status:"), m_statusCombo);

        m_colorCombo = new QComboBox(this);
        for (const QString &hex : kColorSwatches) {
            m_colorCombo->addItem(QLatin1Char('#') + hex, hex);
        }
        if (existing) {
            const int idx = m_colorCombo->findData(existing->color.toLower());
            if (idx >= 0) {
                m_colorCombo->setCurrentIndex(idx);
            }
        }
        form->addRow(tr("Color:"), m_colorCombo);

        m_workspaceEdit = new QLineEdit(this);
        m_workspaceEdit->setText(existing ? existing->workspacePath : defaultWorkspace);
        form->addRow(tr("Workspace:"), m_workspaceEdit);

        m_descEdit = new QPlainTextEdit(this);
        m_descEdit->setMinimumHeight(90);
        if (existing) {
            m_descEdit->setPlainText(existing->description);
        }
        form->addRow(tr("Description:"), m_descEdit);

        if (m_isEdit) {
            m_archivedCheck = new QCheckBox(tr("Archived"), this);
            m_archivedCheck->setChecked(existing->archived);
            form->addRow(tr("Archive:"), m_archivedCheck);
        }

        layout->addLayout(form);

        auto *btnRow = new QHBoxLayout();
        if (m_isEdit) {
            auto *delBtn = new QPushButton(tr("Delete Project..."), this);
            connect(delBtn, &QPushButton::clicked, this, [this, existing]() {
                if (QMessageBox::warning(this,
                                         tr("Delete Project"),
                                         tr("Delete project \"%1\" from projects.json?\n(Repos and Kanban cards on disk will NOT be deleted.)")
                                             .arg(existing->name),
                                         QMessageBox::Yes | QMessageBox::No,
                                         QMessageBox::No)
                    == QMessageBox::Yes) {
                    m_deleteRequested = true;
                    accept();
                }
            });
            btnRow->addWidget(delBtn);
        }
        btnRow->addStretch();

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
            if (m_nameEdit->text().trimmed().isEmpty()) {
                QMessageBox::information(this, tr("Validation"), tr("Project name cannot be empty."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        btnRow->addWidget(buttons);
        layout->addLayout(btnRow);
    }

    QString projectName() const { return m_nameEdit->text().trimmed(); }
    QString projectSlug() const { return m_slugEdit->text().trimmed(); }
    QString status() const { return m_statusCombo->currentData().toString(); }
    QString color() const { return m_colorCombo->currentData().toString(); }
    QString workspacePath() const { return KanbanManager::normalizeWorkspacePath(m_workspaceEdit->text()); }
    QString description() const { return m_descEdit->toPlainText(); }
    bool archived() const { return m_archivedCheck ? m_archivedCheck->isChecked() : false; }
    bool deleteRequested() const { return m_deleteRequested; }

private:
    bool m_isEdit = false;
    bool m_deleteRequested = false;
    QLineEdit *m_nameEdit = nullptr;
    QLineEdit *m_slugEdit = nullptr;
    QComboBox *m_statusCombo = nullptr;
    QComboBox *m_colorCombo = nullptr;
    QLineEdit *m_workspaceEdit = nullptr;
    QPlainTextEdit *m_descEdit = nullptr;
    QCheckBox *m_archivedCheck = nullptr;
};

class RepoEditDialog final : public QDialog
{
public:
    RepoEditDialog(const QString &title, const ProjectRepo *existing, QWidget *parent = nullptr)
        : QDialog(parent)
    {
        setWindowTitle(title);
        resize(480, 290);
        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout();

        m_nameEdit = new QLineEdit(this);
        m_pathEdit = new QLineEdit(this);
        m_roleEdit = new QLineEdit(this);
        m_roleEdit->setPlaceholderText(tr("app, library, cli, docs, skill..."));
        m_branchEdit = new QLineEdit(QStringLiteral("main"), this);
        m_notesEdit = new QPlainTextEdit(this);
        m_notesEdit->setMinimumHeight(70);

        if (existing) {
            m_nameEdit->setText(existing->name);
            m_pathEdit->setText(existing->path);
            m_roleEdit->setText(existing->role);
            m_branchEdit->setText(existing->defaultBranch);
            m_notesEdit->setPlainText(existing->notes);
        }

        form->addRow(tr("Name:"), m_nameEdit);
        form->addRow(tr("Path:"), m_pathEdit);
        form->addRow(tr("Role:"), m_roleEdit);
        form->addRow(tr("Default Branch:"), m_branchEdit);
        form->addRow(tr("Notes:"), m_notesEdit);
        layout->addLayout(form);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
            if (m_nameEdit->text().trimmed().isEmpty()) {
                QMessageBox::information(this, tr("Validation"), tr("Repository name cannot be empty."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }

    QString repoName() const { return m_nameEdit->text().trimmed(); }
    QString repoPath() const { return m_pathEdit->text().trimmed(); }
    QString repoRole() const { return m_roleEdit->text().trimmed(); }
    QString defaultBranch() const { return m_branchEdit->text().trimmed(); }
    QString notes() const { return m_notesEdit->toPlainText(); }

private:
    QLineEdit *m_nameEdit = nullptr;
    QLineEdit *m_pathEdit = nullptr;
    QLineEdit *m_roleEdit = nullptr;
    QLineEdit *m_branchEdit = nullptr;
    QPlainTextEdit *m_notesEdit = nullptr;
};

class VersionEditDialog final : public QDialog
{
public:
    VersionEditDialog(const QString &title,
                      const OfflineProject &project,
                      const ProjectVersion *existing,
                      QWidget *parent = nullptr)
        : QDialog(parent)
    {
        setWindowTitle(title);
        resize(500, 420);
        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout();

        m_nameEdit = new QLineEdit(this);
        m_nameEdit->setPlaceholderText(tr("e.g. v0.7.0"));
        if (existing) {
            m_nameEdit->setText(existing->name);
        }
        form->addRow(tr("Name:"), m_nameEdit);

        m_statusCombo = new QComboBox(this);
        for (const QString &s : ProjectPlanManager::versionStatuses()) {
            m_statusCombo->addItem(s, s);
        }
        if (existing) {
            m_statusCombo->setCurrentIndex(qMax(0, m_statusCombo->findData(existing->status)));
        }
        form->addRow(tr("Status:"), m_statusCombo);

        m_startDate = makeDatePicker(existing ? existing->startDate : QString(), m_startCheck, this);
        m_releaseDate = makeDatePicker(existing ? existing->releaseDate : QString(), m_releaseCheck, this);
        form->addRow(tr("Start Date:"), wrapDateRow(m_startCheck, m_startDate, this));
        form->addRow(tr("Release Date:"), wrapDateRow(m_releaseCheck, m_releaseDate, this));

        m_summaryEdit = new QPlainTextEdit(this);
        m_summaryEdit->setMinimumHeight(80);
        if (existing) {
            m_summaryEdit->setPlainText(existing->summary);
        }
        form->addRow(tr("Summary:"), m_summaryEdit);
        layout->addLayout(form);

        if (!project.repos.isEmpty()) {
            auto *group = new QGroupBox(tr("Repo Refs (branch / tag / commit)"), this);
            auto *gForm = new QFormLayout(group);
            for (const ProjectRepo &r : project.repos) {
                auto *edit = new QLineEdit(group);
                edit->setPlaceholderText(tr("optional ref (e.g. v0.7.0 or main)"));
                if (existing && existing->repoRefs.contains(r.id)) {
                    edit->setText(existing->repoRefs.value(r.id));
                }
                m_repoRefEdits.append({r.id, edit});
                gForm->addRow(r.name + QLatin1Char(':'), edit);
            }
            auto *scroll = new QScrollArea(this);
            scroll->setWidgetResizable(true);
            scroll->setWidget(group);
            scroll->setMaximumHeight(150);
            layout->addWidget(scroll);
        }

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
            if (m_nameEdit->text().trimmed().isEmpty()) {
                QMessageBox::information(this, tr("Validation"), tr("Version name cannot be empty."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }

    QString versionName() const { return m_nameEdit->text().trimmed(); }
    QString status() const { return m_statusCombo->currentData().toString(); }
    QString startDate() const { return m_startCheck->isChecked() ? m_startDate->date().toString(Qt::ISODate) : QString(); }
    QString releaseDate() const { return m_releaseCheck->isChecked() ? m_releaseDate->date().toString(Qt::ISODate) : QString(); }
    QString summary() const { return m_summaryEdit->toPlainText(); }
    QMap<QString, QString> repoRefs() const
    {
        QMap<QString, QString> out;
        for (const auto &pair : m_repoRefEdits) {
            const QString val = pair.second->text().trimmed();
            if (!val.isEmpty()) {
                out.insert(pair.first, val);
            }
        }
        return out;
    }

private:
    QLineEdit *m_nameEdit = nullptr;
    QComboBox *m_statusCombo = nullptr;
    QCheckBox *m_startCheck = nullptr;
    QDateEdit *m_startDate = nullptr;
    QCheckBox *m_releaseCheck = nullptr;
    QDateEdit *m_releaseDate = nullptr;
    QPlainTextEdit *m_summaryEdit = nullptr;
    QList<QPair<QString, QLineEdit *>> m_repoRefEdits;
};

class MilestoneEditDialog final : public QDialog
{
public:
    MilestoneEditDialog(const QString &title,
                        const OfflineProject &project,
                        const ProjectMilestone *existing,
                        const QString &defaultVersionId,
                        QWidget *parent = nullptr)
        : QDialog(parent)
    {
        setWindowTitle(title);
        resize(480, 320);
        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout();

        m_titleEdit = new QLineEdit(this);
        if (existing) {
            m_titleEdit->setText(existing->title);
        }
        form->addRow(tr("Title:"), m_titleEdit);

        m_versionCombo = new QComboBox(this);
        m_versionCombo->addItem(tr("(None)"), QString());
        for (const ProjectVersion &v : project.versions) {
            m_versionCombo->addItem(v.name, v.id);
        }
        const QString targetVer = existing ? existing->versionId : defaultVersionId;
        m_versionCombo->setCurrentIndex(qMax(0, m_versionCombo->findData(targetVer)));
        form->addRow(tr("Version:"), m_versionCombo);

        m_statusCombo = new QComboBox(this);
        for (const QString &s : ProjectPlanManager::milestoneStatuses()) {
            m_statusCombo->addItem(s, s);
        }
        if (existing) {
            m_statusCombo->setCurrentIndex(qMax(0, m_statusCombo->findData(existing->status)));
        }
        form->addRow(tr("Status:"), m_statusCombo);

        m_startDate = makeDatePicker(existing ? existing->startDate : QString(), m_startCheck, this);
        m_dueDate = makeDatePicker(existing ? existing->dueDate : QString(), m_dueCheck, this);
        form->addRow(tr("Start Date:"), wrapDateRow(m_startCheck, m_startDate, this));
        form->addRow(tr("Due Date:"), wrapDateRow(m_dueCheck, m_dueDate, this));

        m_descEdit = new QPlainTextEdit(this);
        m_descEdit->setMinimumHeight(80);
        if (existing) {
            m_descEdit->setPlainText(existing->description);
        }
        form->addRow(tr("Description:"), m_descEdit);
        layout->addLayout(form);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
            if (m_titleEdit->text().trimmed().isEmpty()) {
                QMessageBox::information(this, tr("Validation"), tr("Milestone title cannot be empty."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }

    QString milestoneTitle() const { return m_titleEdit->text().trimmed(); }
    QString versionId() const { return m_versionCombo->currentData().toString(); }
    QString status() const { return m_statusCombo->currentData().toString(); }
    QString startDate() const { return m_startCheck->isChecked() ? m_startDate->date().toString(Qt::ISODate) : QString(); }
    QString dueDate() const { return m_dueCheck->isChecked() ? m_dueDate->date().toString(Qt::ISODate) : QString(); }
    QString description() const { return m_descEdit->toPlainText(); }

private:
    QLineEdit *m_titleEdit = nullptr;
    QComboBox *m_versionCombo = nullptr;
    QComboBox *m_statusCombo = nullptr;
    QCheckBox *m_startCheck = nullptr;
    QDateEdit *m_startDate = nullptr;
    QCheckBox *m_dueCheck = nullptr;
    QDateEdit *m_dueDate = nullptr;
    QPlainTextEdit *m_descEdit = nullptr;
};

class FeatureEditDialog final : public QDialog
{
public:
    FeatureEditDialog(const QString &title,
                      const OfflineProject &project,
                      const ProjectFeature *existing,
                      QWidget *parent = nullptr)
        : QDialog(parent)
    {
        setWindowTitle(title);
        resize(540, 520);
        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout();

        m_titleEdit = new QLineEdit(this);
        if (existing) {
            m_titleEdit->setText(existing->title);
        }
        form->addRow(tr("Title:"), m_titleEdit);

        m_statusCombo = new QComboBox(this);
        for (const QString &s : ProjectPlanManager::featureStatuses()) {
            m_statusCombo->addItem(s, s);
        }
        m_statusCombo->setCurrentIndex(
            qMax(0, m_statusCombo->findData(existing ? existing->status : QStringLiteral("planned"))));
        form->addRow(tr("Status:"), m_statusCombo);

        m_priorityCombo = new QComboBox(this);
        for (const QString &p : ProjectPlanManager::featurePriorities()) {
            m_priorityCombo->addItem(p, p);
        }
        m_priorityCombo->setCurrentIndex(
            qMax(0, m_priorityCombo->findData(existing ? existing->priority : QStringLiteral("medium"))));
        form->addRow(tr("Priority:"), m_priorityCombo);

        m_versionCombo = new QComboBox(this);
        m_versionCombo->addItem(tr("(None)"), QString());
        for (const ProjectVersion &v : project.versions) {
            m_versionCombo->addItem(v.name, v.id);
        }
        if (existing) {
            m_versionCombo->setCurrentIndex(qMax(0, m_versionCombo->findData(existing->versionId)));
        }
        form->addRow(tr("Version:"), m_versionCombo);

        m_milestoneCombo = new QComboBox(this);
        m_milestoneCombo->addItem(tr("(None)"), QString());
        for (const ProjectMilestone &m : project.milestones) {
            m_milestoneCombo->addItem(m.title, m.id);
        }
        if (existing) {
            m_milestoneCombo->setCurrentIndex(qMax(0, m_milestoneCombo->findData(existing->milestoneId)));
        }
        form->addRow(tr("Milestone:"), m_milestoneCombo);

        m_specCombo = new QComboBox(this);
        m_specCombo->addItem(tr("(None)"), QString());
        for (const ProjectSpec &s : project.specs) {
            m_specCombo->addItem(s.title, s.id);
        }
        if (existing) {
            m_specCombo->setCurrentIndex(qMax(0, m_specCombo->findData(existing->specId)));
        }
        form->addRow(tr("Spec:"), m_specCombo);

        m_startDate = makeDatePicker(existing ? existing->startDate : QString(), m_startCheck, this);
        m_dueDate = makeDatePicker(existing ? existing->dueDate : QString(), m_dueCheck, this);
        form->addRow(tr("Start Date:"), wrapDateRow(m_startCheck, m_startDate, this));
        form->addRow(tr("Due Date:"), wrapDateRow(m_dueCheck, m_dueDate, this));

        m_descEdit = new QPlainTextEdit(this);
        m_descEdit->setMinimumHeight(85);
        if (existing) {
            m_descEdit->setPlainText(existing->description);
        }
        form->addRow(tr("Description:"), m_descEdit);
        layout->addLayout(form);

        if (!project.repos.isEmpty()) {
            auto *group = new QGroupBox(tr("Repositories"), this);
            auto *gLayout = new QVBoxLayout(group);
            for (const ProjectRepo &r : project.repos) {
                auto *cb = new QCheckBox(QStringLiteral("%1 (%2)").arg(r.name, r.path), group);
                if (existing && existing->repoIds.contains(r.id)) {
                    cb->setChecked(true);
                }
                m_repoChecks.append({r.id, cb});
                gLayout->addWidget(cb);
            }
            auto *scroll = new QScrollArea(this);
            scroll->setWidgetResizable(true);
            scroll->setWidget(group);
            scroll->setMaximumHeight(120);
            layout->addWidget(scroll);
        }

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
            if (m_titleEdit->text().trimmed().isEmpty()) {
                QMessageBox::information(this, tr("Validation"), tr("Feature title cannot be empty."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }

    QString featureTitle() const { return m_titleEdit->text().trimmed(); }
    QString status() const { return m_statusCombo->currentData().toString(); }
    QString priority() const { return m_priorityCombo->currentData().toString(); }
    QString versionId() const { return m_versionCombo->currentData().toString(); }
    QString milestoneId() const { return m_milestoneCombo->currentData().toString(); }
    QString specId() const { return m_specCombo->currentData().toString(); }
    QString startDate() const { return m_startCheck->isChecked() ? m_startDate->date().toString(Qt::ISODate) : QString(); }
    QString dueDate() const { return m_dueCheck->isChecked() ? m_dueDate->date().toString(Qt::ISODate) : QString(); }
    QString description() const { return m_descEdit->toPlainText(); }
    QStringList repoIds() const
    {
        QStringList ids;
        for (const auto &pair : m_repoChecks) {
            if (pair.second->isChecked()) {
                ids.append(pair.first);
            }
        }
        return ids;
    }

private:
    QLineEdit *m_titleEdit = nullptr;
    QComboBox *m_statusCombo = nullptr;
    QComboBox *m_priorityCombo = nullptr;
    QComboBox *m_versionCombo = nullptr;
    QComboBox *m_milestoneCombo = nullptr;
    QComboBox *m_specCombo = nullptr;
    QCheckBox *m_startCheck = nullptr;
    QDateEdit *m_startDate = nullptr;
    QCheckBox *m_dueCheck = nullptr;
    QDateEdit *m_dueDate = nullptr;
    QPlainTextEdit *m_descEdit = nullptr;
    QList<QPair<QString, QCheckBox *>> m_repoChecks;
};

} // namespace

ProjectHubDialog::ProjectHubDialog(const QString &workspaceRoot,
                                   const ProjectList &discoveredRepos,
                                   AppSettings *settings,
                                   QWidget *parent)
    : QDialog(parent)
    , m_workspaceRoot(KanbanManager::normalizeWorkspacePath(workspaceRoot))
    , m_discoveredRepos(discoveredRepos)
    , m_settings(settings)
    , m_plan(ProjectPlanManager::defaultStoragePath(m_workspaceRoot))
    , m_kanban(KanbanManager::defaultStoragePath(m_workspaceRoot))
{
    setWindowTitle(tr("kore - Projects Hub"));
    resize(1180, 740);

    buildUi();

    if (m_settings) {
        const QByteArray savedGeom = m_settings->windowGeometry(QString::fromLatin1(kGeometryKey));
        if (!savedGeom.isEmpty()) {
            restoreGeometry(savedGeom);
        }
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme) {
        applyTheme();
        refreshAllTabs();
    });
#endif

    auto *reloadShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_R), this);
    connect(reloadShortcut, &QShortcut::activated, this, &ProjectHubDialog::reloadFromDisk);

    applyTheme();
    reloadFromDisk();
}

void ProjectHubDialog::closeEvent(QCloseEvent *event)
{
    if (m_settings) {
        m_settings->setWindowGeometry(QString::fromLatin1(kGeometryKey), saveGeometry());
    }
    QDialog::closeEvent(event);
}

void ProjectHubDialog::changeEvent(QEvent *event)
{
    QDialog::changeEvent(event);
    if (event->type() == QEvent::PaletteChange
        || event->type() == QEvent::ApplicationPaletteChange
        || event->type() == QEvent::StyleChange) {
        applyTheme();
        refreshAllTabs();
    }
}

bool ProjectHubDialog::isDarkMode() const
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme != Qt::ColorScheme::Unknown) {
        return scheme == Qt::ColorScheme::Dark;
    }
#endif
    return palette().color(QPalette::Window).lightness() < 128;
}

void ProjectHubDialog::applyTheme()
{
    const bool dark = isDarkMode();
    const QString bg = dark ? QStringLiteral("#1f2937") : QStringLiteral("#f1f5f9");
    const QString fg = dark ? QStringLiteral("#cbd5e1") : QStringLiteral("#334155");
    const QString border = dark ? QStringLiteral("#334155") : QStringLiteral("#cbd5e1");
    if (m_progressLabel) {
        m_progressLabel->setStyleSheet(QStringLiteral(
                                           "QLabel { background: %1; color: %2; border: 1px solid %3; "
                                           "border-radius: 6px; padding: 5px 10px; font-size: 12px; }")
                                           .arg(bg, fg, border));
    }
}

void ProjectHubDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    // Top bar
    auto *topBar = new QHBoxLayout();
    topBar->setSpacing(6);

    m_projectCombo = new QComboBox(this);
    m_projectCombo->setMinimumWidth(240);
    connect(m_projectCombo, &QComboBox::currentIndexChanged, this, &ProjectHubDialog::onProjectSelected);

    auto *newBtn = new QPushButton(tr("+ New Project"), this);
    m_editProjectBtn = new QPushButton(tr("Edit Project"), this);
    m_exportBtn = new QPushButton(tr("Export Markdown"), this);
    auto *reloadBtn = new QPushButton(tr("Reload"), this);

    connect(newBtn, &QPushButton::clicked, this, &ProjectHubDialog::onNewProject);
    connect(m_editProjectBtn, &QPushButton::clicked, this, &ProjectHubDialog::onEditProject);
    connect(m_exportBtn, &QPushButton::clicked, this, &ProjectHubDialog::onExportMarkdown);
    connect(reloadBtn, &QPushButton::clicked, this, &ProjectHubDialog::reloadFromDisk);

    topBar->addWidget(new QLabel(tr("Project:"), this));
    topBar->addWidget(m_projectCombo, 1);
    topBar->addWidget(newBtn);
    topBar->addWidget(m_editProjectBtn);
    topBar->addWidget(m_exportBtn);
    topBar->addWidget(reloadBtn);
    root->addLayout(topBar);

    m_progressLabel = new QLabel(this);
    m_progressLabel->setTextFormat(Qt::PlainText);
    m_progressLabel->setWordWrap(true);
    root->addWidget(m_progressLabel);

    m_tabs = new QTabWidget(this);
    m_tabs->addTab(buildOverviewTab(), tr("Overview & Repos"));
    m_tabs->addTab(buildSpecsTab(), tr("Specs"));
    m_tabs->addTab(buildVersionsMilestonesTab(), tr("Versions & Milestones"));
    m_tabs->addTab(buildFeaturesTab(), tr("Features"));
    m_tabs->addTab(buildScheduleTab(), tr("Schedule"));
    m_tabs->addTab(buildTaskBoardTab(), tr("Task Board"));
    root->addWidget(m_tabs, 1);

    auto *footer = new QLabel(
        tr("Store: %1   •   Shortcuts: Ctrl+R = Reload from disk   •   Esc = Close").arg(m_plan.storagePath()),
        this);
    footer->setStyleSheet(QStringLiteral("QLabel { font-size: 11px; color: palette(placeholder-text); }"));
    root->addWidget(footer);
}

QWidget *ProjectHubDialog::buildOverviewTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    m_overviewMetaLabel = new QLabel(page);
    m_overviewMetaLabel->setTextFormat(Qt::PlainText);
    m_overviewMetaLabel->setWordWrap(true);
    QFont bold = m_overviewMetaLabel->font();
    bold.setBold(true);
    m_overviewMetaLabel->setFont(bold);
    layout->addWidget(m_overviewMetaLabel);

    m_overviewDescLabel = new QLabel(page);
    m_overviewDescLabel->setTextFormat(Qt::PlainText);
    m_overviewDescLabel->setWordWrap(true);
    layout->addWidget(m_overviewDescLabel);

    // Linked Boards
    auto *boardsBox = new QGroupBox(tr("Linked Kanban Boards"), page);
    auto *boardsLayout = new QVBoxLayout(boardsBox);
    m_boardsTable = new QTableWidget(0, 4, boardsBox);
    m_boardsTable->setHorizontalHeaderLabels({tr("Title"), tr("Default"), tr("Stacks"), tr("Cards")});
    configureTable(m_boardsTable);
    m_boardsTable->setMaximumHeight(160);
    boardsLayout->addWidget(m_boardsTable);

    auto *boardBtns = new QHBoxLayout();
    auto *attachBtn = new QPushButton(tr("Attach Board..."), boardsBox);
    auto *createBoardBtn = new QPushButton(tr("Create Board..."), boardsBox);
    auto *defaultBoardBtn = new QPushButton(tr("Set Default"), boardsBox);
    auto *unlinkBoardBtn = new QPushButton(tr("Unlink"), boardsBox);
    auto *openBoardBtn = new QPushButton(tr("Open Board (K)"), boardsBox);
    connect(attachBtn, &QPushButton::clicked, this, &ProjectHubDialog::onAttachBoard);
    connect(createBoardBtn, &QPushButton::clicked, this, &ProjectHubDialog::onCreateBoard);
    connect(defaultBoardBtn, &QPushButton::clicked, this, &ProjectHubDialog::onSetDefaultBoard);
    connect(unlinkBoardBtn, &QPushButton::clicked, this, &ProjectHubDialog::onUnlinkBoard);
    connect(openBoardBtn, &QPushButton::clicked, this, [this]() { onOpenBoard(); });
    boardBtns->addWidget(attachBtn);
    boardBtns->addWidget(createBoardBtn);
    boardBtns->addWidget(defaultBoardBtn);
    boardBtns->addWidget(unlinkBoardBtn);
    boardBtns->addStretch();
    boardBtns->addWidget(openBoardBtn);
    boardsLayout->addLayout(boardBtns);
    layout->addWidget(boardsBox);

    // Multi-Repo table
    auto *reposBox = new QGroupBox(tr("Project Repositories (matched with live workspace Git status)"), page);
    auto *reposLayout = new QVBoxLayout(reposBox);
    m_reposTable = new QTableWidget(0, 6, reposBox);
    m_reposTable->setHorizontalHeaderLabels(
        {tr("Name"), tr("Path"), tr("Role"), tr("Branch"), tr("Live Git Status"), tr("Notes")});
    configureTable(m_reposTable);
    reposLayout->addWidget(m_reposTable, 1);

    auto *repoBtns = new QHBoxLayout();
    auto *addWsReposBtn = new QPushButton(tr("Add Workspace Repos..."), reposBox);
    auto *addCustomBtn = new QPushButton(tr("Add Custom Repo"), reposBox);
    auto *editRepoBtn = new QPushButton(tr("Edit"), reposBox);
    auto *removeRepoBtn = new QPushButton(tr("Remove"), reposBox);
    connect(addWsReposBtn, &QPushButton::clicked, this, &ProjectHubDialog::onAddWorkspaceRepos);
    connect(addCustomBtn, &QPushButton::clicked, this, &ProjectHubDialog::onAddCustomRepo);
    connect(editRepoBtn, &QPushButton::clicked, this, &ProjectHubDialog::onEditRepo);
    connect(removeRepoBtn, &QPushButton::clicked, this, &ProjectHubDialog::onRemoveRepo);
    repoBtns->addWidget(addWsReposBtn);
    repoBtns->addWidget(addCustomBtn);
    repoBtns->addWidget(editRepoBtn);
    repoBtns->addWidget(removeRepoBtn);
    repoBtns->addStretch();
    reposLayout->addLayout(repoBtns);
    layout->addWidget(reposBox, 1);

    return page;
}

QWidget *ProjectHubDialog::buildSpecsTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QHBoxLayout(page);

    auto *splitter = new QSplitter(Qt::Horizontal, page);
    auto *left = new QWidget(splitter);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(0, 0, 0, 0);

    m_specsList = new QListWidget(left);
    connect(m_specsList, &QListWidget::currentRowChanged, this, [this](int) { onSpecSelectionChanged(); });
    leftLayout->addWidget(m_specsList, 1);

    auto *leftBtns = new QHBoxLayout();
    auto *newSpecBtn = new QPushButton(tr("New Spec"), left);
    auto *createMdBtn = new QPushButton(tr("Create Local .md"), left);
    auto *linkMdBtn = new QPushButton(tr("Link Existing .md"), left);
    auto *delSpecBtn = new QPushButton(tr("Delete"), left);
    connect(newSpecBtn, &QPushButton::clicked, this, &ProjectHubDialog::onNewSpec);
    connect(createMdBtn, &QPushButton::clicked, this, &ProjectHubDialog::onCreateLocalSpecFile);
    connect(linkMdBtn, &QPushButton::clicked, this, &ProjectHubDialog::onLinkExistingSpecFile);
    connect(delSpecBtn, &QPushButton::clicked, this, &ProjectHubDialog::onDeleteSpec);
    leftBtns->addWidget(newSpecBtn);
    leftBtns->addWidget(createMdBtn);
    leftBtns->addWidget(linkMdBtn);
    leftBtns->addWidget(delSpecBtn);
    leftLayout->addLayout(leftBtns);

    auto *right = new QWidget(splitter);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);

    auto *form = new QFormLayout();
    m_specTitleEdit = new QLineEdit(right);
    m_specStatusCombo = new QComboBox(right);
    for (const QString &s : ProjectPlanManager::specStatuses()) {
        m_specStatusCombo->addItem(s, s);
    }
    m_specVersionCombo = new QComboBox(right);
    m_specFilePathEdit = new QLineEdit(right);
    m_specFilePathEdit->setPlaceholderText(tr("Optional .md path relative to workspace root"));
    m_specSummaryEdit = new QLineEdit(right);

    form->addRow(tr("Title:"), m_specTitleEdit);
    auto *metaRow = new QHBoxLayout();
    metaRow->addWidget(new QLabel(tr("Status:"), right));
    metaRow->addWidget(m_specStatusCombo);
    metaRow->addWidget(new QLabel(tr("Version:"), right));
    metaRow->addWidget(m_specVersionCombo, 1);
    form->addRow(metaRow);
    form->addRow(tr("File Path:"), m_specFilePathEdit);
    form->addRow(tr("Summary:"), m_specSummaryEdit);
    rightLayout->addLayout(form);

    m_specContentEdit = new QPlainTextEdit(right);
    m_specContentEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_specContentEdit->setPlaceholderText(tr("# Spec Markdown..."));
    rightLayout->addWidget(m_specContentEdit, 1);

    auto *saveRow = new QHBoxLayout();
    saveRow->addStretch();
    auto *saveSpecBtn = new QPushButton(tr("Save Spec"), right);
    connect(saveSpecBtn, &QPushButton::clicked, this, &ProjectHubDialog::onSaveSpec);
    saveRow->addWidget(saveSpecBtn);
    rightLayout->addLayout(saveRow);

    splitter->addWidget(left);
    splitter->addWidget(right);
    splitter->setSizes({320, 760});
    layout->addWidget(splitter);
    return page;
}

QWidget *ProjectHubDialog::buildVersionsMilestonesTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    auto *splitter = new QSplitter(Qt::Vertical, page);

    // Versions
    auto *verBox = new QGroupBox(tr("Versions / Releases"), splitter);
    auto *verLayout = new QVBoxLayout(verBox);
    m_versionsTable = new QTableWidget(0, 6, verBox);
    m_versionsTable->setHorizontalHeaderLabels(
        {tr("Name"), tr("Status"), tr("Start"), tr("Release"), tr("Repo Refs"), tr("Summary")});
    configureTable(m_versionsTable);
    verLayout->addWidget(m_versionsTable, 1);
    auto *verBtns = new QHBoxLayout();
    auto *addVerBtn = new QPushButton(tr("Add Version"), verBox);
    auto *editVerBtn = new QPushButton(tr("Edit Version"), verBox);
    auto *delVerBtn = new QPushButton(tr("Delete Version"), verBox);
    connect(addVerBtn, &QPushButton::clicked, this, &ProjectHubDialog::onAddVersion);
    connect(editVerBtn, &QPushButton::clicked, this, &ProjectHubDialog::onEditVersion);
    connect(delVerBtn, &QPushButton::clicked, this, &ProjectHubDialog::onDeleteVersion);
    verBtns->addWidget(addVerBtn);
    verBtns->addWidget(editVerBtn);
    verBtns->addWidget(delVerBtn);
    verBtns->addStretch();
    verLayout->addLayout(verBtns);

    // Milestones
    auto *msBox = new QGroupBox(tr("Milestones"), splitter);
    auto *msLayout = new QVBoxLayout(msBox);
    auto *msFilterRow = new QHBoxLayout();
    msFilterRow->addWidget(new QLabel(tr("Version filter:"), msBox));
    m_milestoneVersionFilter = new QComboBox(msBox);
    connect(m_milestoneVersionFilter, &QComboBox::currentIndexChanged, this, [this](int) {
        if (!m_populating) {
            refreshMilestoneTable();
        }
    });
    msFilterRow->addWidget(m_milestoneVersionFilter);
    msFilterRow->addStretch();
    msLayout->addLayout(msFilterRow);

    m_milestonesTable = new QTableWidget(0, 6, msBox);
    m_milestonesTable->setHorizontalHeaderLabels(
        {tr("Title"), tr("Version"), tr("Status"), tr("Start"), tr("Due"), tr("Progress")});
    configureTable(m_milestonesTable);
    msLayout->addWidget(m_milestonesTable, 1);

    auto *msBtns = new QHBoxLayout();
    auto *addMsBtn = new QPushButton(tr("Add Milestone"), msBox);
    auto *editMsBtn = new QPushButton(tr("Edit Milestone"), msBox);
    auto *delMsBtn = new QPushButton(tr("Delete Milestone"), msBox);
    connect(addMsBtn, &QPushButton::clicked, this, &ProjectHubDialog::onAddMilestone);
    connect(editMsBtn, &QPushButton::clicked, this, &ProjectHubDialog::onEditMilestone);
    connect(delMsBtn, &QPushButton::clicked, this, &ProjectHubDialog::onDeleteMilestone);
    msBtns->addWidget(addMsBtn);
    msBtns->addWidget(editMsBtn);
    msBtns->addWidget(delMsBtn);
    msBtns->addStretch();
    msLayout->addLayout(msBtns);

    splitter->addWidget(verBox);
    splitter->addWidget(msBox);
    layout->addWidget(splitter);
    return page;
}

QWidget *ProjectHubDialog::buildFeaturesTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *filterRow = new QHBoxLayout();
    m_featureVersionFilter = new QComboBox(page);
    m_featureMilestoneFilter = new QComboBox(page);
    m_featureRepoFilter = new QComboBox(page);
    m_featureStatusFilter = new QComboBox(page);
    m_featureStatusFilter->addItem(tr("All Statuses"), QString());
    for (const QString &s : ProjectPlanManager::featureStatuses()) {
        m_featureStatusFilter->addItem(s, s);
    }

    auto wireFilter = [this](QComboBox *combo) {
        connect(combo, &QComboBox::currentIndexChanged, this, [this](int) {
            if (!m_populating) {
                refreshFeaturesTab();
            }
        });
    };
    wireFilter(m_featureVersionFilter);
    wireFilter(m_featureMilestoneFilter);
    wireFilter(m_featureRepoFilter);
    wireFilter(m_featureStatusFilter);

    filterRow->addWidget(new QLabel(tr("Version:"), page));
    filterRow->addWidget(m_featureVersionFilter);
    filterRow->addWidget(new QLabel(tr("Milestone:"), page));
    filterRow->addWidget(m_featureMilestoneFilter);
    filterRow->addWidget(new QLabel(tr("Repo:"), page));
    filterRow->addWidget(m_featureRepoFilter);
    filterRow->addWidget(new QLabel(tr("Status:"), page));
    filterRow->addWidget(m_featureStatusFilter);
    filterRow->addStretch();
    layout->addLayout(filterRow);

    m_featuresTable = new QTableWidget(0, 8, page);
    m_featuresTable->setHorizontalHeaderLabels(
        {tr("Title"), tr("Status"), tr("Priority"), tr("Version"), tr("Milestone"), tr("Repos"), tr("Due"), tr("Cards")});
    configureTable(m_featuresTable);
    layout->addWidget(m_featuresTable, 1);

    auto *btns = new QHBoxLayout();
    auto *addBtn = new QPushButton(tr("Add Feature"), page);
    auto *editBtn = new QPushButton(tr("Edit Feature"), page);
    auto *delBtn = new QPushButton(tr("Delete Feature"), page);
    auto *cardBtn = new QPushButton(tr("+ Create Kanban Card"), page);
    connect(addBtn, &QPushButton::clicked, this, &ProjectHubDialog::onAddFeature);
    connect(editBtn, &QPushButton::clicked, this, &ProjectHubDialog::onEditFeature);
    connect(delBtn, &QPushButton::clicked, this, &ProjectHubDialog::onDeleteFeature);
    connect(cardBtn, &QPushButton::clicked, this, &ProjectHubDialog::onCreateKanbanCardFromFeature);
    btns->addWidget(addBtn);
    btns->addWidget(editBtn);
    btns->addWidget(delBtn);
    btns->addStretch();
    btns->addWidget(cardBtn);
    layout->addLayout(btns);
    return page;
}

QWidget *ProjectHubDialog::buildScheduleTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *filterRow = new QHBoxLayout();
    m_scheduleModeCombo = new QComboBox(page);
    m_scheduleModeCombo->addItem(tr("All"), QStringLiteral("all"));
    m_scheduleModeCombo->addItem(tr("Versions & Milestones"), QStringLiteral("vm"));
    m_scheduleModeCombo->addItem(tr("Overdue / Upcoming"), QStringLiteral("overdue_upcoming"));
    connect(m_scheduleModeCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        if (!m_populating) {
            refreshScheduleTab();
        }
    });

    m_scheduleVersionFilter = new QComboBox(page);
    connect(m_scheduleVersionFilter, &QComboBox::currentIndexChanged, this, [this](int) {
        if (!m_populating) {
            refreshScheduleTab();
        }
    });

    m_scheduleSummaryLabel = new QLabel(page);
    filterRow->addWidget(new QLabel(tr("Filter:"), page));
    filterRow->addWidget(m_scheduleModeCombo);
    filterRow->addWidget(new QLabel(tr("Version:"), page));
    filterRow->addWidget(m_scheduleVersionFilter);
    filterRow->addStretch();
    filterRow->addWidget(m_scheduleSummaryLabel);
    layout->addLayout(filterRow);

    m_scheduleTable = new QTableWidget(0, 7, page);
    m_scheduleTable->setHorizontalHeaderLabels(
        {tr("Date"), tr("Kind"), tr("Title"), tr("Status"), tr("Version"), tr("Window"), tr("Overdue")});
    configureTable(m_scheduleTable);
    layout->addWidget(m_scheduleTable, 1);
    return page;
}

QWidget *ProjectHubDialog::buildTaskBoardTab()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);

    auto *topRow = new QHBoxLayout();
    m_taskScopeCombo = new QComboBox(page);
    m_taskScopeCombo->addItem(tr("Project-linked only"), QStringLiteral("linked"));
    m_taskScopeCombo->addItem(tr("All board cards"), QStringLiteral("all"));
    connect(m_taskScopeCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        if (!m_populating) {
            refreshTaskBoardTab();
        }
    });
    m_taskSummaryLabel = new QLabel(page);
    topRow->addWidget(new QLabel(tr("Show:"), page));
    topRow->addWidget(m_taskScopeCombo);
    topRow->addStretch();
    topRow->addWidget(m_taskSummaryLabel);
    layout->addLayout(topRow);

    m_tasksTable = new QTableWidget(0, 7, page);
    m_tasksTable->setHorizontalHeaderLabels(
        {tr("Done"), tr("Title"), tr("Board"), tr("Stack"), tr("Due"), tr("Feature"), tr("Version")});
    configureTable(m_tasksTable);
    layout->addWidget(m_tasksTable, 1);

    auto *btns = new QHBoxLayout();
    auto *addTaskBtn = new QPushButton(tr("+ Add Linked Task"), page);
    auto *toggleDoneBtn = new QPushButton(tr("Toggle Done"), page);
    auto *moveStackBtn = new QPushButton(tr("Move Stack"), page);
    auto *openKanbanBtn = new QPushButton(tr("Open Full Kanban Dialog"), page);
    connect(addTaskBtn, &QPushButton::clicked, this, &ProjectHubDialog::onAddLinkedTask);
    connect(toggleDoneBtn, &QPushButton::clicked, this, &ProjectHubDialog::onToggleSelectedTaskDone);
    connect(moveStackBtn, &QPushButton::clicked, this, &ProjectHubDialog::onMoveSelectedTaskStack);
    connect(openKanbanBtn, &QPushButton::clicked, this, &ProjectHubDialog::onOpenFullKanban);
    btns->addWidget(addTaskBtn);
    btns->addWidget(toggleDoneBtn);
    btns->addWidget(moveStackBtn);
    btns->addStretch();
    btns->addWidget(openKanbanBtn);
    layout->addLayout(btns);
    return page;
}

void ProjectHubDialog::reloadFromDisk()
{
    QString err;
    if (!m_plan.load(&err)) {
        QMessageBox::warning(this,
                             tr("Load Failed"),
                             tr("Failed to load projects.json:\n%1\n\n%2\n\nExisting file was not modified.")
                                 .arg(m_plan.storagePath(), err));
    }
    QString kErr;
    if (!m_kanban.load(&kErr)) {
        QMessageBox::warning(this,
                             tr("Kanban Load Failed"),
                             tr("Failed to load kanban.json:\n%1\n\n%2").arg(m_kanban.storagePath(), kErr));
    }
    populateProjectCombo(m_activeProjectId);
    refreshAllTabs();
}

void ProjectHubDialog::populateProjectCombo(const QString &preferredProjectId)
{
    m_populating = true;
    m_projectCombo->clear();

    const QList<OfflineProject> list = m_plan.projects(true);
    int targetIdx = 0;
    for (int i = 0; i < list.size(); ++i) {
        const OfflineProject &p = list.at(i);
        QString label = p.name;
        if (p.archived || p.status == QLatin1String("archived")) {
            label += tr("  [Archived]");
        } else {
            label += QStringLiteral("  [%1]").arg(p.status);
        }
        m_projectCombo->addItem(label, p.id);
        if (!preferredProjectId.isEmpty() && p.id == preferredProjectId) {
            targetIdx = i;
        }
    }

    if (m_projectCombo->count() > 0) {
        m_projectCombo->setCurrentIndex(targetIdx);
        m_activeProjectId = m_projectCombo->currentData().toString();
    } else {
        m_activeProjectId.clear();
    }
    m_editProjectBtn->setEnabled(!m_activeProjectId.isEmpty());
    m_exportBtn->setEnabled(!m_activeProjectId.isEmpty());
    m_populating = false;
}

QString ProjectHubDialog::currentProjectId() const
{
    return m_activeProjectId;
}

bool ProjectHubDialog::saveProjects()
{
    QString err;
    if (!m_plan.save(&err)) {
        QMessageBox::warning(this, tr("Save Failed"), tr("Failed to save projects.json:\n%1").arg(err));
        return false;
    }
    return true;
}

bool ProjectHubDialog::saveKanban()
{
    QString err;
    if (!m_kanban.save(&err)) {
        QMessageBox::warning(this, tr("Save Failed"), tr("Failed to save kanban.json:\n%1").arg(err));
        return false;
    }
    return true;
}

void ProjectHubDialog::onProjectSelected(int)
{
    if (m_populating) {
        return;
    }
    m_activeProjectId = m_projectCombo->currentData().toString();
    m_selectedSpecId.clear();
    m_editProjectBtn->setEnabled(!m_activeProjectId.isEmpty());
    m_exportBtn->setEnabled(!m_activeProjectId.isEmpty());
    refreshAllTabs();
}

void ProjectHubDialog::onNewProject()
{
    ProjectEditDialog dlg(tr("New Project"), m_workspaceRoot, nullptr, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    const QString id = m_plan.createProject(dlg.projectName(),
                                            dlg.description(),
                                            dlg.status(),
                                            dlg.color(),
                                            dlg.workspacePath(),
                                            dlg.projectSlug());
    if (id.isEmpty()) {
        return;
    }
    saveProjects();
    m_activeProjectId = id;
    populateProjectCombo(id);
    refreshAllTabs();
}

void ProjectHubDialog::onEditProject()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    const OfflineProject copy = *p;
    ProjectEditDialog dlg(tr("Edit Project"), m_workspaceRoot, &copy, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    if (dlg.deleteRequested()) {
        m_plan.deleteProject(copy.id);
        m_activeProjectId.clear();
    } else {
        m_plan.updateProject(copy.id,
                             dlg.projectName(),
                             dlg.description(),
                             dlg.status(),
                             dlg.color(),
                             dlg.workspacePath(),
                             dlg.projectSlug());
        m_plan.setProjectArchived(copy.id, dlg.archived());
        m_activeProjectId = copy.id;
    }
    saveProjects();
    populateProjectCombo(m_activeProjectId);
    refreshAllTabs();
}

void ProjectHubDialog::onExportMarkdown()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    const QString md = m_plan.exportProjectMarkdown(p->id, &m_kanban, m_workspaceRoot);
    const QString defaultFile = QDir(m_workspaceRoot).filePath(p->slug + QStringLiteral("-plan.md"));
    const QString path = QFileDialog::getSaveFileName(
        this,
        tr("Export Project Markdown"),
        defaultFile,
        tr("Markdown Files (*.md);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Export Failed"), tr("Cannot write %1: %2").arg(path, file.errorString()));
        return;
    }
    const QByteArray bytes = md.toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        QMessageBox::warning(this, tr("Export Failed"), tr("Failed to save %1").arg(path));
        return;
    }
    QGuiApplication::clipboard()->setText(md);
    QMessageBox::information(this, tr("Exported"), tr("Exported Markdown to:\n%1\n(Also copied to clipboard.)").arg(path));
}

void ProjectHubDialog::refreshAllTabs()
{
    refreshSummary();
    refreshOverviewTab();
    refreshSpecsTab();
    refreshVersionsMilestonesTab();
    refreshFeatureFilters();
    refreshFeaturesTab();
    refreshScheduleTab();
    refreshTaskBoardTab();
}

void ProjectHubDialog::refreshSummary()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        m_progressLabel->setText(tr("No project selected. Click \"+ New Project\" to create an offline multi-repo project."));
        return;
    }
    const ProjectProgress prog = m_plan.computeProgress(p->id, &m_kanban);
    m_progressLabel->setText(
        tr("%1  (%2)   |   Repos: %3   |   Features: %4/%5 done (%6 in progress, %7 blocked)   |   Milestones: %8/%9   |   Cards: %10/%11 done (%12 overdue)")
            .arg(p->name,
                 p->status,
                 QString::number(p->repos.size()),
                 QString::number(prog.featureDone),
                 QString::number(prog.featureTotal),
                 QString::number(prog.featureInProgress),
                 QString::number(prog.featureBlocked),
                 QString::number(prog.milestoneCompleted),
                 QString::number(prog.milestoneTotal),
                 QString::number(prog.cardDone),
                 QString::number(prog.cardTotal),
                 QString::number(prog.cardOverdue)));
}

const ProjectInfo *ProjectHubDialog::matchDiscoveredRepo(const ProjectRepo &repo) const
{
    const QString normRepoPath = KanbanManager::normalizeWorkspacePath(repo.path);
    for (const ProjectInfo &info : m_discoveredRepos) {
        const QString absNorm = KanbanManager::normalizeWorkspacePath(info.path);
        const QString relNorm = KanbanManager::normalizeWorkspacePath(info.relativePath);
#ifdef Q_OS_WIN
        if (absNorm.compare(normRepoPath, Qt::CaseInsensitive) == 0
            || relNorm.compare(normRepoPath, Qt::CaseInsensitive) == 0) {
            return &info;
        }
#else
        if (absNorm == normRepoPath || relNorm == normRepoPath) {
            return &info;
        }
#endif
    }
    return nullptr;
}

QString ProjectHubDialog::repoDisplayName(const OfflineProject &project, const QString &repoId) const
{
    for (const ProjectRepo &r : project.repos) {
        if (r.id == repoId) {
            return r.name;
        }
    }
    return QString();
}

QString ProjectHubDialog::versionDisplayName(const OfflineProject &project, const QString &versionId) const
{
    for (const ProjectVersion &v : project.versions) {
        if (v.id == versionId) {
            return v.name;
        }
    }
    return QString();
}

QString ProjectHubDialog::milestoneDisplayName(const OfflineProject &project, const QString &milestoneId) const
{
    for (const ProjectMilestone &m : project.milestones) {
        if (m.id == milestoneId) {
            return m.title;
        }
    }
    return QString();
}

QString ProjectHubDialog::featureDisplayName(const OfflineProject &project, const QString &featureId) const
{
    for (const ProjectFeature &f : project.features) {
        if (f.id == featureId) {
            return f.title;
        }
    }
    return QString();
}

void ProjectHubDialog::refreshOverviewTab()
{
    m_boardsTable->setRowCount(0);
    m_reposTable->setRowCount(0);

    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        m_overviewMetaLabel->setText(tr("No project selected"));
        m_overviewDescLabel->clear();
        return;
    }

    m_overviewMetaLabel->setText(
        tr("%1   •   slug: %2   •   status: %3   •   workspace: %4")
            .arg(p->name, p->slug, p->status, p->workspacePath.isEmpty() ? tr("(global)") : p->workspacePath));
    m_overviewDescLabel->setText(p->description.trimmed().isEmpty() ? tr("(No description)") : p->description.trimmed());

    for (const QString &bid : p->boardIds) {
        const KanbanBoard *b = m_kanban.findBoard(bid);
        const int row = m_boardsTable->rowCount();
        m_boardsTable->insertRow(row);
        auto *titleItem = new QTableWidgetItem(b ? b->title : tr("(missing: %1)").arg(bid));
        titleItem->setData(Qt::UserRole, bid);
        m_boardsTable->setItem(row, 0, titleItem);
        m_boardsTable->setItem(row, 1, new QTableWidgetItem(bid == p->defaultBoardId ? tr("Default") : QString()));
        int cardCount = 0;
        if (b) {
            for (const KanbanStack &s : b->stacks) {
                cardCount += s.cards.size();
            }
        }
        m_boardsTable->setItem(row, 2, new QTableWidgetItem(b ? QString::number(b->stacks.size()) : QStringLiteral("0")));
        m_boardsTable->setItem(row, 3, new QTableWidgetItem(QString::number(cardCount)));
    }

    const bool dark = isDarkMode();
    for (const ProjectRepo &r : p->repos) {
        const ProjectInfo *live = matchDiscoveredRepo(r);
        const int row = m_reposTable->rowCount();
        m_reposTable->insertRow(row);
        auto *nameItem = new QTableWidgetItem(r.name);
        nameItem->setData(Qt::UserRole, r.id);
        m_reposTable->setItem(row, 0, nameItem);
        m_reposTable->setItem(row, 1, new QTableWidgetItem(r.path));
        m_reposTable->setItem(row, 2, new QTableWidgetItem(r.role));
        m_reposTable->setItem(row, 3, new QTableWidgetItem(r.defaultBranch));
        auto *statusItem = new QTableWidgetItem(formatRepoLiveStatus(live));
        if (live && live->isGitRepo) {
            statusItem->setForeground(live->isGitDirty()
                                          ? (dark ? QColor(0xff, 0xb3, 0x40) : QColor(0xc2, 0x62, 0x00))
                                          : (dark ? QColor(0x66, 0xbb, 0x6a) : QColor(0x1e, 0x7e, 0x34)));
        }
        m_reposTable->setItem(row, 4, statusItem);
        m_reposTable->setItem(row, 5, new QTableWidgetItem(r.notes));
    }
}

void ProjectHubDialog::onAttachBoard()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    const QList<KanbanBoard> boards = m_kanban.boards(true);
    if (boards.isEmpty()) {
        QMessageBox::information(this, tr("No Boards"), tr("No Kanban boards exist yet. Use \"Create Board...\" instead."));
        return;
    }
    QStringList names;
    for (const KanbanBoard &b : boards) {
        names << b.title;
    }
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, tr("Attach Kanban Board"), tr("Board:"), names, 0, false, &ok);
    if (!ok) {
        return;
    }
    const int idx = names.indexOf(chosen);
    if (idx < 0) {
        return;
    }
    m_plan.linkBoard(p->id, boards.at(idx).id);
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onCreateBoard()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    bool ok = false;
    const QString title = QInputDialog::getText(this,
                                                tr("Create Kanban Board"),
                                                tr("Board title:"),
                                                QLineEdit::Normal,
                                                p->name,
                                                &ok);
    if (!ok || title.trimmed().isEmpty()) {
        return;
    }
    const QString bid = m_kanban.createBoard(title.trimmed(), p->color, m_workspaceRoot, true);
    if (bid.isEmpty() || !saveKanban()) {
        return;
    }
    m_plan.linkBoard(p->id, bid, p->defaultBoardId.isEmpty());
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onSetDefaultBoard()
{
    const int row = m_boardsTable->currentRow();
    if (row < 0) {
        return;
    }
    const QString bid = m_boardsTable->item(row, 0)->data(Qt::UserRole).toString();
    m_plan.setDefaultBoard(m_activeProjectId, bid);
    saveProjects();
    refreshOverviewTab();
}

void ProjectHubDialog::onUnlinkBoard()
{
    const int row = m_boardsTable->currentRow();
    if (row < 0) {
        return;
    }
    const QString bid = m_boardsTable->item(row, 0)->data(Qt::UserRole).toString();
    m_plan.unlinkBoard(m_activeProjectId, bid);
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onOpenBoard(const QString &boardId)
{
    QString target = boardId;
    if (target.isEmpty()) {
        if (m_boardsTable->currentRow() >= 0) {
            target = m_boardsTable->item(m_boardsTable->currentRow(), 0)->data(Qt::UserRole).toString();
        } else if (const OfflineProject *p = m_plan.findProject(m_activeProjectId)) {
            target = p->defaultBoardId;
        }
    }
    KanbanDialog dlg(m_workspaceRoot, m_settings, this, target);
    dlg.exec();
    m_kanban.load();
    refreshAllTabs();
}

void ProjectHubDialog::onAddWorkspaceRepos()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    if (m_discoveredRepos.isEmpty()) {
        QMessageBox::information(this, tr("No Workspace Repos"), tr("No workspace repositories were discovered."));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Add Workspace Repositories"));
    dlg.resize(520, 440);
    auto *layout = new QVBoxLayout(&dlg);
    auto *filterEdit = new QLineEdit(&dlg);
    filterEdit->setPlaceholderText(tr("Filter repositories..."));
    layout->addWidget(filterEdit);

    auto *list = new QListWidget(&dlg);
    for (const ProjectInfo &info : m_discoveredRepos) {
        const QString rel = info.relativePath.isEmpty() ? info.name : info.relativePath;
        auto *item = new QListWidgetItem(QStringLiteral("%1  (%2)").arg(info.name, rel), list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
        item->setData(Qt::UserRole, info.name);
        item->setData(Qt::UserRole + 1, rel);
        item->setData(Qt::UserRole + 2, info.gitBranch.isEmpty() ? QStringLiteral("main") : info.gitBranch);
    }
    layout->addWidget(list, 1);

    connect(filterEdit, &QLineEdit::textChanged, &dlg, [list](const QString &q) {
        const QString lower = q.trimmed().toLower();
        for (int i = 0; i < list->count(); ++i) {
            QListWidgetItem *item = list->item(i);
            item->setHidden(!lower.isEmpty() && !item->text().toLower().contains(lower));
        }
    });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    int added = 0;
    for (int i = 0; i < list->count(); ++i) {
        QListWidgetItem *item = list->item(i);
        if (item->checkState() != Qt::Checked) {
            continue;
        }
        const QString name = item->data(Qt::UserRole).toString();
        const QString rel = item->data(Qt::UserRole + 1).toString();
        const QString branch = item->data(Qt::UserRole + 2).toString();
        if (!m_plan.findRepo(p->id, rel)) {
            m_plan.addRepo(p->id, name, rel, QString(), branch);
            ++added;
        }
    }
    if (added > 0) {
        saveProjects();
        refreshAllTabs();
    }
}

void ProjectHubDialog::onAddCustomRepo()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    RepoEditDialog dlg(tr("Add Custom Repository"), nullptr, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_plan.addRepo(p->id, dlg.repoName(), dlg.repoPath(), dlg.repoRole(), dlg.defaultBranch(), dlg.notes());
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onEditRepo()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const int row = m_reposTable->currentRow();
    if (!p || row < 0) {
        return;
    }
    const QString rid = m_reposTable->item(row, 0)->data(Qt::UserRole).toString();
    const ProjectRepo *r = m_plan.findRepo(p->id, rid);
    if (!r) {
        return;
    }
    RepoEditDialog dlg(tr("Edit Repository"), r, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_plan.updateRepo(p->id, rid, dlg.repoName(), dlg.repoPath(), dlg.repoRole(), dlg.defaultBranch(), dlg.notes());
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onRemoveRepo()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const int row = m_reposTable->currentRow();
    if (!p || row < 0) {
        return;
    }
    const QString rid = m_reposTable->item(row, 0)->data(Qt::UserRole).toString();
    if (QMessageBox::warning(this,
                             tr("Remove Repository"),
                             tr("Remove this repository link from the project?"),
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::No)
        == QMessageBox::Yes) {
        m_plan.removeRepo(p->id, rid);
        saveProjects();
        refreshAllTabs();
    }
}

void ProjectHubDialog::refreshSpecsTab()
{
    m_populating = true;
    m_specsList->clear();
    m_specVersionCombo->clear();
    m_specVersionCombo->addItem(tr("(None)"), QString());

    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        m_specTitleEdit->clear();
        m_specFilePathEdit->clear();
        m_specSummaryEdit->clear();
        m_specContentEdit->clear();
        m_populating = false;
        return;
    }

    for (const ProjectVersion &v : p->versions) {
        m_specVersionCombo->addItem(v.name, v.id);
    }

    int targetRow = -1;
    for (int i = 0; i < p->specs.size(); ++i) {
        const ProjectSpec &s = p->specs.at(i);
        auto *item = new QListWidgetItem(QStringLiteral("%1  [%2]").arg(s.title, s.status), m_specsList);
        item->setData(Qt::UserRole, s.id);
        if (s.id == m_selectedSpecId) {
            targetRow = i;
        }
    }
    if (targetRow < 0 && m_specsList->count() > 0) {
        targetRow = 0;
    }
    if (targetRow >= 0) {
        m_specsList->setCurrentRow(targetRow);
        m_selectedSpecId = m_specsList->item(targetRow)->data(Qt::UserRole).toString();
    } else {
        m_selectedSpecId.clear();
    }
    m_populating = false;
    loadSelectedSpecIntoEditor();
}

void ProjectHubDialog::loadSelectedSpecIntoEditor()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const ProjectSpec *s = p ? m_plan.findSpec(p->id, m_selectedSpecId) : nullptr;
    if (!p || !s) {
        m_specTitleEdit->clear();
        m_specFilePathEdit->clear();
        m_specSummaryEdit->clear();
        m_specContentEdit->clear();
        return;
    }
    m_specTitleEdit->setText(s->title);
    m_specStatusCombo->setCurrentIndex(qMax(0, m_specStatusCombo->findData(s->status)));
    m_specVersionCombo->setCurrentIndex(qMax(0, m_specVersionCombo->findData(s->versionId)));
    m_specFilePathEdit->setText(s->filePath);
    m_specSummaryEdit->setText(s->summary);
    m_specContentEdit->setPlainText(m_plan.readSpecContent(p->id, s->id, m_workspaceRoot));
}

void ProjectHubDialog::onSpecSelectionChanged()
{
    if (m_populating) {
        return;
    }
    if (QListWidgetItem *item = m_specsList->currentItem()) {
        m_selectedSpecId = item->data(Qt::UserRole).toString();
    } else {
        m_selectedSpecId.clear();
    }
    loadSelectedSpecIntoEditor();
}

void ProjectHubDialog::onNewSpec()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    bool ok = false;
    const QString title = QInputDialog::getText(this, tr("New Spec"), tr("Spec title:"), QLineEdit::Normal, QString(), &ok);
    if (!ok || title.trimmed().isEmpty()) {
        return;
    }
    const QString sid = m_plan.addSpec(p->id, title.trimmed());
    saveProjects();
    m_selectedSpecId = sid;
    refreshSpecsTab();
}

void ProjectHubDialog::onCreateLocalSpecFile()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    bool ok = false;
    const QString title = QInputDialog::getText(this,
                                                tr("Create Local Markdown Spec"),
                                                tr("Spec title:"),
                                                QLineEdit::Normal,
                                                QString(),
                                                &ok);
    if (!ok || title.trimmed().isEmpty()) {
        return;
    }
    const QString relPath = ProjectPlanManager::createLocalSpecFilePath(p->slug, title.trimmed());
    const QString sid = m_plan.addSpec(p->id, title.trimmed(), QStringLiteral("draft"), relPath);
    QString err;
    const QString initialMd = QStringLiteral("# %1\n\n").arg(title.trimmed());
    if (!m_plan.writeSpecFile(p->id, sid, m_workspaceRoot, initialMd, &err)) {
        QMessageBox::warning(this, tr("File Error"), err);
    }
    saveProjects();
    m_selectedSpecId = sid;
    refreshSpecsTab();
}

void ProjectHubDialog::onLinkExistingSpecFile()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        tr("Link Existing Markdown Spec"),
        m_workspaceRoot,
        tr("Markdown Files (*.md *.markdown);;All Files (*)"));
    if (filePath.isEmpty()) {
        return;
    }
    QString storedPath = KanbanManager::normalizeWorkspacePath(filePath);
    if (!m_workspaceRoot.isEmpty()) {
        const QString rel = QDir(m_workspaceRoot).relativeFilePath(filePath);
        if (!rel.startsWith(QStringLiteral(".."))) {
            storedPath = KanbanManager::normalizeWorkspacePath(rel);
        }
    }
    const QString defaultTitle = QFileInfo(filePath).completeBaseName();
    const QString sid = m_plan.addSpec(p->id, defaultTitle, QStringLiteral("draft"), storedPath);
    saveProjects();
    m_selectedSpecId = sid;
    refreshSpecsTab();
}

void ProjectHubDialog::onSaveSpec()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const ProjectSpec *s = p ? m_plan.findSpec(p->id, m_selectedSpecId) : nullptr;
    if (!p || !s) {
        return;
    }
    const QString title = m_specTitleEdit->text().trimmed();
    if (title.isEmpty()) {
        QMessageBox::information(this, tr("Validation"), tr("Spec title cannot be empty."));
        return;
    }
    const QString filePath = m_specFilePathEdit->text().trimmed();
    const QString body = m_specContentEdit->toPlainText();
    const QString inlineContent = filePath.isEmpty() ? body : QString();
    m_plan.updateSpec(p->id,
                      s->id,
                      title,
                      m_specStatusCombo->currentData().toString(),
                      filePath,
                      m_specSummaryEdit->text(),
                      inlineContent,
                      m_specVersionCombo->currentData().toString(),
                      s->repoIds);
    if (!filePath.isEmpty()) {
        QString err;
        if (!m_plan.writeSpecFile(p->id, s->id, m_workspaceRoot, body, &err)) {
            QMessageBox::warning(this, tr("Write Failed"), err);
        }
    }
    saveProjects();
    refreshSpecsTab();
}

void ProjectHubDialog::onDeleteSpec()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p || m_selectedSpecId.isEmpty()) {
        return;
    }
    if (QMessageBox::warning(this,
                             tr("Delete Spec"),
                             tr("Remove this spec entry from projects.json?\n(Any .md file on disk will not be deleted.)"),
                             QMessageBox::Yes | QMessageBox::No,
                             QMessageBox::No)
        == QMessageBox::Yes) {
        m_plan.deleteSpec(p->id, m_selectedSpecId);
        m_selectedSpecId.clear();
        saveProjects();
        refreshAllTabs();
    }
}

void ProjectHubDialog::refreshVersionsMilestonesTab()
{
    m_populating = true;
    m_versionsTable->setRowCount(0);
    const QString prevFilter = m_milestoneVersionFilter->currentData().toString();
    m_milestoneVersionFilter->clear();
    m_milestoneVersionFilter->addItem(tr("All Versions"), QString());

    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        m_populating = false;
        m_milestonesTable->setRowCount(0);
        return;
    }

    for (const ProjectVersion &v : p->versions) {
        m_milestoneVersionFilter->addItem(v.name, v.id);
        const int row = m_versionsTable->rowCount();
        m_versionsTable->insertRow(row);
        auto *nameItem = new QTableWidgetItem(v.name);
        nameItem->setData(Qt::UserRole, v.id);
        m_versionsTable->setItem(row, 0, nameItem);
        m_versionsTable->setItem(row, 1, new QTableWidgetItem(v.status));
        m_versionsTable->setItem(row, 2, new QTableWidgetItem(v.startDate));
        m_versionsTable->setItem(row, 3, new QTableWidgetItem(v.releaseDate));

        QStringList refParts;
        for (auto it = v.repoRefs.cbegin(); it != v.repoRefs.cend(); ++it) {
            const QString rName = repoDisplayName(*p, it.key());
            refParts << QStringLiteral("%1=%2").arg(rName.isEmpty() ? it.key() : rName, it.value());
        }
        m_versionsTable->setItem(row, 4, new QTableWidgetItem(refParts.join(QStringLiteral(", "))));
        m_versionsTable->setItem(row, 5, new QTableWidgetItem(v.summary));
    }

    const int restoreIdx = m_milestoneVersionFilter->findData(prevFilter);
    m_milestoneVersionFilter->setCurrentIndex(restoreIdx >= 0 ? restoreIdx : 0);
    m_populating = false;
    refreshMilestoneTable();
}

void ProjectHubDialog::refreshMilestoneTable()
{
    m_milestonesTable->setRowCount(0);
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    const QString verFilter = m_milestoneVersionFilter->currentData().toString();
    for (const ProjectMilestone &m : p->milestones) {
        if (!verFilter.isEmpty() && m.versionId != verFilter) {
            continue;
        }
        int totalF = 0;
        int doneF = 0;
        for (const ProjectFeature &f : p->features) {
            if (f.milestoneId == m.id) {
                ++totalF;
                if (f.status == QLatin1String("done")) {
                    ++doneF;
                }
            }
        }
        const int row = m_milestonesTable->rowCount();
        m_milestonesTable->insertRow(row);
        auto *titleItem = new QTableWidgetItem(m.title);
        titleItem->setData(Qt::UserRole, m.id);
        m_milestonesTable->setItem(row, 0, titleItem);
        m_milestonesTable->setItem(row, 1, new QTableWidgetItem(versionDisplayName(*p, m.versionId)));
        m_milestonesTable->setItem(row, 2, new QTableWidgetItem(m.status));
        m_milestonesTable->setItem(row, 3, new QTableWidgetItem(m.startDate));
        m_milestonesTable->setItem(row, 4, new QTableWidgetItem(m.dueDate));
        m_milestonesTable->setItem(row, 5, new QTableWidgetItem(tr("%1 / %2 features").arg(doneF).arg(totalF)));
    }
}

void ProjectHubDialog::onAddVersion()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    VersionEditDialog dlg(tr("Add Version"), *p, nullptr, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_plan.addVersion(p->id, dlg.versionName(), dlg.status(), dlg.startDate(), dlg.releaseDate(), dlg.summary(), dlg.repoRefs());
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onEditVersion()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const int row = m_versionsTable->currentRow();
    if (!p || row < 0) {
        return;
    }
    const QString vid = m_versionsTable->item(row, 0)->data(Qt::UserRole).toString();
    const ProjectVersion *v = m_plan.findVersion(p->id, vid);
    if (!v) {
        return;
    }
    VersionEditDialog dlg(tr("Edit Version"), *p, v, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_plan.updateVersion(p->id, vid, dlg.versionName(), dlg.status(), dlg.startDate(), dlg.releaseDate(), dlg.summary(), dlg.repoRefs());
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onDeleteVersion()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const int row = m_versionsTable->currentRow();
    if (!p || row < 0) {
        return;
    }
    const QString vid = m_versionsTable->item(row, 0)->data(Qt::UserRole).toString();
    if (QMessageBox::warning(this, tr("Delete Version"), tr("Delete this version? Linked references will be cleared."), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
        m_plan.deleteVersion(p->id, vid);
        saveProjects();
        refreshAllTabs();
    }
}

void ProjectHubDialog::onAddMilestone()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    const QString defaultVer = m_milestoneVersionFilter->currentData().toString();
    MilestoneEditDialog dlg(tr("Add Milestone"), *p, nullptr, defaultVer, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_plan.addMilestone(p->id, dlg.milestoneTitle(), dlg.description(), dlg.versionId(), dlg.status(), dlg.startDate(), dlg.dueDate());
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onEditMilestone()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const int row = m_milestonesTable->currentRow();
    if (!p || row < 0) {
        return;
    }
    const QString mid = m_milestonesTable->item(row, 0)->data(Qt::UserRole).toString();
    const ProjectMilestone *m = m_plan.findMilestone(p->id, mid);
    if (!m) {
        return;
    }
    MilestoneEditDialog dlg(tr("Edit Milestone"), *p, m, m->versionId, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_plan.updateMilestone(p->id, mid, dlg.milestoneTitle(), dlg.description(), dlg.versionId(), dlg.status(), dlg.startDate(), dlg.dueDate());
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onDeleteMilestone()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const int row = m_milestonesTable->currentRow();
    if (!p || row < 0) {
        return;
    }
    const QString mid = m_milestonesTable->item(row, 0)->data(Qt::UserRole).toString();
    if (QMessageBox::warning(this, tr("Delete Milestone"), tr("Delete this milestone? Linked feature references will be cleared."), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
        m_plan.deleteMilestone(p->id, mid);
        saveProjects();
        refreshAllTabs();
    }
}

void ProjectHubDialog::refreshFeatureFilters()
{
    m_populating = true;
    const QString prevVer = m_featureVersionFilter->currentData().toString();
    const QString prevMs = m_featureMilestoneFilter->currentData().toString();
    const QString prevRepo = m_featureRepoFilter->currentData().toString();
    const QString prevSchedVer = m_scheduleVersionFilter->currentData().toString();

    m_featureVersionFilter->clear();
    m_featureMilestoneFilter->clear();
    m_featureRepoFilter->clear();
    m_scheduleVersionFilter->clear();

    m_featureVersionFilter->addItem(tr("All"), QString());
    m_featureMilestoneFilter->addItem(tr("All"), QString());
    m_featureRepoFilter->addItem(tr("All"), QString());
    m_scheduleVersionFilter->addItem(tr("All"), QString());

    if (const OfflineProject *p = m_plan.findProject(m_activeProjectId)) {
        for (const ProjectVersion &v : p->versions) {
            m_featureVersionFilter->addItem(v.name, v.id);
            m_scheduleVersionFilter->addItem(v.name, v.id);
        }
        for (const ProjectMilestone &m : p->milestones) {
            m_featureMilestoneFilter->addItem(m.title, m.id);
        }
        for (const ProjectRepo &r : p->repos) {
            m_featureRepoFilter->addItem(r.name, r.id);
        }
    }

    m_featureVersionFilter->setCurrentIndex(qMax(0, m_featureVersionFilter->findData(prevVer)));
    m_featureMilestoneFilter->setCurrentIndex(qMax(0, m_featureMilestoneFilter->findData(prevMs)));
    m_featureRepoFilter->setCurrentIndex(qMax(0, m_featureRepoFilter->findData(prevRepo)));
    m_scheduleVersionFilter->setCurrentIndex(qMax(0, m_scheduleVersionFilter->findData(prevSchedVer)));
    m_populating = false;
}

void ProjectHubDialog::refreshFeaturesTab()
{
    m_featuresTable->setRowCount(0);
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }

    const QString verF = m_featureVersionFilter->currentData().toString();
    const QString msF = m_featureMilestoneFilter->currentData().toString();
    const QString repoF = m_featureRepoFilter->currentData().toString();
    const QString statusF = m_featureStatusFilter->currentData().toString();

    for (const ProjectFeature &f : p->features) {
        if (!verF.isEmpty() && f.versionId != verF) {
            continue;
        }
        if (!msF.isEmpty() && f.milestoneId != msF) {
            continue;
        }
        if (!repoF.isEmpty() && !f.repoIds.contains(repoF)) {
            continue;
        }
        if (!statusF.isEmpty() && f.status != statusF) {
            continue;
        }

        const QList<KanbanCardRef> linkedCards = m_kanban.findCardsByFeature(f.id);
        int doneCards = 0;
        for (const KanbanCardRef &ref : linkedCards) {
            if (ref.card.done) {
                ++doneCards;
            }
        }

        QStringList rLabels;
        for (const QString &rid : f.repoIds) {
            const QString n = repoDisplayName(*p, rid);
            rLabels << (n.isEmpty() ? rid : n);
        }

        const int row = m_featuresTable->rowCount();
        m_featuresTable->insertRow(row);
        auto *titleItem = new QTableWidgetItem(f.title);
        titleItem->setData(Qt::UserRole, f.id);
        m_featuresTable->setItem(row, 0, titleItem);
        m_featuresTable->setItem(row, 1, new QTableWidgetItem(f.status));
        m_featuresTable->setItem(row, 2, new QTableWidgetItem(f.priority));
        m_featuresTable->setItem(row, 3, new QTableWidgetItem(versionDisplayName(*p, f.versionId)));
        m_featuresTable->setItem(row, 4, new QTableWidgetItem(milestoneDisplayName(*p, f.milestoneId)));
        m_featuresTable->setItem(row, 5, new QTableWidgetItem(rLabels.join(QStringLiteral(", "))));
        m_featuresTable->setItem(row, 6, new QTableWidgetItem(f.dueDate));
        m_featuresTable->setItem(row, 7, new QTableWidgetItem(tr("%1 / %2").arg(doneCards).arg(linkedCards.size())));
    }
}

void ProjectHubDialog::onAddFeature()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    FeatureEditDialog dlg(tr("Add Feature"), *p, nullptr, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_plan.addFeature(p->id,
                      dlg.featureTitle(),
                      dlg.description(),
                      dlg.status(),
                      dlg.priority(),
                      dlg.versionId(),
                      dlg.milestoneId(),
                      dlg.specId(),
                      dlg.repoIds(),
                      dlg.startDate(),
                      dlg.dueDate());
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onEditFeature()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const int row = m_featuresTable->currentRow();
    if (!p || row < 0) {
        return;
    }
    const QString fid = m_featuresTable->item(row, 0)->data(Qt::UserRole).toString();
    const ProjectFeature *f = m_plan.findFeature(p->id, fid);
    if (!f) {
        return;
    }
    FeatureEditDialog dlg(tr("Edit Feature"), *p, f, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_plan.updateFeature(p->id,
                         fid,
                         dlg.featureTitle(),
                         dlg.description(),
                         dlg.status(),
                         dlg.priority(),
                         dlg.versionId(),
                         dlg.milestoneId(),
                         dlg.specId(),
                         dlg.repoIds(),
                         dlg.startDate(),
                         dlg.dueDate(),
                         f->boardId,
                         f->cardIds);
    saveProjects();
    refreshAllTabs();
}

void ProjectHubDialog::onDeleteFeature()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const int row = m_featuresTable->currentRow();
    if (!p || row < 0) {
        return;
    }
    const QString fid = m_featuresTable->item(row, 0)->data(Qt::UserRole).toString();
    if (QMessageBox::warning(this, tr("Delete Feature"), tr("Delete this feature?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
        m_plan.deleteFeature(p->id, fid);
        saveProjects();
        refreshAllTabs();
    }
}

void ProjectHubDialog::onCreateKanbanCardFromFeature()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    const int row = m_featuresTable->currentRow();
    if (!p || row < 0) {
        return;
    }
    const QString fid = m_featuresTable->item(row, 0)->data(Qt::UserRole).toString();
    QString err;
    const QString cardId = m_plan.createLinkedKanbanCard(p->id, fid, m_kanban, QString(), QString(), &err);
    if (cardId.isEmpty()) {
        QMessageBox::warning(this, tr("Cannot Create Card"), err);
        return;
    }
    saveKanban();
    saveProjects();
    refreshAllTabs();
    QMessageBox::information(this, tr("Card Created"), tr("Created linked Kanban card for the selected feature."));
}

void ProjectHubDialog::refreshScheduleTab()
{
    m_scheduleTable->setRowCount(0);
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        m_scheduleSummaryLabel->clear();
        return;
    }

    const QString mode = m_scheduleModeCombo->currentData().toString();
    const QString verFilter = m_scheduleVersionFilter->currentData().toString();
    const QList<ScheduleItem> items = m_plan.buildSchedule(p->id, &m_kanban, verFilter, true);

    const bool dark = isDarkMode();
    const QColor overdueFg = dark ? QColor(0xfc, 0xa5, 0xa5) : QColor(0x99, 0x1b, 0x1b);
    const QColor overdueBg = dark ? QColor(0x45, 0x1a, 0x1a) : QColor(0xfe, 0xe2, 0xe2);
    const QDate today = QDate::currentDate();

    int shown = 0;
    int overdueCount = 0;
    for (const ScheduleItem &item : items) {
        if (mode == QLatin1String("vm")
            && item.kind != QLatin1String("version")
            && item.kind != QLatin1String("milestone")) {
            continue;
        }
        if (mode == QLatin1String("overdue_upcoming")) {
            const QDate d = QDate::fromString(item.dueDate, Qt::ISODate);
            const bool upcoming = (!item.done && d.isValid() && d >= today && d <= today.addDays(30));
            if (!item.overdue && !upcoming) {
                continue;
            }
        }
        const int row = m_scheduleTable->rowCount();
        m_scheduleTable->insertRow(row);
        const QString primaryDate = !item.dueDate.isEmpty() ? item.dueDate : item.startDate;
        QString window = item.summary;
        if (!item.startDate.isEmpty() && !item.dueDate.isEmpty()) {
            window = QStringLiteral("%1 -> %2").arg(item.startDate, item.dueDate);
        }
        const QStringList cols = {
            primaryDate,
            item.kind,
            item.title,
            item.status,
            item.versionName,
            window,
            item.overdue ? tr("OVERDUE") : QString(),
        };
        for (int c = 0; c < cols.size(); ++c) {
            auto *cell = new QTableWidgetItem(cols.at(c));
            if (item.overdue) {
                cell->setForeground(overdueFg);
                cell->setBackground(overdueBg);
            }
            m_scheduleTable->setItem(row, c, cell);
        }
        ++shown;
        if (item.overdue) {
            ++overdueCount;
        }
    }
    m_scheduleSummaryLabel->setText(tr("%1 items  •  %2 overdue").arg(shown).arg(overdueCount));
}

void ProjectHubDialog::refreshTaskBoardTab()
{
    m_tasksTable->setRowCount(0);
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        m_taskSummaryLabel->clear();
        return;
    }

    const bool linkedOnly = (m_taskScopeCombo->currentData().toString() == QLatin1String("linked"));
    QList<KanbanCardRef> rows;
    if (linkedOnly) {
        rows = m_kanban.findCardsByProject(p->id);
    } else {
        for (const QString &bid : p->boardIds) {
            const KanbanBoard *b = m_kanban.findBoard(bid);
            if (!b) {
                continue;
            }
            for (const KanbanStack &s : b->stacks) {
                for (const KanbanCard &c : s.cards) {
                    KanbanCardRef ref;
                    ref.boardId = b->id;
                    ref.boardTitle = b->title;
                    ref.stackId = s.id;
                    ref.stackTitle = s.title;
                    ref.card = c;
                    rows.append(std::move(ref));
                }
            }
        }
    }

    int doneCount = 0;
    for (const KanbanCardRef &ref : rows) {
        if (ref.card.done) {
            ++doneCount;
        }
        const int r = m_tasksTable->rowCount();
        m_tasksTable->insertRow(r);
        auto *doneItem = new QTableWidgetItem(ref.card.done ? tr("✓ Done") : tr("Open"));
        doneItem->setData(Qt::UserRole, ref.boardId);
        doneItem->setData(Qt::UserRole + 1, ref.card.id);
        doneItem->setData(Qt::UserRole + 2, ref.card.done);
        m_tasksTable->setItem(r, 0, doneItem);
        m_tasksTable->setItem(r, 1, new QTableWidgetItem(ref.card.title));
        m_tasksTable->setItem(r, 2, new QTableWidgetItem(ref.boardTitle));
        m_tasksTable->setItem(r, 3, new QTableWidgetItem(ref.stackTitle));
        m_tasksTable->setItem(r, 4, new QTableWidgetItem(ref.card.dueDate));
        m_tasksTable->setItem(r, 5, new QTableWidgetItem(featureDisplayName(*p, ref.card.featureId)));
        m_tasksTable->setItem(r, 6, new QTableWidgetItem(versionDisplayName(*p, ref.card.versionId)));
    }
    m_taskSummaryLabel->setText(tr("%1 / %2 done").arg(doneCount).arg(rows.size()));
}

void ProjectHubDialog::onAddLinkedTask()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    if (!p) {
        return;
    }
    const QString bid = p->defaultBoardId.isEmpty()
                            ? (p->boardIds.isEmpty() ? QString() : p->boardIds.first())
                            : p->defaultBoardId;
    if (bid.isEmpty() || !m_kanban.findBoard(bid)) {
        QMessageBox::information(this, tr("No Linked Board"), tr("Attach or create a Kanban board on the Overview & Repos tab first."));
        return;
    }
    bool ok = false;
    const QString title = QInputDialog::getText(this, tr("Add Linked Task"), tr("Task title:"), QLineEdit::Normal, QString(), &ok);
    if (!ok || title.trimmed().isEmpty()) {
        return;
    }
    const QString cid = m_kanban.createCard(bid, QString(), title.trimmed());
    if (cid.isEmpty()) {
        QMessageBox::warning(this, tr("Error"), tr("Failed to create card (ensure board has an active stack)."));
        return;
    }
    m_kanban.setCardLinks(bid, cid, p->id, QString(), QString(), QString(), QString());
    saveKanban();
    refreshAllTabs();
}

void ProjectHubDialog::onToggleSelectedTaskDone()
{
    const int row = m_tasksTable->currentRow();
    if (row < 0) {
        return;
    }
    QTableWidgetItem *item = m_tasksTable->item(row, 0);
    const QString bid = item->data(Qt::UserRole).toString();
    const QString cid = item->data(Qt::UserRole + 1).toString();
    const bool done = item->data(Qt::UserRole + 2).toBool();
    if (m_kanban.setCardDone(bid, cid, !done)) {
        saveKanban();
        refreshAllTabs();
    }
}

void ProjectHubDialog::onMoveSelectedTaskStack()
{
    const int row = m_tasksTable->currentRow();
    if (row < 0) {
        return;
    }
    QTableWidgetItem *item = m_tasksTable->item(row, 0);
    const QString bid = item->data(Qt::UserRole).toString();
    const QString cid = item->data(Qt::UserRole + 1).toString();
    const KanbanBoard *b = m_kanban.findBoard(bid);
    if (!b || b->stacks.isEmpty()) {
        return;
    }
    QStringList names;
    QStringList ids;
    for (const KanbanStack &s : b->stacks) {
        if (!s.archived) {
            names << s.title;
            ids << s.id;
        }
    }
    if (names.isEmpty()) {
        return;
    }
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, tr("Move Card to Stack"), tr("Target stack:"), names, 0, false, &ok);
    if (!ok) {
        return;
    }
    const int idx = names.indexOf(chosen);
    if (idx >= 0 && m_kanban.moveCard(bid, cid, ids.at(idx))) {
        saveKanban();
        refreshAllTabs();
    }
}

void ProjectHubDialog::onOpenFullKanban()
{
    const OfflineProject *p = m_plan.findProject(m_activeProjectId);
    onOpenBoard(p ? p->defaultBoardId : QString());
}
