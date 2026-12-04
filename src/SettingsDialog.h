#pragma once

#include <QDialog>

class AppSettings;

QT_BEGIN_NAMESPACE
class QKeySequenceEdit;
class QLineEdit;
class QSpinBox;
QT_END_NAMESPACE

// Simple dialog allowing the user to configure the workspace folder
// override and the commands used to open a project in an IDE, CLI, or agent
// IDE.
class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(AppSettings *settings, QWidget *parent = nullptr);

private slots:
    void browseWorkspace();
    void detectIde();
    void detectTerminal();
    void detectAgentIde();
    void clearRecentHistory();
    void resetNavigationDefaults();
    void save();

private:
    AppSettings *m_settings;
    QLineEdit *m_workspaceEdit = nullptr;
    QSpinBox *m_scanDepthSpin = nullptr;
    QLineEdit *m_ideEdit = nullptr;
    QLineEdit *m_terminalEdit = nullptr;
    QLineEdit *m_openCodeEdit = nullptr;

    QKeySequenceEdit *m_keyPaneGroups = nullptr;
    QKeySequenceEdit *m_keyPaneProjects = nullptr;
    QKeySequenceEdit *m_keyMoveUp = nullptr;
    QKeySequenceEdit *m_keyMoveDown = nullptr;
    QKeySequenceEdit *m_keyPrevAction = nullptr;
    QKeySequenceEdit *m_keyNextAction = nullptr;
    QKeySequenceEdit *m_keyConfirm = nullptr;
    QKeySequenceEdit *m_keyPrevGroup = nullptr;
    QKeySequenceEdit *m_keyNextGroup = nullptr;
};
