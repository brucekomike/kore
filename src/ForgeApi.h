#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace ForgeApi {

struct Account
{
    QString host;
    QString login;
};

struct Project
{
    QString name;
    QString description;
    QString url;
    QString updatedAt;
    QString visibility;
};

QList<Account> parseGitHubAccounts(const QByteArray &json);
QList<Account> parseGitLabAccounts(const QByteArray &json);
QList<Project> parseGitHubProjects(const QByteArray &json);
QList<Project> parseGitLabProjects(const QByteArray &json);

} // namespace ForgeApi
