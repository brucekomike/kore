#include "ConfigViewerDialog.h"
#include "ConfigBackupManager.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>

namespace {
constexpr int kFilePathRole = Qt::UserRole + 1;
constexpr qint64 kMaxPreviewBytes = 2 * 1024 * 1024; // 2 MiB safety cap for viewer
} // namespace

ConfigViewerDialog::ConfigViewerDialog(const QString &initialFilePath, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Config & File Viewer"));
    resize(920, 620);
    new QShortcut(QKeySequence::Close, this, this, &QDialog::reject);
    buildUi();
    populateConfigList();

    if (!initialFilePath.isEmpty()) {
        openFile(initialFilePath);
    } else if (m_fileList->count() > 0) {
        m_fileList->setCurrentRow(0);
    }
}

void ConfigViewerDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);

    auto *splitter = new QSplitter(Qt::Horizontal, this);

    // Left panel: quick-access configs + Open File...
    auto *leftPanel = new QWidget(splitter);
    auto *leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(0, 0, 4, 0);

    auto *listTitle = new QLabel(tr("<b>Configs & Files</b>"), leftPanel);
    leftLayout->addWidget(listTitle);

    m_fileList = new QListWidget(leftPanel);
    connect(m_fileList, &QListWidget::currentItemChanged, this, &ConfigViewerDialog::onListItemChanged);
    leftLayout->addWidget(m_fileList, 1);

    auto *browseBtn = new QPushButton(tr("Open Any File..."), leftPanel);
    connect(browseBtn, &QPushButton::clicked, this, &ConfigViewerDialog::browseFile);
    leftLayout->addWidget(browseBtn);

    // Right panel: metadata + find + editor
    auto *rightPanel = new QWidget(splitter);
    auto *rightLayout = new QVBoxLayout(rightPanel);
    rightLayout->setContentsMargins(4, 0, 0, 0);

    auto *headerRow = new QHBoxLayout;
    m_fileInfoLabel = new QLabel(tr("Select a file to inspect."), rightPanel);
    m_fileInfoLabel->setWordWrap(true);
    headerRow->addWidget(m_fileInfoLabel, 1);

    auto *reloadBtn = new QPushButton(tr("Reload"), rightPanel);
    const QKeySequence reloadSeq(Qt::CTRL | Qt::Key_R);
    reloadBtn->setToolTip(tr("Reload file (%1)").arg(reloadSeq.toString(QKeySequence::NativeText)));
    new QShortcut(reloadSeq, this, this, &ConfigViewerDialog::reloadCurrentFile);
    connect(reloadBtn, &QPushButton::clicked, this, &ConfigViewerDialog::reloadCurrentFile);
    auto *copyBtn = new QPushButton(tr("Copy"), rightPanel);
    connect(copyBtn, &QPushButton::clicked, this, &ConfigViewerDialog::copyContents);
    auto *externalBtn = new QPushButton(tr("Open External"), rightPanel);
    connect(externalBtn, &QPushButton::clicked, this, &ConfigViewerDialog::openExternally);

    headerRow->addWidget(reloadBtn);
    headerRow->addWidget(copyBtn);
    headerRow->addWidget(externalBtn);
    rightLayout->addLayout(headerRow);

    auto *findRow = new QHBoxLayout;
    m_findEdit = new QLineEdit(rightPanel);
    m_findEdit->setPlaceholderText(tr("Find in file..."));
    m_findEdit->setClearButtonEnabled(true);
    connect(m_findEdit, &QLineEdit::returnPressed, this, &ConfigViewerDialog::findNext);

    auto *findNextBtn = new QPushButton(tr("Find Next"), rightPanel);
    connect(findNextBtn, &QPushButton::clicked, this, &ConfigViewerDialog::findNext);

    m_wrapCheck = new QCheckBox(tr("Word Wrap"), rightPanel);
    m_wrapCheck->setChecked(false);
    connect(m_wrapCheck, &QCheckBox::toggled, this, [this](bool checked) {
        m_editor->setLineWrapMode(checked ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    });

    findRow->addWidget(m_findEdit, 1);
    findRow->addWidget(findNextBtn);
    findRow->addWidget(m_wrapCheck);
    rightLayout->addLayout(findRow);

    m_editor = new QPlainTextEdit(rightPanel);
    m_editor->setReadOnly(true);
    m_editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_editor->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    rightLayout->addWidget(m_editor, 1);

    splitter->addWidget(leftPanel);
    splitter->addWidget(rightPanel);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({230, 690});
    root->addWidget(splitter, 1);

    auto *bottomRow = new QHBoxLayout;
    bottomRow->addStretch();
    auto *closeBtn = new QPushButton(tr("Close"), this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    bottomRow->addWidget(closeBtn);
    root->addLayout(bottomRow);
}

void ConfigViewerDialog::populateConfigList()
{
    m_fileList->clear();
    const QDir home(QDir::homePath());

    const QStringList candidates = {
        QStringLiteral(".zshrc"),
        QStringLiteral(".zprofile"),
        QStringLiteral(".bashrc"),
        QStringLiteral(".bash_profile"),
        QStringLiteral(".gitconfig"),
        QStringLiteral(".ssh/config"),
        QStringLiteral(".ssh/known_hosts")
    };

    for (const QString &rel : candidates) {
        const QString fullPath = home.filePath(rel);
        const bool exists = QFileInfo::exists(fullPath);
        auto *item = new QListWidgetItem(exists ? rel : tr("%1 (missing)").arg(rel), m_fileList);
        item->setData(kFilePathRole, fullPath);
        item->setToolTip(fullPath);
    }

    // Add any *.pub SSH public keys
    const QDir sshDir(home.filePath(QStringLiteral(".ssh")));
    if (sshDir.exists()) {
        const QFileInfoList pubs = sshDir.entryInfoList({QStringLiteral("*.pub")}, QDir::Files, QDir::Name);
        for (const QFileInfo &fi : pubs) {
            auto *item = new QListWidgetItem(QStringLiteral(".ssh/%1").arg(fi.fileName()), m_fileList);
            item->setData(kFilePathRole, fi.absoluteFilePath());
            item->setToolTip(fi.absoluteFilePath());
        }
    }
}

void ConfigViewerDialog::onListItemChanged(QListWidgetItem *current, QListWidgetItem *)
{
    if (!current) {
        return;
    }
    openFile(current->data(kFilePathRole).toString());
}

void ConfigViewerDialog::openFile(const QString &filePath)
{
    m_currentPath = filePath;
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) {
        m_fileInfoLabel->setText(tr("<b>%1</b> — <i>File does not exist</i>").arg(filePath.toHtmlEscaped()));
        m_editor->clear();
        m_editor->setPlaceholderText(tr("File not found: %1").arg(filePath));
        return;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        m_fileInfoLabel->setText(tr("<b>%1</b> — <i>Cannot open: %2</i>")
                                     .arg(filePath.toHtmlEscaped(), file.errorString().toHtmlEscaped()));
        m_editor->clear();
        return;
    }

    const QByteArray raw = file.read(kMaxPreviewBytes);
    const bool truncated = fi.size() > kMaxPreviewBytes;
    m_editor->setPlainText(QString::fromUtf8(raw));

    QString info = tr("<b>%1</b>  |  %2  |  Modified: %3")
                       .arg(filePath.toHtmlEscaped(),
                            ConfigBackupManager::formatSize(fi.size()),
                            fi.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
    if (truncated) {
        info += tr("  <i>(showing first 2 MiB)</i>");
    }
    m_fileInfoLabel->setText(info);
}

void ConfigViewerDialog::browseFile()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Open File to View"), QDir::homePath());
    if (path.isEmpty()) {
        return;
    }
    auto *item = new QListWidgetItem(QFileInfo(path).fileName(), m_fileList);
    item->setData(kFilePathRole, path);
    item->setToolTip(path);
    m_fileList->setCurrentItem(item);
}

void ConfigViewerDialog::reloadCurrentFile()
{
    if (!m_currentPath.isEmpty()) {
        openFile(m_currentPath);
    }
}

void ConfigViewerDialog::copyContents()
{
    QApplication::clipboard()->setText(m_editor->toPlainText());
}

void ConfigViewerDialog::openExternally()
{
    if (!m_currentPath.isEmpty() && QFileInfo::exists(m_currentPath)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_currentPath));
    }
}

void ConfigViewerDialog::findNext()
{
    const QString needle = m_findEdit->text();
    if (needle.isEmpty()) {
        return;
    }
    if (!m_editor->find(needle)) {
        // Wrap around to top
        QTextCursor cursor = m_editor->textCursor();
        cursor.movePosition(QTextCursor::Start);
        m_editor->setTextCursor(cursor);
        m_editor->find(needle);
    }
}
