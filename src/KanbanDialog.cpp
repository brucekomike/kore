#include "KanbanDialog.h"

#include "AppSettings.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QStyleHints>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>

namespace {

constexpr const char *kGeometryKey = "kanban";

const QStringList kColorSwatches = {
    QStringLiteral("3b82f6"), // blue
    QStringLiteral("31cc7c"), // emerald
    QStringLiteral("f59e0b"), // amber
    QStringLiteral("ef4444"), // red
    QStringLiteral("8b5cf6"), // violet
    QStringLiteral("06b6d4"), // cyan
    QStringLiteral("ec4899"), // pink
    QStringLiteral("64748b"), // slate
};

QColor parseHexColor(const QString &hex, const QString &fallback)
{
    const QString norm = KanbanManager::normalizeColor(hex, fallback);
    return QColor(QLatin1Char('#') + norm);
}

QColor contrastTextColor(const QColor &bg)
{
    // Relative luminance approximation
    const double lum = 0.299 * bg.red() + 0.587 * bg.green() + 0.114 * bg.blue();
    return lum > 155.0 ? QColor(0x11, 0x18, 0x27) : QColor(0xff, 0xff, 0xff);
}

bool isTextInputFocused()
{
    QWidget *fw = QApplication::focusWidget();
    if (!fw) {
        return false;
    }
    return qobject_cast<QLineEdit *>(fw) != nullptr
           || qobject_cast<QPlainTextEdit *>(fw) != nullptr
           || qobject_cast<QTextEdit *>(fw) != nullptr
           || qobject_cast<QAbstractSpinBox *>(fw) != nullptr;
}

class ColorSwatchPicker final : public QWidget
{
public:
    explicit ColorSwatchPicker(const QString &initialColor, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_color(KanbanManager::normalizeColor(initialColor, kColorSwatches.first()))
    {
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(6);

        for (const QString &hex : kColorSwatches) {
            auto *btn = new QPushButton(this);
            btn->setFixedSize(24, 24);
            btn->setCursor(Qt::PointingHandCursor);
            btn->setToolTip(QLatin1Char('#') + hex);
            btn->setProperty("swatchHex", hex);
            connect(btn, &QPushButton::clicked, this, [this, hex]() {
                setColor(hex);
            });
            m_buttons.append(btn);
            layout->addWidget(btn);
        }
        layout->addStretch();
        updateStyles();
    }

    QString color() const { return m_color; }

    void setColor(const QString &hex)
    {
        m_color = KanbanManager::normalizeColor(hex, kColorSwatches.first());
        updateStyles();
    }

private:
    void updateStyles()
    {
        for (QPushButton *btn : m_buttons) {
            const QString hex = btn->property("swatchHex").toString();
            const bool selected = (hex.compare(m_color, Qt::CaseInsensitive) == 0);
            btn->setStyleSheet(QStringLiteral(
                                   "QPushButton { background-color: #%1; border: %2; border-radius: 12px; }")
                                   .arg(hex,
                                        selected ? QStringLiteral("3px solid palette(text)")
                                                 : QStringLiteral("1px solid palette(mid)")));
        }
    }

    QString m_color;
    QList<QPushButton *> m_buttons;
};

class CardFrame final : public QFrame
{
public:
    explicit CardFrame(std::function<void()> onDoubleClick, QWidget *parent = nullptr)
        : QFrame(parent)
        , m_onDoubleClick(std::move(onDoubleClick))
    {
        setFrameShape(QFrame::StyledPanel);
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && m_onDoubleClick) {
            m_onDoubleClick();
            event->accept();
            return;
        }
        QFrame::mouseDoubleClickEvent(event);
    }

private:
    std::function<void()> m_onDoubleClick;
};

class BoardEditDialog final : public QDialog
{
public:
    BoardEditDialog(const QString &dialogTitle,
                    const QString &currentWorkspace,
                    const KanbanBoard *existing,
                    QWidget *parent = nullptr)
        : QDialog(parent)
        , m_currentWorkspace(KanbanManager::normalizeWorkspacePath(currentWorkspace))
        , m_isEdit(existing != nullptr)
    {
        setWindowTitle(dialogTitle);
        resize(520, 280);

        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout();

        m_titleEdit = new QLineEdit(this);
        m_titleEdit->setPlaceholderText(tr("Board title"));
        if (existing) {
            m_titleEdit->setText(existing->title);
        }
        form->addRow(tr("Title:"), m_titleEdit);

        m_colorPicker = new ColorSwatchPicker(existing ? existing->color : QStringLiteral("3b82f6"), this);
        form->addRow(tr("Color:"), m_colorPicker);

        auto *wsRow = new QVBoxLayout();
        m_workspaceEdit = new QLineEdit(this);
        m_workspaceEdit->setPlaceholderText(tr("Leave empty for Global / Unassigned"));
        if (existing) {
            m_workspaceEdit->setText(existing->workspacePath);
        } else {
            m_workspaceEdit->setText(m_currentWorkspace);
        }
        wsRow->addWidget(m_workspaceEdit);

        auto *wsBtns = new QHBoxLayout();
        auto *browseBtn = new QPushButton(tr("Browse..."), this);
        auto *useCurrentBtn = new QPushButton(tr("Use Current Workspace"), this);
        auto *clearBtn = new QPushButton(tr("Global / Unassigned"), this);
        useCurrentBtn->setEnabled(!m_currentWorkspace.isEmpty());

        connect(browseBtn, &QPushButton::clicked, this, [this]() {
            const QString startDir = m_workspaceEdit->text().trimmed().isEmpty()
                                         ? m_currentWorkspace
                                         : m_workspaceEdit->text().trimmed();
            const QString dir = QFileDialog::getExistingDirectory(this, tr("Assign Workspace Folder"), startDir);
            if (!dir.isEmpty()) {
                m_workspaceEdit->setText(KanbanManager::normalizeWorkspacePath(dir));
            }
        });
        connect(useCurrentBtn, &QPushButton::clicked, this, [this]() {
            m_workspaceEdit->setText(m_currentWorkspace);
        });
        connect(clearBtn, &QPushButton::clicked, this, [this]() {
            m_workspaceEdit->clear();
        });

        wsBtns->addWidget(browseBtn);
        wsBtns->addWidget(useCurrentBtn);
        wsBtns->addWidget(clearBtn);
        wsBtns->addStretch();
        wsRow->addLayout(wsBtns);
        form->addRow(tr("Workspace:"), wsRow);

        if (m_isEdit) {
            m_archivedCheck = new QCheckBox(tr("Archived (hidden unless 'Show archived' is checked)"), this);
            m_archivedCheck->setChecked(existing->archived);
            form->addRow(tr("Status:"), m_archivedCheck);
        }

        layout->addLayout(form);
        layout->addStretch();

        auto *btnRow = new QHBoxLayout();
        if (m_isEdit) {
            auto *deleteBtn = new QPushButton(tr("Delete Board..."), this);
            connect(deleteBtn, &QPushButton::clicked, this, [this, existing]() {
                const auto answer = QMessageBox::warning(
                    this,
                    tr("Delete Board"),
                    tr("Permanently delete board \"%1\" and all its stacks and cards?").arg(existing->title),
                    QMessageBox::Yes | QMessageBox::No,
                    QMessageBox::No);
                if (answer == QMessageBox::Yes) {
                    m_deleteRequested = true;
                    accept();
                }
            });
            btnRow->addWidget(deleteBtn);
        }
        btnRow->addStretch();

        auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        connect(buttonBox, &QDialogButtonBox::accepted, this, [this]() {
            if (m_titleEdit->text().trimmed().isEmpty()) {
                QMessageBox::information(this, tr("Validation"), tr("Board title cannot be empty."));
                m_titleEdit->setFocus();
                return;
            }
            accept();
        });
        connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
        btnRow->addWidget(buttonBox);
        layout->addLayout(btnRow);
    }

