#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QKeySequence>
#include <QSettings>
#include <QString>
#include <QStringList>

// Customizable game-style keyboard navigation bindings.
struct NavigationKeybindings
{
    QKeySequence paneGroups = QKeySequence(Qt::Key_Q);
    QKeySequence paneProjects = QKeySequence(Qt::Key_E);
    QKeySequence moveUp = QKeySequence(Qt::Key_W);
    QKeySequence moveDown = QKeySequence(Qt::Key_S);
    QKeySequence prevAction = QKeySequence(Qt::Key_A);
    QKeySequence nextAction = QKeySequence(Qt::Key_D);
    QKeySequence confirm = QKeySequence(Qt::Key_Space);
    QKeySequence prevGroup = QKeySequence(Qt::Key_PageUp);
    QKeySequence nextGroup = QKeySequence(Qt::Key_PageDown);
};

// Persists user configuration and usage history for kore using QSettings
// (native platform storage: registry on Windows, plist on macOS, ini on
// Linux).
class AppSettings
{
public:
    AppSettings();

    // Workspace root override. Empty means "auto-resolve".
    QString workspaceOverride() const;
    void setWorkspaceOverride(const QString &path);

    // Maximum directory depth when scanning the workspace (default: 3).
    int scanDepth() const;
    void setScanDepth(int depth);

    // Command used to open a project in an IDE. `%1` is replaced with the
    // project path.
    QString ideCommand() const;
    void setIdeCommand(const QString &command);
    static QStringList detectedIdeCommands();
    static QString autoDetectIdeCommand();

    // Command used to open a project in a CLI. `%1` is replaced with
    // the project path.
    QString terminalCommand() const;
    void setTerminalCommand(const QString &command);
    static QStringList detectedTerminalCommands();
    static QString autoDetectTerminalCommand();

    // Command used to open a project in an agent IDE. `%1` is replaced
    // with the project path.
    QString openCodeCommand() const;
    void setOpenCodeCommand(const QString &command);
    static QStringList detectedAgentIdeCommands();
    static QString autoDetectAgentIdeCommand();

    // Records that `path` was just opened, updating its last-opened
    // timestamp and moving it to the front of the recent list.
    void recordOpened(const QString &path);

    // Returns the last time `path` was opened, or an invalid QDateTime if
    // it has never been opened.
    QDateTime lastOpenTime(const QString &path) const;

    // Returns the list of recently opened project paths, most recent first.
    QStringList recentProjects(int maxCount = 10) const;
    void removeRecentProject(const QString &path);
    void clearRecentProjects();

    // Platform-appropriate default command for opening a CLI.
    static QString defaultTerminalCommand();

    // Game-style keyboard navigation bindings.
    NavigationKeybindings navigationKeybindings() const;
    void setNavigationKeybindings(const NavigationKeybindings &bindings);

    // Persists per-window geometry (size, position, maximized state) and layout state.
    QByteArray windowGeometry(const QString &name) const;
    void setWindowGeometry(const QString &name, const QByteArray &geometry);
    QByteArray windowState(const QString &name) const;
    void setWindowState(const QString &name, const QByteArray &state);

private:
    QSettings m_settings;
};
