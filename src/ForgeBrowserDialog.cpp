#include "ForgeBrowserDialog.h"

#include "ForgeApi.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {

class ForgeProviderPage final : public QWidget
{
public:
    enum class Provider {
        GitHub,
        GitLab
    };

    explicit ForgeProviderPage(Provider provider, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_provider(provider)
        , m_process(new QProcess(this))
    {
        auto *layout = new QVBoxLayout(this);
        auto *controls = new QHBoxLayout;
        m_accountCombo = new QComboBox(this);
        m_accountCombo->setMinimumWidth(220);
        m_refreshButton = new QPushButton(tr("Refresh"), this);
        controls->addWidget(new QLabel(tr("Authenticated host/account:"), this));
        controls->addWidget(m_accountCombo, 1);
        controls->addWidget(m_refreshButton);
        layout->addLayout(controls);

        m_searchEdit = new QLineEdit(this);
        m_searchEdit->setPlaceholderText(tr("Filter projects..."));
        m_searchEdit->setClearButtonEnabled(true);
        layout->addWidget(m_searchEdit);

        m_table = new QTableWidget(this);
        m_table->setColumnCount(4);
        m_table->setHorizontalHeaderLabels({tr("Project"), tr("Description"), tr("Updated"), tr("Visibility")});
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::SingleSelection);
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_table->setAlternatingRowColors(true);
        m_table->verticalHeader()->setVisible(false);
        m_table->horizontalHeader()->setStretchLastSection(true);
        m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        layout->addWidget(m_table, 1);

        auto *bottom = new QHBoxLayout;
        m_statusLabel = new QLabel(this);
        auto *openButton = new QPushButton(tr("Open in Browser"), this);
        bottom->addWidget(m_statusLabel, 1);
        bottom->addWidget(openButton);
        layout->addLayout(bottom);

        connect(m_refreshButton, &QPushButton::clicked, this, [this]() { refreshAccounts(); });
        connect(m_accountCombo, &QComboBox::currentIndexChanged, this, [this]() {
            if (m_phase == Phase::Idle && m_accountCombo->currentIndex() >= 0) {
                fetchProjects();
            }
        });
        connect(m_searchEdit, &QLineEdit::textChanged, this, [this]() { populateTable(); });
        connect(openButton, &QPushButton::clicked, this, [this]() { openSelectedProject(); });
        connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
            QTableWidgetItem *item = m_table->item(row, 0);
            if (item) {
                openProjectUrl(item->data(Qt::UserRole).toString());
            }
        });

        connect(m_process, &QProcess::readyReadStandardOutput, this, [this]() {
            m_output += m_process->readAllStandardOutput();
        });
        connect(m_process, &QProcess::readyReadStandardError, this, [this]() {
            m_process->readAllStandardError();
        });
        connect(m_process, &QProcess::finished, this,
                [this](int exitCode, QProcess::ExitStatus exitStatus) {
                    finishOperation(exitCode, exitStatus);
                });
        connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                m_timeout.stop();
                setBusy(false);
                m_phase = Phase::Idle;
                m_statusLabel->setText(tr("Could not start the CLI. Check that it is installed and on PATH."));
            }
        });
        connect(&m_timeout, &QTimer::timeout, this, [this]() {
            m_timedOut = true;
            m_process->kill();
        });
        m_timeout.setSingleShot(true);

        refreshAccounts();
    }