    QString boardTitle() const { return m_titleEdit->text().trimmed(); }
    QString boardColor() const { return m_colorPicker->color(); }
    QString workspacePath() const { return KanbanManager::normalizeWorkspacePath(m_workspaceEdit->text()); }
    bool archived() const { return m_archivedCheck ? m_archivedCheck->isChecked() : false; }
    bool deleteRequested() const { return m_deleteRequested; }

private:
    QString m_currentWorkspace;
    bool m_isEdit = false;
    bool m_deleteRequested = false;
    QLineEdit *m_titleEdit = nullptr;
    ColorSwatchPicker *m_colorPicker = nullptr;
    QLineEdit *m_workspaceEdit = nullptr;
    QCheckBox *m_archivedCheck = nullptr;
};

class CardEditDialog final : public QDialog
{
public:
    CardEditDialog(const QString &dialogTitle,
                   const KanbanBoard &board,
                   const QString &initialStackId,
                   const KanbanCard *existing,
                   const ProjectPlanManager *plan = nullptr,
                   QWidget *parent = nullptr)
        : QDialog(parent)
        , m_isEdit(existing != nullptr)
        , m_plan(plan)
    {
        setWindowTitle(dialogTitle);
        resize(540, 560);

        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout();

        m_titleEdit = new QLineEdit(this);
        m_titleEdit->setPlaceholderText(tr("Card title"));
        if (existing) {
            m_titleEdit->setText(existing->title);
        }
        form->addRow(tr("Title:"), m_titleEdit);

        m_descEdit = new QPlainTextEdit(this);
        m_descEdit->setPlaceholderText(tr("Optional description / notes (plain text)"));
        m_descEdit->setMinimumHeight(110);
        if (existing) {
            m_descEdit->setPlainText(existing->description);
        }
        form->addRow(tr("Description:"), m_descEdit);

        m_stackCombo = new QComboBox(this);
        int selectedStackIdx = 0;
        for (const KanbanStack &stack : board.stacks) {
            if (stack.archived && stack.id != initialStackId) {
                continue;
            }
            const QString label = stack.archived ? tr("%1 (archived)").arg(stack.title) : stack.title;
            m_stackCombo->addItem(label, stack.id);
            if (stack.id == initialStackId) {
                selectedStackIdx = m_stackCombo->count() - 1;
            }
        }
        if (m_stackCombo->count() > 0) {
            m_stackCombo->setCurrentIndex(selectedStackIdx);
        }
        form->addRow(tr("Stack:"), m_stackCombo);

        auto *dueRow = new QHBoxLayout();
        m_dueEnableCheck = new QCheckBox(tr("Set due date"), this);
        m_dueDateEdit = new QDateEdit(QDate::currentDate(), this);
        m_dueDateEdit->setCalendarPopup(true);
        m_dueDateEdit->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
        auto *clearDueBtn = new QPushButton(tr("Clear"), this);

        bool hasDue = false;
        if (existing && !existing->dueDate.trimmed().isEmpty()) {
            const QDate parsed = QDate::fromString(existing->dueDate.trimmed(), Qt::ISODate);
            if (parsed.isValid()) {
                m_dueDateEdit->setDate(parsed);
                hasDue = true;
            }
        }
        m_dueEnableCheck->setChecked(hasDue);
        m_dueDateEdit->setEnabled(hasDue);
        clearDueBtn->setEnabled(hasDue);

        connect(m_dueEnableCheck, &QCheckBox::toggled, this, [this, clearDueBtn](bool on) {
            m_dueDateEdit->setEnabled(on);
            clearDueBtn->setEnabled(on);
        });
        connect(clearDueBtn, &QPushButton::clicked, this, [this]() {
            m_dueEnableCheck->setChecked(false);
        });

        dueRow->addWidget(m_dueEnableCheck);
        dueRow->addWidget(m_dueDateEdit);
        dueRow->addWidget(clearDueBtn);
        dueRow->addStretch();
        form->addRow(tr("Due Date:"), dueRow);

        m_doneCheck = new QCheckBox(tr("Completed (independent of stack)"), this);
        if (existing) {
            m_doneCheck->setChecked(existing->done);
        }
        form->addRow(tr("Done:"), m_doneCheck);

        // Optional offline project links
        if (m_plan && !m_plan->projects(true).isEmpty()) {
            m_projectCombo = new QComboBox(this);
            m_versionCombo = new QComboBox(this);
            m_milestoneCombo = new QComboBox(this);
            m_featureCombo = new QComboBox(this);

            m_projectCombo->addItem(tr("(Unlinked)"), QString());
            for (const OfflineProject &p : m_plan->projects(true)) {
                m_projectCombo->addItem(p.name, p.id);
            }
            const QString initProj = existing ? existing->projectId : QString();
            const QString initVer = existing ? existing->versionId : QString();
            const QString initMs = existing ? existing->milestoneId : QString();
            const QString initFeat = existing ? existing->featureId : QString();
            m_repoId = existing ? existing->repoId : QString();

            m_projectCombo->setCurrentIndex(qMax(0, m_projectCombo->findData(initProj)));
            populateProjectChildCombos(initProj, initVer, initMs, initFeat);

            connect(m_projectCombo, &QComboBox::currentIndexChanged, this, [this](int) {
                populateProjectChildCombos(m_projectCombo->currentData().toString(), QString(), QString(), QString());
            });

            form->addRow(tr("Project Link:"), m_projectCombo);
            form->addRow(tr("Version Link:"), m_versionCombo);
            form->addRow(tr("Milestone Link:"), m_milestoneCombo);
            form->addRow(tr("Feature Link:"), m_featureCombo);
        }

        layout->addLayout(form);

        if (!board.labels.isEmpty()) {
            auto *labelsTitle = new QLabel(tr("Labels:"), this);
            layout->addWidget(labelsTitle);

            auto *labelsHost = new QWidget(this);
            auto *labelsLayout = new QVBoxLayout(labelsHost);
            labelsLayout->setContentsMargins(6, 4, 6, 4);
            labelsLayout->setSpacing(4);

            for (const KanbanLabel &lbl : board.labels) {
                auto *cb = new QCheckBox(lbl.title, labelsHost);
                const QColor c = parseHexColor(lbl.color, QStringLiteral("31cc7c"));
                cb->setStyleSheet(QStringLiteral("QCheckBox { color: %1; font-weight: 600; }").arg(c.name()));
                if (existing && existing->labelIds.contains(lbl.id)) {
                    cb->setChecked(true);
                }
                m_labelChecks.append({lbl.id, cb});
                labelsLayout->addWidget(cb);
            }
            labelsLayout->addStretch();

            auto *lblScroll = new QScrollArea(this);
            lblScroll->setWidgetResizable(true);
            lblScroll->setWidget(labelsHost);
            lblScroll->setMaximumHeight(130);
            layout->addWidget(lblScroll);
        }

        layout->addStretch();

        auto *btnRow = new QHBoxLayout();
        if (m_isEdit) {
            auto *deleteBtn = new QPushButton(tr("Delete Card..."), this);
            connect(deleteBtn, &QPushButton::clicked, this, [this, existing]() {
                const auto answer = QMessageBox::warning(
                    this,
                    tr("Delete Card"),
                    tr("Permanently delete card \"%1\"?").arg(existing->title),
                    QMessageBox::Yes | QMessageBox::No,
                    QMessageBox::No);
                if (answer == QMessageBox::Yes) {
                    m_deleteRequested = true;
                    accept();
                }
            });
            btnRow->addWidget(deleteBtn);
        }
        btnRow->addStretch();

        auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        connect(buttonBox, &QDialogButtonBox::accepted, this, [this]() {
            if (m_titleEdit->text().trimmed().isEmpty()) {
                QMessageBox::information(this, tr("Validation"), tr("Card title cannot be empty."));
                m_titleEdit->setFocus();
                return;
            }
            accept();
        });
        connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
        btnRow->addWidget(buttonBox);
        layout->addLayout(btnRow);
    }

