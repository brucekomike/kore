#pragma once

#include "KanbanManager.h"
#include "ProjectPlanManager.h"

#include <QDialog>
#include <QString>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QCloseEvent;
class QComboBox;
class QEvent;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QWidget;
QT_END_NAMESPACE

class AppSettings;

// Resizable modal dialog for managing local workspace-scoped Kanban boards
// backed by KanbanManager (atomic JSON storage).
class KanbanDialog : public QDialog
{
    Q_OBJECT

public:
    explicit KanbanDialog(const QString &workspaceRoot,
                          AppSettings *settings = nullptr,
                          QWidget *parent = nullptr,
                          const QString &initialBoardId = QString());
    ~KanbanDialog() override = default;

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void reloadFromDisk();
    void onScopeChanged();
    void onBoardSelected(int index);
    void onShowArchivedToggled(bool checked);
    void onNewBoard();
    void onEditBoard();
    void onManageLabels();
    void onAddStack();
    void onAddCard(const QString &stackId = QString());
    void onEditStack(const QString &stackId);
    void onArchiveStack(const QString &stackId, bool archive);
    void onEditCard(const QString &cardId);
    void onToggleCardDone(const QString &cardId, bool done);
    void onMoveCardRelative(const QString &cardId, int direction);

private:
    enum ScopeFilter {
        ScopeCurrentWorkspace = 0,
        ScopeCurrentAndGlobal = 1,
        ScopeAllBoards = 2
    };

    void buildUi();
    void populateBoardCombo(const QString &preferredBoardId = QString());
    void rebuildColumns();
    void updateHintBar();
    void updateToolbarState();
    void applyTheme();
    bool isDarkMode() const;
    bool saveManager();
    QString currentBoardId() const;

    QString m_workspaceRoot;
    AppSettings *m_settings = nullptr;
    KanbanManager m_manager;
    ProjectPlanManager m_plan;
    QString m_activeBoardId;
    QString m_initialBoardId;
    bool m_populatingCombos = false;

    QComboBox *m_scopeCombo = nullptr;
    QComboBox *m_boardCombo = nullptr;
    QCheckBox *m_showArchivedCheck = nullptr;
    QPushButton *m_newBoardBtn = nullptr;
    QPushButton *m_editBoardBtn = nullptr;
    QPushButton *m_labelsBtn = nullptr;
    QPushButton *m_addStackBtn = nullptr;
    QLabel *m_hintLabel = nullptr;
    QScrollArea *m_scrollArea = nullptr;
    QWidget *m_columnsHost = nullptr;
    QHBoxLayout *m_columnsLayout = nullptr;
};