private:
    enum class Phase {
        Idle,
        DetectAccounts,
        FetchProjects
    };

    QString executableName() const
    {
        return m_provider == Provider::GitHub ? QStringLiteral("gh") : QStringLiteral("glab");
    }

    QStringList accountArguments() const
    {
        if (m_provider == Provider::GitHub) {
            return {QStringLiteral("auth"), QStringLiteral("status"),
                    QStringLiteral("--json"), QStringLiteral("hosts")};
        }
        return {QStringLiteral("auth"), QStringLiteral("status"), QStringLiteral("--all"),
                QStringLiteral("--output"), QStringLiteral("json")};
    }

    void refreshAccounts()
    {
        if (m_process->state() != QProcess::NotRunning) {
            return;
        }

        const QString executable = QStandardPaths::findExecutable(executableName());
        if (executable.isEmpty()) {
            m_accountCombo->clear();
            m_table->setRowCount(0);
            m_projects.clear();
            m_statusLabel->setText(tr("%1 CLI is not installed or is not on PATH.").arg(executableName()));
            return;
        }

        m_executable = executable;
        if (m_provider == Provider::GitHub) {
            m_process->setProcessEnvironment(QProcessEnvironment::systemEnvironment());
        }
        m_phase = Phase::DetectAccounts;
        m_output.clear();
        m_timedOut = false;
        setBusy(true);
        m_statusLabel->setText(tr("Checking authenticated accounts..."));
        m_process->start(m_executable, accountArguments());
        m_timeout.start(30000);
    }

    void fetchProjects()
    {
        if (m_process->state() != QProcess::NotRunning || m_accountCombo->currentIndex() < 0) {
            return;
        }

        const QString host = m_accountCombo->currentData().toString();
        m_projects.clear();
        populateTable();
        QStringList arguments;
        if (m_provider == Provider::GitHub) {
            QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
            environment.insert(QStringLiteral("GH_HOST"), host);
            m_process->setProcessEnvironment(environment);
            arguments = {QStringLiteral("repo"), QStringLiteral("list"), QStringLiteral("--limit"),
                         QStringLiteral("100"), QStringLiteral("--json"),
                         QStringLiteral("nameWithOwner,description,url,updatedAt,visibility,isPrivate")};
        } else {
            arguments = {QStringLiteral("api"), QStringLiteral("--hostname"), host,
                         QStringLiteral("--paginate"), QStringLiteral("--output"), QStringLiteral("json"),
                         QStringLiteral("projects?membership=true&simple=true&per_page=100")};
        }

        m_phase = Phase::FetchProjects;
        m_output.clear();
        m_timedOut = false;
        setBusy(true);
        m_statusLabel->setText(tr("Loading projects from %1...").arg(host));
        m_process->start(m_executable, arguments);
        m_timeout.start(60000);
    }

    void finishOperation(int exitCode, QProcess::ExitStatus exitStatus)
    {
        m_output += m_process->readAllStandardOutput();
        m_process->readAllStandardError();
        m_timeout.stop();
        setBusy(false);
        const Phase completedPhase = m_phase;
        m_phase = Phase::Idle;

        if (m_timedOut) {
            m_statusLabel->setText(tr("The request timed out. Check the connection and try again."));
            return;
        }
        if (exitStatus != QProcess::NormalExit) {
            m_statusLabel->setText(tr("The CLI process did not complete successfully."));
            return;
        }

        if (completedPhase == Phase::DetectAccounts) {
            const QList<ForgeApi::Account> accounts =
                m_provider == Provider::GitHub ? ForgeApi::parseGitHubAccounts(m_output)
                                               : ForgeApi::parseGitLabAccounts(m_output);
            const QString selectedHost = m_accountCombo->currentData().toString();
            {
                const QSignalBlocker blocker(m_accountCombo);
                m_accountCombo->clear();
                for (const ForgeApi::Account &account : accounts) {
                    const QString label = account.login.isEmpty()
                                              ? account.host
                                              : QStringLiteral("%1 @ %2").arg(account.login, account.host);
                    m_accountCombo->addItem(label, account.host);
                }
                const int selectedIndex = m_accountCombo->findData(selectedHost);
                if (selectedIndex >= 0) {
                    m_accountCombo->setCurrentIndex(selectedIndex);
                }
            }
            if (accounts.isEmpty()) {
                m_table->setRowCount(0);
                m_projects.clear();
                m_statusLabel->setText(tr("No authenticated accounts found. Sign in with %1 and refresh.")
                                           .arg(executableName()));
                return;
            }
            fetchProjects();
            return;
        }

        if (completedPhase == Phase::FetchProjects) {
            if (exitCode != 0) {
                m_projects.clear();
                populateTable();
                m_statusLabel->setText(tr("Could not load projects. Check CLI authentication and network access."));
                return;
            }

            m_projects = m_provider == Provider::GitHub ? ForgeApi::parseGitHubProjects(m_output)
                                                        : ForgeApi::parseGitLabProjects(m_output);
            populateTable();
            m_statusLabel->setText(tr("%1 projects loaded").arg(m_projects.size()));
        }
    }

    void setBusy(bool busy)
    {
        m_refreshButton->setEnabled(!busy);
        m_accountCombo->setEnabled(!busy);
    }

    void populateTable()
    {
        m_table->setSortingEnabled(false);
        m_table->setRowCount(0);
        const QString query = m_searchEdit->text().trimmed();
        for (const ForgeApi::Project &project : m_projects) {
            if (!query.isEmpty()
                && !project.name.contains(query, Qt::CaseInsensitive)
                && !project.description.contains(query, Qt::CaseInsensitive)) {
                continue;
            }
            const int row = m_table->rowCount();
            m_table->insertRow(row);
            auto *nameItem = new QTableWidgetItem(project.name);
            nameItem->setData(Qt::UserRole, project.url);
            nameItem->setToolTip(project.url);
            m_table->setItem(row, 0, nameItem);
            m_table->setItem(row, 1, new QTableWidgetItem(project.description));
            m_table->setItem(row, 2, new QTableWidgetItem(project.updatedAt));
            m_table->setItem(row, 3, new QTableWidgetItem(project.visibility));
        }
        m_table->setSortingEnabled(true);
    }

    void openSelectedProject()
    {
        QTableWidgetItem *item = m_table->item(m_table->currentRow(), 0);
        if (item) {
            openProjectUrl(item->data(Qt::UserRole).toString());
        }
    }

    void openProjectUrl(const QString &url)
    {
        const QUrl projectUrl(url);
        if (projectUrl.isValid() && !projectUrl.host().isEmpty()
            && (projectUrl.scheme() == QLatin1String("http")
                || projectUrl.scheme() == QLatin1String("https"))) {
            QDesktopServices::openUrl(projectUrl);
        }
    }

    Provider m_provider;
    QProcess *m_process = nullptr;
    QTimer m_timeout;
    QComboBox *m_accountCombo = nullptr;
    QPushButton *m_refreshButton = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QTableWidget *m_table = nullptr;
    QLabel *m_statusLabel = nullptr;
    QString m_executable;
    QByteArray m_output;
    QList<ForgeApi::Project> m_projects;
    Phase m_phase = Phase::Idle;
    bool m_timedOut = false;
};

} // namespace

ForgeBrowserDialog::ForgeBrowserDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("GitHub & GitLab Projects"));
    resize(1050, 650);

    auto *layout = new QVBoxLayout(this);
    m_tabs = new QTabWidget(this);
    m_tabs->addTab(new ForgeProviderPage(ForgeProviderPage::Provider::GitHub, m_tabs), tr("GitHub"));
    m_tabs->addTab(new ForgeProviderPage(ForgeProviderPage::Provider::GitLab, m_tabs), tr("GitLab"));
    layout->addWidget(m_tabs, 1);

    auto *closeButton = new QPushButton(tr("Close"), this);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    auto *bottom = new QHBoxLayout;
    bottom->addStretch();
    bottom->addWidget(closeButton);
    layout->addLayout(bottom);
}