    QString cardTitle() const { return m_titleEdit->text().trimmed(); }
    QString description() const { return m_descEdit->toPlainText(); }
    QString stackId() const { return m_stackCombo->currentData().toString(); }
    QString dueDate() const
    {
        return m_dueEnableCheck->isChecked()
                   ? m_dueDateEdit->date().toString(Qt::ISODate)
                   : QString();
    }
    bool done() const { return m_doneCheck->isChecked(); }
    QString projectId() const { return m_projectCombo ? m_projectCombo->currentData().toString() : QString(); }
    QString versionId() const { return m_versionCombo ? m_versionCombo->currentData().toString() : QString(); }
    QString milestoneId() const { return m_milestoneCombo ? m_milestoneCombo->currentData().toString() : QString(); }
    QString featureId() const { return m_featureCombo ? m_featureCombo->currentData().toString() : QString(); }
    QString repoId() const { return projectId().isEmpty() ? QString() : m_repoId; }
    bool hasProjectSelectors() const { return m_projectCombo != nullptr; }
    QStringList labelIds() const
    {
        QStringList ids;
        for (const auto &pair : m_labelChecks) {
            if (pair.second->isChecked()) {
                ids.append(pair.first);
            }
        }
        return ids;
    }
    bool deleteRequested() const { return m_deleteRequested; }

private:
    void populateProjectChildCombos(const QString &projId,
                                    const QString &verId,
                                    const QString &msId,
                                    const QString &featId)
    {
        if (!m_versionCombo || !m_milestoneCombo || !m_featureCombo) {
            return;
        }
        m_versionCombo->clear();
        m_milestoneCombo->clear();
        m_featureCombo->clear();
        m_versionCombo->addItem(tr("(None)"), QString());
        m_milestoneCombo->addItem(tr("(None)"), QString());
        m_featureCombo->addItem(tr("(None)"), QString());

        const OfflineProject *p = m_plan ? m_plan->findProject(projId) : nullptr;
        const bool enabled = (p != nullptr);
        m_versionCombo->setEnabled(enabled);
        m_milestoneCombo->setEnabled(enabled);
        m_featureCombo->setEnabled(enabled);
        if (!p) {
            return;
        }
        for (const ProjectVersion &v : p->versions) {
            m_versionCombo->addItem(v.name, v.id);
        }
        for (const ProjectMilestone &m : p->milestones) {
            m_milestoneCombo->addItem(m.title, m.id);
        }
        for (const ProjectFeature &f : p->features) {
            m_featureCombo->addItem(f.title, f.id);
        }
        m_versionCombo->setCurrentIndex(qMax(0, m_versionCombo->findData(verId)));
        m_milestoneCombo->setCurrentIndex(qMax(0, m_milestoneCombo->findData(msId)));
        m_featureCombo->setCurrentIndex(qMax(0, m_featureCombo->findData(featId)));
    }

    bool m_isEdit = false;
    bool m_deleteRequested = false;
    const ProjectPlanManager *m_plan = nullptr;
    QString m_repoId;
    QLineEdit *m_titleEdit = nullptr;
    QPlainTextEdit *m_descEdit = nullptr;
    QComboBox *m_stackCombo = nullptr;
    QCheckBox *m_dueEnableCheck = nullptr;
    QDateEdit *m_dueDateEdit = nullptr;
    QCheckBox *m_doneCheck = nullptr;
    QComboBox *m_projectCombo = nullptr;
    QComboBox *m_versionCombo = nullptr;
    QComboBox *m_milestoneCombo = nullptr;
    QComboBox *m_featureCombo = nullptr;
    QList<QPair<QString, QCheckBox *>> m_labelChecks;
};

class LabelsDialog final : public QDialog
{
public:
    LabelsDialog(KanbanManager &manager,
                 const QString &boardId,
                 std::function<bool()> saveFn,
                 QWidget *parent = nullptr)
        : QDialog(parent)
        , m_manager(manager)
        , m_boardId(boardId)
        , m_saveFn(std::move(saveFn))
    {
        setWindowTitle(tr("Manage Board Labels"));
        resize(460, 380);

        auto *layout = new QVBoxLayout(this);

        m_list = new QListWidget(this);
        connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
            if (row < 0) {
                return;
            }
            const KanbanBoard *board = m_manager.findBoard(m_boardId);
            if (!board || row >= board->labels.size()) {
                return;
            }
            m_titleEdit->setText(board->labels.at(row).title);
            m_colorPicker->setColor(board->labels.at(row).color);
        });
        layout->addWidget(m_list, 1);

        auto *form = new QFormLayout();
        m_titleEdit = new QLineEdit(this);
        m_titleEdit->setPlaceholderText(tr("Label name"));
        form->addRow(tr("Title:"), m_titleEdit);
        m_colorPicker = new ColorSwatchPicker(QStringLiteral("31cc7c"), this);
        form->addRow(tr("Color:"), m_colorPicker);
        layout->addLayout(form);

