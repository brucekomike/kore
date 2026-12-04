#pragma once

#include <QDialog>

QT_BEGIN_NAMESPACE
class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPlainTextEdit;
QT_END_NAMESPACE

// Simple read-only file & config viewer for inspecting dotfiles,
// SSH configs, or any local text file.
class ConfigViewerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ConfigViewerDialog(const QString &initialFilePath = QString(), QWidget *parent = nullptr);

public slots:
    void openFile(const QString &filePath);

private slots:
    void browseFile();
    void reloadCurrentFile();
    void copyContents();
    void openExternally();
    void findNext();
    void onListItemChanged(QListWidgetItem *current, QListWidgetItem *previous);

private:
    void buildUi();
    void populateConfigList();

    QString m_currentPath;
    QListWidget *m_fileList = nullptr;
    QLabel *m_fileInfoLabel = nullptr;
    QLineEdit *m_findEdit = nullptr;
    QCheckBox *m_wrapCheck = nullptr;
    QPlainTextEdit *m_editor = nullptr;
};