        auto *btnRow = new QHBoxLayout();
        auto *addBtn = new QPushButton(tr("Add"), this);
        auto *updateBtn = new QPushButton(tr("Update Selected"), this);
        auto *deleteBtn = new QPushButton(tr("Delete..."), this);
        connect(addBtn, &QPushButton::clicked, this, [this]() {
            const QString title = m_titleEdit->text().trimmed();
            if (title.isEmpty()) {
                return;
            }
            m_manager.createLabel(m_boardId, title, m_colorPicker->color());
            m_changed = true;
            m_saveFn();
            m_titleEdit->clear();
            reload();
        });
        connect(updateBtn, &QPushButton::clicked, this, [this]() {
            const QListWidgetItem *item = m_list->currentItem();
            if (!item) {
                return;
            }
            const QString labelId = item->data(Qt::UserRole).toString();
            const QString title = m_titleEdit->text().trimmed();
            if (title.isEmpty()) {
                return;
            }
            if (m_manager.updateLabel(m_boardId, labelId, title, m_colorPicker->color())) {
                m_changed = true;
                m_saveFn();
                reload();
            }
        });
        connect(deleteBtn, &QPushButton::clicked, this, [this]() {
            const QListWidgetItem *item = m_list->currentItem();
            if (!item) {
                return;
            }
            const QString labelId = item->data(Qt::UserRole).toString();
            const QString labelTitle = item->text();
            const auto answer = QMessageBox::warning(
                this,
                tr("Delete Label"),
                tr("Delete label \"%1\" and remove it from all cards on this board?").arg(labelTitle),
                QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No);
            if (answer == QMessageBox::Yes) {
                if (m_manager.deleteLabel(m_boardId, labelId)) {
                    m_changed = true;
                    m_saveFn();
                    m_titleEdit->clear();
                    reload();
                }
            }
        });
        btnRow->addWidget(addBtn);
        btnRow->addWidget(updateBtn);
        btnRow->addWidget(deleteBtn);
        btnRow->addStretch();
        layout->addLayout(btnRow);

        auto *closeBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
        connect(closeBox, &QDialogButtonBox::rejected, this, &QDialog::accept);
        layout->addWidget(closeBox);

        reload();
    }

    bool hasChanges() const { return m_changed; }

private:
    void reload()
    {
        m_list->clear();
        const KanbanBoard *board = m_manager.findBoard(m_boardId);
        if (!board) {
            return;
        }
        for (const KanbanLabel &lbl : board->labels) {
            auto *item = new QListWidgetItem(lbl.title, m_list);
            item->setData(Qt::UserRole, lbl.id);
            const QColor c = parseHexColor(lbl.color, QStringLiteral("31cc7c"));
            item->setForeground(c);
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
        }
    }

    KanbanManager &m_manager;
    QString m_boardId;
    std::function<bool()> m_saveFn;
    bool m_changed = false;
    QListWidget *m_list = nullptr;
    QLineEdit *m_titleEdit = nullptr;
    ColorSwatchPicker *m_colorPicker = nullptr;
};

} // namespace

KanbanDialog::KanbanDialog(const QString &workspaceRoot,
                           AppSettings *settings,
                           QWidget *parent,
                           const QString &initialBoardId)
    : QDialog(parent)
    , m_workspaceRoot(KanbanManager::normalizeWorkspacePath(workspaceRoot))
    , m_settings(settings)
    , m_manager(KanbanManager::defaultStoragePath(m_workspaceRoot))
    , m_plan(ProjectPlanManager::storagePathFromKanbanPath(m_manager.storagePath()))
    , m_initialBoardId(initialBoardId.trimmed())
{
    setWindowTitle(tr("kore - Kanban Boards"));
    resize(1160, 720);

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
        rebuildColumns();
    });
#endif

    auto *reloadShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_R), this);
    connect(reloadShortcut, &QShortcut::activated, this, &KanbanDialog::reloadFromDisk);

    installEventFilter(this);

    applyTheme();
    reloadFromDisk();
}

void KanbanDialog::closeEvent(QCloseEvent *event)
{
    if (m_settings) {
        m_settings->setWindowGeometry(QString::fromLatin1(kGeometryKey), saveGeometry());
    }
    QDialog::closeEvent(event);
}

void KanbanDialog::changeEvent(QEvent *event)
{
    QDialog::changeEvent(event);
    if (event->type() == QEvent::PaletteChange
        || event->type() == QEvent::ApplicationPaletteChange
        || event->type() == QEvent::StyleChange) {
        applyTheme();
        rebuildColumns();
    }
}

bool KanbanDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        const Qt::KeyboardModifiers mods = keyEvent->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
        if (mods == Qt::NoModifier && keyEvent->key() == Qt::Key_N && !isTextInputFocused()) {
            onAddCard();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void KanbanDialog::buildUi()
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(10, 10, 10, 10);
    rootLayout->setSpacing(8);

    // Top control bar
    auto *topBar = new QHBoxLayout();
    topBar->setSpacing(6);

    m_scopeCombo = new QComboBox(this);
    m_scopeCombo->addItem(tr("Current Workspace"), ScopeCurrentWorkspace);
    m_scopeCombo->addItem(tr("Current + Global"), ScopeCurrentAndGlobal);
    m_scopeCombo->addItem(tr("All Boards"), ScopeAllBoards);
    m_scopeCombo->setCurrentIndex(ScopeCurrentAndGlobal);
    connect(m_scopeCombo, &QComboBox::currentIndexChanged, this, &KanbanDialog::onScopeChanged);

    m_boardCombo = new QComboBox(this);
    m_boardCombo->setMinimumWidth(220);
    connect(m_boardCombo, &QComboBox::currentIndexChanged, this, &KanbanDialog::onBoardSelected);

    m_showArchivedCheck = new QCheckBox(tr("Show archived"), this);
    connect(m_showArchivedCheck, &QCheckBox::toggled, this, &KanbanDialog::onShowArchivedToggled);

    m_newBoardBtn = new QPushButton(tr("New Board"), this);
    m_editBoardBtn = new QPushButton(tr("Edit Board"), this);
    m_labelsBtn = new QPushButton(tr("Labels..."), this);
    m_addStackBtn = new QPushButton(tr("Add Stack"), this);

    connect(m_newBoardBtn, &QPushButton::clicked, this, &KanbanDialog::onNewBoard);
    connect(m_editBoardBtn, &QPushButton::clicked, this, &KanbanDialog::onEditBoard);
    connect(m_labelsBtn, &QPushButton::clicked, this, &KanbanDialog::onManageLabels);
    connect(m_addStackBtn, &QPushButton::clicked, this, &KanbanDialog::onAddStack);

    topBar->addWidget(new QLabel(tr("Scope:"), this));
    topBar->addWidget(m_scopeCombo);
    topBar->addWidget(new QLabel(tr("Board:"), this));
    topBar->addWidget(m_boardCombo, 1);
    topBar->addWidget(m_showArchivedCheck);
    topBar->addWidget(m_newBoardBtn);
    topBar->addWidget(m_editBoardBtn);
    topBar->addWidget(m_labelsBtn);
    topBar->addWidget(m_addStackBtn);
    rootLayout->addLayout(topBar);

    // Workspace & .mission-kickoff.sh hint strip
    m_hintLabel = new QLabel(this);
    m_hintLabel->setTextFormat(Qt::PlainText);
    m_hintLabel->setWordWrap(true);
    rootLayout->addWidget(m_hintLabel);

    // Horizontal scroll area for stack columns
    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scrollArea->setFrameShape(QFrame::NoFrame);

    m_columnsHost = new QWidget(m_scrollArea);
    m_columnsLayout = new QHBoxLayout(m_columnsHost);
    m_columnsLayout->setContentsMargins(2, 2, 2, 6);
    m_columnsLayout->setSpacing(12);
    m_columnsLayout->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_scrollArea->setWidget(m_columnsHost);
    rootLayout->addWidget(m_scrollArea, 1);

    // Bottom shortcut hint
    auto *footer = new QLabel(
        tr("Shortcuts: N = Add card to default stack  •  Ctrl+R = Reload from disk  •  Double-click card to edit  •  Esc = Close"),
        this);
    footer->setStyleSheet(QStringLiteral("QLabel { font-size: 11px; color: palette(placeholder-text); }"));
    rootLayout->addWidget(footer);
}

bool KanbanDialog::isDarkMode() const
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme != Qt::ColorScheme::Unknown) {
        return scheme == Qt::ColorScheme::Dark;
    }
#endif
    return palette().color(QPalette::Window).lightness() < 128;
}

void KanbanDialog::applyTheme()
{
    const bool dark = isDarkMode();
    const QString hintBg = dark ? QStringLiteral("#1f2937") : QStringLiteral("#f1f5f9");
    const QString hintFg = dark ? QStringLiteral("#cbd5e1") : QStringLiteral("#334155");
    const QString hintBorder = dark ? QStringLiteral("#334155") : QStringLiteral("#cbd5e1");
    m_hintLabel->setStyleSheet(QStringLiteral(
                                   "QLabel { background: %1; color: %2; border: 1px solid %3; "
                                   "border-radius: 6px; padding: 6px 10px; font-size: 12px; }")
                                   .arg(hintBg, hintFg, hintBorder));
}

bool KanbanDialog::saveManager()
{
    QString err;
    if (!m_manager.save(&err)) {
        QMessageBox::warning(this,
                             tr("Save Failed"),
                             tr("Failed to save Kanban boards to:\n%1\n\n%2")
                                 .arg(m_manager.storagePath(), err));
        return false;
    }
    return true;
}

QString KanbanDialog::currentBoardId() const
{
    if (!m_boardCombo || m_boardCombo->currentIndex() < 0) {
        return QString();
    }
    return m_boardCombo->currentData().toString();
}

void KanbanDialog::reloadFromDisk()
{
    QString err;
    if (!m_manager.load(&err)) {
        QMessageBox::warning(this,
                             tr("Load Failed"),
                             tr("Failed to load Kanban boards from:\n%1\n\n%2\n\nThe existing file was not modified.")
                                 .arg(m_manager.storagePath(), err));
    }
    // Best-effort read-only load of sibling projects.json for link badges and selectors
    m_plan.load();

    QString preferred = m_activeBoardId;
    if (preferred.isEmpty() && !m_initialBoardId.isEmpty()) {
        if (const KanbanBoard *match = m_manager.findBoard(m_initialBoardId)) {
            preferred = match->id;
        }
        m_initialBoardId.clear();
    }
    if (preferred.isEmpty()) {
        const QString hint = KanbanManager::detectWorkspaceBoardHint(m_workspaceRoot);
        if (!hint.isEmpty()) {
            if (const KanbanBoard *match = m_manager.findBoard(hint)) {
                preferred = match->id;
            }
        }
    }

    populateBoardCombo(preferred);
    updateHintBar();
    updateToolbarState();
    rebuildColumns();
}

void KanbanDialog::populateBoardCombo(const QString &preferredBoardId)
{
    m_populatingCombos = true;
    m_boardCombo->clear();

    const bool includeArchived = m_showArchivedCheck->isChecked();
    const int scope = m_scopeCombo->currentData().toInt();

    QList<KanbanBoard> boards;
    if (scope == ScopeCurrentWorkspace) {
        boards = m_manager.boardsForWorkspace(m_workspaceRoot, includeArchived, false);
    } else if (scope == ScopeCurrentAndGlobal) {
        boards = m_manager.boardsForWorkspace(m_workspaceRoot, includeArchived, true);
    } else {
        boards = m_manager.boards(includeArchived);
    }

    int targetIndex = 0;
    for (int i = 0; i < boards.size(); ++i) {
        const KanbanBoard &b = boards.at(i);
        QString label = b.title;
        if (b.workspacePath.isEmpty()) {
            label += tr("  [Global]");
        }
        if (b.archived) {
            label += tr("  [Archived]");
        }
        m_boardCombo->addItem(label, b.id);
        if (!preferredBoardId.isEmpty() && b.id == preferredBoardId) {
            targetIndex = i;
        }
    }

    if (m_boardCombo->count() > 0) {
        m_boardCombo->setCurrentIndex(targetIndex);
        m_activeBoardId = m_boardCombo->currentData().toString();
    } else {
        m_activeBoardId.clear();
    }

    m_populatingCombos = false;
}

void KanbanDialog::updateHintBar()
{
    QStringList parts;
    parts << tr("Workspace: %1").arg(m_workspaceRoot.isEmpty() ? tr("(none)") : m_workspaceRoot);
    parts << tr("Store: %1").arg(m_manager.storagePath());

    const QString hint = KanbanManager::detectWorkspaceBoardHint(m_workspaceRoot);
    if (!hint.isEmpty()) {
        parts << tr("Mission hint (.mission-kickoff.sh): %1").arg(hint);
    }

    if (const KanbanBoard *board = m_manager.findBoard(m_activeBoardId)) {
        const QString wsText = board->workspacePath.isEmpty()
                                   ? tr("Global / Unassigned")
                                   : board->workspacePath;
        parts << tr("Board scope: %1").arg(wsText);
    }

    m_hintLabel->setText(parts.join(QStringLiteral("   |   ")));
}

void KanbanDialog::updateToolbarState()
{
    const bool hasBoard = (m_manager.findBoard(m_activeBoardId) != nullptr);
    m_editBoardBtn->setEnabled(hasBoard);
    m_labelsBtn->setEnabled(hasBoard);
    m_addStackBtn->setEnabled(hasBoard);
}

void KanbanDialog::onScopeChanged()
{
    populateBoardCombo(m_activeBoardId);
    updateHintBar();
    updateToolbarState();
    rebuildColumns();
}

void KanbanDialog::onBoardSelected(int)
{
    if (m_populatingCombos) {
        return;
    }
    m_activeBoardId = currentBoardId();
    updateHintBar();
    updateToolbarState();
    rebuildColumns();
}

void KanbanDialog::onShowArchivedToggled(bool)
{
    populateBoardCombo(m_activeBoardId);
    updateHintBar();
    updateToolbarState();
    rebuildColumns();
}

void KanbanDialog::onNewBoard()
{
    BoardEditDialog dlg(tr("New Kanban Board"), m_workspaceRoot, nullptr, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    const QString newId = m_manager.createBoard(dlg.boardTitle(), dlg.boardColor(), dlg.workspacePath(), true);
    if (newId.isEmpty()) {
        return;
    }
    if (!saveManager()) {
        return;
    }

    m_activeBoardId = newId;
    populateBoardCombo(newId);
    updateHintBar();
    updateToolbarState();
    rebuildColumns();
}

void KanbanDialog::onEditBoard()
{
    const KanbanBoard *board = m_manager.findBoard(m_activeBoardId);
    if (!board) {
        return;
    }
    const KanbanBoard copy = *board;

    BoardEditDialog dlg(tr("Edit Board"), m_workspaceRoot, &copy, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    if (dlg.deleteRequested()) {
        m_manager.deleteBoard(copy.id);
        m_activeBoardId.clear();
    } else {
        m_manager.updateBoard(copy.id, dlg.boardTitle(), dlg.boardColor(), dlg.workspacePath());
        m_manager.setBoardArchived(copy.id, dlg.archived());
        m_activeBoardId = copy.id;
    }

    saveManager();
    populateBoardCombo(m_activeBoardId);
    updateHintBar();
    updateToolbarState();
    rebuildColumns();
}

void KanbanDialog::onManageLabels()
{
    if (!m_manager.findBoard(m_activeBoardId)) {
        return;
    }
    LabelsDialog dlg(m_manager, m_activeBoardId, [this]() { return saveManager(); }, this);
    dlg.exec();
    if (dlg.hasChanges()) {
        rebuildColumns();
    }
}

void KanbanDialog::onAddStack()
{
    if (!m_manager.findBoard(m_activeBoardId)) {
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Add Stack"));
    auto *layout = new QVBoxLayout(&dlg);
    auto *titleEdit = new QLineEdit(&dlg);
    titleEdit->setPlaceholderText(tr("Stack title (e.g. Backlog, Doing, Review, Done)"));
    layout->addWidget(new QLabel(tr("Stack Title:"), &dlg));
    layout->addWidget(titleEdit);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&dlg, titleEdit]() {
        if (!titleEdit->text().trimmed().isEmpty()) {
            dlg.accept();
        }
    });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_manager.createStack(m_activeBoardId, titleEdit->text().trimmed());
    saveManager();
    rebuildColumns();
}

void KanbanDialog::onEditStack(const QString &stackId)
{
    const KanbanStack *stack = m_manager.findStack(m_activeBoardId, stackId);
    if (!stack) {
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Edit Stack"));
    auto *layout = new QVBoxLayout(&dlg);
    auto *titleEdit = new QLineEdit(stack->title, &dlg);
    layout->addWidget(new QLabel(tr("Stack Title:"), &dlg));
    layout->addWidget(titleEdit);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&dlg, titleEdit]() {
        if (!titleEdit->text().trimmed().isEmpty()) {
            dlg.accept();
        }
    });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    m_manager.updateStack(m_activeBoardId, stackId, titleEdit->text().trimmed());
    saveManager();
    rebuildColumns();
}

void KanbanDialog::onArchiveStack(const QString &stackId, bool archive)
{
    if (m_manager.setStackArchived(m_activeBoardId, stackId, archive)) {
        saveManager();
        rebuildColumns();
    }
}

void KanbanDialog::onAddCard(const QString &stackId)
{
    const KanbanBoard *board = m_manager.findBoard(m_activeBoardId);
    if (!board) {
        return;
    }
    const QString targetStackId = stackId.isEmpty()
                                      ? m_manager.defaultTargetStackId(m_activeBoardId)
                                      : stackId;
    if (targetStackId.isEmpty()) {
        QMessageBox::information(this, tr("No Stack"), tr("Add a stack first before creating a card."));
        return;
    }

    CardEditDialog dlg(tr("New Card"), *board, targetStackId, nullptr, &m_plan, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    const QString newCardId = m_manager.createCard(m_activeBoardId,
                                                   dlg.stackId(),
                                                   dlg.cardTitle(),
                                                   dlg.description(),
                                                   dlg.dueDate(),
                                                   dlg.labelIds());
    if (!newCardId.isEmpty() && dlg.hasProjectSelectors() && !dlg.projectId().isEmpty()) {
        m_manager.setCardLinks(m_activeBoardId,
                               newCardId,
                               dlg.projectId(),
                               dlg.versionId(),
                               dlg.milestoneId(),
                               dlg.featureId(),
                               dlg.repoId());
    }
    if (!newCardId.isEmpty() && dlg.done()) {
        m_manager.setCardDone(m_activeBoardId, newCardId, true);
    }
    saveManager();
    rebuildColumns();
}

void KanbanDialog::onEditCard(const QString &cardId)
{
    const KanbanBoard *board = m_manager.findBoard(m_activeBoardId);
    const KanbanCard *card = m_manager.findCard(m_activeBoardId, cardId);
    if (!board || !card) {
        return;
    }
    const QString currentStackId = m_manager.findStackIdForCard(m_activeBoardId, cardId);
    const KanbanCard cardCopy = *card;

    CardEditDialog dlg(tr("Edit Card"), *board, currentStackId, &cardCopy, &m_plan, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    if (dlg.deleteRequested()) {
        m_manager.deleteCard(m_activeBoardId, cardCopy.id);
    } else {
        m_manager.updateCard(m_activeBoardId,
                             cardCopy.id,
                             dlg.cardTitle(),
                             dlg.description(),
                             dlg.dueDate(),
                             dlg.labelIds());
        if (dlg.hasProjectSelectors()) {
            m_manager.setCardLinks(m_activeBoardId,
                                   cardCopy.id,
                                   dlg.projectId(),
                                   dlg.versionId(),
                                   dlg.milestoneId(),
                                   dlg.featureId(),
                                   dlg.repoId());
        }
        m_manager.setCardDone(m_activeBoardId, cardCopy.id, dlg.done());
        const QString desiredStackId = dlg.stackId();
        if (!desiredStackId.isEmpty() && desiredStackId != currentStackId) {
            m_manager.moveCard(m_activeBoardId, cardCopy.id, desiredStackId);
        }
    }

    saveManager();
    rebuildColumns();
}

void KanbanDialog::onToggleCardDone(const QString &cardId, bool done)
{
    if (m_manager.setCardDone(m_activeBoardId, cardId, done)) {
        saveManager();
        rebuildColumns();
    }
}

void KanbanDialog::onMoveCardRelative(const QString &cardId, int direction)
{
    const KanbanBoard *board = m_manager.findBoard(m_activeBoardId);
    if (!board) {
        return;
    }
    const bool includeArchived = m_showArchivedCheck->isChecked();
    QStringList visibleStackIds;
    for (const KanbanStack &s : board->stacks) {
        if (!s.archived || includeArchived) {
            visibleStackIds.append(s.id);
        }
    }

    const QString currentStackId = m_manager.findStackIdForCard(m_activeBoardId, cardId);
    const int idx = visibleStackIds.indexOf(currentStackId);
    if (idx < 0) {
        return;
    }
    const int targetIdx = idx + direction;
    if (targetIdx < 0 || targetIdx >= visibleStackIds.size()) {
        return;
    }

    if (m_manager.moveCard(m_activeBoardId, cardId, visibleStackIds.at(targetIdx))) {
        saveManager();
        rebuildColumns();
    }
}

void KanbanDialog::rebuildColumns()
{
    while (QLayoutItem *child = m_columnsLayout->takeAt(0)) {
        if (QWidget *w = child->widget()) {
            delete w;
        }
        delete child;
    }

    const KanbanBoard *board = m_manager.findBoard(m_activeBoardId);
    if (!board) {
        auto *empty = new QLabel(
            tr("No Kanban board selected.\nClick \"New Board\" to create one for this workspace or globally."),
            m_columnsHost);
        empty->setAlignment(Qt::AlignCenter);
        empty->setStyleSheet(QStringLiteral("QLabel { padding: 48px; color: palette(placeholder-text); font-size: 14px; }"));
        m_columnsLayout->addWidget(empty, 1);
        return;
    }

    const bool dark = isDarkMode();
    const bool includeArchived = m_showArchivedCheck->isChecked();
    const QColor boardAccent = parseHexColor(board->color, QStringLiteral("3b82f6"));

    const QString colBg = dark ? QStringLiteral("#1e2430") : QStringLiteral("#f1f5f9");
    const QString colBorder = dark ? QStringLiteral("#334155") : QStringLiteral("#cbd5e1");
    const QString cardBg = dark ? QStringLiteral("#273041") : QStringLiteral("#ffffff");
    const QString cardDoneBg = dark ? QStringLiteral("#1b212c") : QStringLiteral("#f8fafc");
    const QString cardBorder = dark ? QStringLiteral("#3b475e") : QStringLiteral("#d8e0ea");
    const QString titleFg = dark ? QStringLiteral("#f1f5f9") : QStringLiteral("#0f172a");
    const QString mutedFg = dark ? QStringLiteral("#94a3b8") : QStringLiteral("#64748b");
    const QString overdueBg = dark ? QStringLiteral("#7f1d1d") : QStringLiteral("#fee2e2");
    const QString overdueFg = dark ? QStringLiteral("#fecaca") : QStringLiteral("#991b1b");
    const QString dueBg = dark ? QStringLiteral("#334155") : QStringLiteral("#e2e8f0");
    const QString dueFg = dark ? QStringLiteral("#e2e8f0") : QStringLiteral("#334155");

    QList<const KanbanStack *> visibleStacks;
    for (const KanbanStack &stack : board->stacks) {
        if (!stack.archived || includeArchived) {
            visibleStacks.append(&stack);
        }
    }

    if (visibleStacks.isEmpty()) {
        auto *empty = new QLabel(
            tr("This board has no visible stacks.\nClick \"Add Stack\" to create a column."),
            m_columnsHost);
        empty->setAlignment(Qt::AlignCenter);
        empty->setStyleSheet(QStringLiteral("QLabel { padding: 48px; color: palette(placeholder-text); }"));
        m_columnsLayout->addWidget(empty, 1);
        return;
    }

    QHash<QString, KanbanLabel> labelsById;
    for (const KanbanLabel &lbl : board->labels) {
        labelsById.insert(lbl.id, lbl);
    }

    const QDate today = QDate::currentDate();

    for (int colIdx = 0; colIdx < visibleStacks.size(); ++colIdx) {
        const KanbanStack *stack = visibleStacks.at(colIdx);

        auto *colFrame = new QFrame(m_columnsHost);
        colFrame->setFixedWidth(300);
        colFrame->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        colFrame->setStyleSheet(QStringLiteral(
                                    "QFrame#stackColumn { background: %1; border: 1px solid %2; "
                                    "border-top: 3px solid %3; border-radius: 8px; }")
                                    .arg(colBg, colBorder, boardAccent.name()));
        colFrame->setObjectName(QStringLiteral("stackColumn"));

        auto *colLayout = new QVBoxLayout(colFrame);
        colLayout->setContentsMargins(8, 8, 8, 8);
        colLayout->setSpacing(6);

        // Column header
        auto *headerRow = new QHBoxLayout();
        headerRow->setSpacing(4);

        auto *stackTitle = new QLabel(stack->title + (stack->archived ? tr(" [archived]") : QString()), colFrame);
        stackTitle->setTextFormat(Qt::PlainText);
        QFont stFont = stackTitle->font();
        stFont.setBold(true);
        stackTitle->setFont(stFont);
        stackTitle->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(titleFg));

        auto *countLabel = new QLabel(QString::number(stack->cards.size()), colFrame);
        countLabel->setStyleSheet(QStringLiteral(
                                      "QLabel { color: %1; background: %2; border-radius: 9px; "
                                      "padding: 1px 7px; font-size: 11px; }")
                                      .arg(mutedFg, cardBg));

        auto *addCardBtn = new QToolButton(colFrame);
        addCardBtn->setText(tr("+ Card"));
        addCardBtn->setAutoRaise(true);
        addCardBtn->setCursor(Qt::PointingHandCursor);
        connect(addCardBtn, &QToolButton::clicked, this, [this, sid = stack->id]() {
            onAddCard(sid);
        });

        auto *menuBtn = new QToolButton(colFrame);
        menuBtn->setText(QStringLiteral("⋯"));
        menuBtn->setAutoRaise(true);
        menuBtn->setCursor(Qt::PointingHandCursor);
        connect(menuBtn, &QToolButton::clicked, this, [this, menuBtn, sid = stack->id, isArchived = stack->archived]() {
            QMenu menu(this);
            menu.addAction(tr("Edit Stack..."), this, [this, sid]() {
                onEditStack(sid);
            });
            menu.addAction(isArchived ? tr("Restore Stack") : tr("Archive Stack"), this, [this, sid, isArchived]() {
                onArchiveStack(sid, !isArchived);
            });
            menu.exec(menuBtn->mapToGlobal(QPoint(0, menuBtn->height())));
        });

        headerRow->addWidget(stackTitle, 1);
        headerRow->addWidget(countLabel);
        headerRow->addWidget(addCardBtn);
        headerRow->addWidget(menuBtn);
        colLayout->addLayout(headerRow);

        // Scrollable card list inside column
        auto *cardsScroll = new QScrollArea(colFrame);
        cardsScroll->setWidgetResizable(true);
        cardsScroll->setFrameShape(QFrame::NoFrame);
        cardsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        cardsScroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; }"));

        auto *cardsHost = new QWidget(cardsScroll);
        cardsHost->setStyleSheet(QStringLiteral("QWidget { background: transparent; }"));
        auto *cardsLayout = new QVBoxLayout(cardsHost);
        cardsLayout->setContentsMargins(0, 0, 2, 0);
        cardsLayout->setSpacing(6);

        for (const KanbanCard &card : stack->cards) {
            auto *cardWidget = new CardFrame([this, cid = card.id]() {
                onEditCard(cid);
            }, cardsHost);
            cardWidget->setObjectName(QStringLiteral("kanbanCard"));
            cardWidget->setStyleSheet(QStringLiteral(
                                          "QFrame#kanbanCard { background: %1; border: 1px solid %2; "
                                          "border-radius: 6px; }")
                                          .arg(card.done ? cardDoneBg : cardBg, cardBorder));

            auto *cLayout = new QVBoxLayout(cardWidget);
            cLayout->setContentsMargins(8, 7, 8, 7);
            cLayout->setSpacing(4);

            // Title (plain text, strikethrough when done)
            auto *titleLbl = new QLabel(card.title, cardWidget);
            titleLbl->setTextFormat(Qt::PlainText);
            titleLbl->setWordWrap(true);
            QFont tFont = titleLbl->font();
            tFont.setBold(!card.done);
            tFont.setStrikeOut(card.done);
            titleLbl->setFont(tFont);
            titleLbl->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(card.done ? mutedFg : titleFg));
            cLayout->addWidget(titleLbl);

            // Labels row
            if (!card.labelIds.isEmpty()) {
                auto *lblRow = new QHBoxLayout();
                lblRow->setSpacing(4);
                lblRow->setContentsMargins(0, 0, 0, 0);
                for (const QString &lid : card.labelIds) {
                    if (!labelsById.contains(lid)) {
                        continue;
                    }
                    const KanbanLabel &lbl = labelsById.value(lid);
                    const QColor bg = parseHexColor(lbl.color, QStringLiteral("31cc7c"));
                    const QColor fg = contrastTextColor(bg);
                    auto *pill = new QLabel(lbl.title, cardWidget);
                    pill->setTextFormat(Qt::PlainText);
                    pill->setStyleSheet(QStringLiteral(
                                            "QLabel { background: %1; color: %2; border-radius: 4px; "
                                            "padding: 1px 6px; font-size: 10px; font-weight: 600; }")
                                            .arg(bg.name(), fg.name()));
                    lblRow->addWidget(pill);
                }
                lblRow->addStretch();
                cLayout->addLayout(lblRow);
            }

            // Project / version / milestone / feature link badge
            if (!card.projectId.isEmpty()) {
                QStringList linkParts;
                if (const OfflineProject *proj = m_plan.findProject(card.projectId)) {
                    linkParts << proj->name;
                    if (!card.versionId.isEmpty()) {
                        if (const ProjectVersion *ver = m_plan.findVersion(proj->id, card.versionId)) {
                            linkParts << ver->name;
                        }
                    }
                    if (!card.milestoneId.isEmpty()) {
                        if (const ProjectMilestone *ms = m_plan.findMilestone(proj->id, card.milestoneId)) {
                            linkParts << ms->title;
                        }
                    }
                    if (!card.featureId.isEmpty()) {
                        if (const ProjectFeature *feat = m_plan.findFeature(proj->id, card.featureId)) {
                            linkParts << feat->title;
                        }
                    }
                } else {
                    linkParts << tr("Project");
                }
                auto *linkPill = new QLabel(linkParts.join(QStringLiteral(" · ")), cardWidget);
                linkPill->setTextFormat(Qt::PlainText);
                linkPill->setWordWrap(true);
                const QString linkBg = dark ? QStringLiteral("#1e3a5f") : QStringLiteral("#dbeafe");
                const QString linkFg = dark ? QStringLiteral("#bfdbfe") : QStringLiteral("#1e40af");
                linkPill->setStyleSheet(QStringLiteral(
                                            "QLabel { background: %1; color: %2; border-radius: 4px; "
                                            "padding: 1px 6px; font-size: 10px; }")
                                            .arg(linkBg, linkFg));
                cLayout->addWidget(linkPill);
            }

            // Due date pill
            if (!card.dueDate.trimmed().isEmpty()) {
                const QDate due = QDate::fromString(card.dueDate.trimmed(), Qt::ISODate);
                const bool overdue = (!card.done && due.isValid() && due < today);
                auto *dueRow = new QHBoxLayout();
                dueRow->setContentsMargins(0, 0, 0, 0);
                auto *duePill = new QLabel(
                    overdue ? tr("Due %1 (overdue)").arg(card.dueDate) : tr("Due %1").arg(card.dueDate),
                    cardWidget);
                duePill->setTextFormat(Qt::PlainText);
                duePill->setStyleSheet(QStringLiteral(
                                           "QLabel { background: %1; color: %2; border-radius: 4px; "
                                           "padding: 1px 6px; font-size: 10px; }")
                                           .arg(overdue ? overdueBg : dueBg,
                                                overdue ? overdueFg : dueFg));
                dueRow->addWidget(duePill);
                dueRow->addStretch();
                cLayout->addLayout(dueRow);
            }

            // Controls row: Done checkbox, Edit button, quick move left/right
            auto *ctrlRow = new QHBoxLayout();
            ctrlRow->setContentsMargins(0, 2, 0, 0);
            ctrlRow->setSpacing(4);

            auto *doneCheck = new QCheckBox(tr("Done"), cardWidget);
            doneCheck->setChecked(card.done);
            doneCheck->setStyleSheet(QStringLiteral("QCheckBox { font-size: 11px; color: %1; }").arg(mutedFg));
            connect(doneCheck, &QCheckBox::toggled, this, [this, cid = card.id](bool checked) {
                onToggleCardDone(cid, checked);
            });

            auto *editBtn = new QToolButton(cardWidget);
            editBtn->setText(tr("Edit"));
            editBtn->setAutoRaise(true);
            editBtn->setCursor(Qt::PointingHandCursor);
            editBtn->setStyleSheet(QStringLiteral("QToolButton { font-size: 11px; }"));
            connect(editBtn, &QToolButton::clicked, this, [this, cid = card.id]() {
                onEditCard(cid);
            });

            auto *leftBtn = new QToolButton(cardWidget);
            leftBtn->setText(QStringLiteral("◀"));
            leftBtn->setAutoRaise(true);
            leftBtn->setEnabled(colIdx > 0);
            leftBtn->setToolTip(tr("Move card to previous stack"));
            connect(leftBtn, &QToolButton::clicked, this, [this, cid = card.id]() {
                onMoveCardRelative(cid, -1);
            });

            auto *rightBtn = new QToolButton(cardWidget);
            rightBtn->setText(QStringLiteral("▶"));
            rightBtn->setAutoRaise(true);
            rightBtn->setEnabled(colIdx + 1 < visibleStacks.size());
            rightBtn->setToolTip(tr("Move card to next stack"));
            connect(rightBtn, &QToolButton::clicked, this, [this, cid = card.id]() {
                onMoveCardRelative(cid, 1);
            });

            ctrlRow->addWidget(doneCheck);
            ctrlRow->addStretch();
            ctrlRow->addWidget(editBtn);
            ctrlRow->addWidget(leftBtn);
            ctrlRow->addWidget(rightBtn);
            cLayout->addLayout(ctrlRow);

            cardsLayout->addWidget(cardWidget);
        }

        cardsLayout->addStretch();
        cardsScroll->setWidget(cardsHost);
        colLayout->addWidget(cardsScroll, 1);

        m_columnsLayout->addWidget(colFrame);
    }

    m_columnsLayout->addStretch();
}
