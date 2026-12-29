#include "ForgeApi.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

namespace {

QList<QJsonObject> objectsFromValue(const QJsonValue &value)
{
    QList<QJsonObject> objects;
    if (value.isArray()) {
        for (const QJsonValue &child : value.toArray()) {
            objects.append(objectsFromValue(child));
        }
    } else if (value.isObject()) {
        const QJsonObject object = value.toObject();
        if (object.contains(QStringLiteral("name"))
            || object.contains(QStringLiteral("nameWithOwner"))
            || object.contains(QStringLiteral("full_name"))
            || object.contains(QStringLiteral("path_with_namespace"))) {
            objects.append(object);
        } else if (object.contains(QStringLiteral("data"))) {
            objects.append(objectsFromValue(object.value(QStringLiteral("data"))));
        }
    }
    return objects;
}

QString visibilityFromObject(const QJsonObject &object)
{
    const QString visibility = object.value(QStringLiteral("visibility")).toString();
    if (!visibility.isEmpty()) {
        return visibility;
    }
    if (object.contains(QStringLiteral("isPrivate"))) {
        return object.value(QStringLiteral("isPrivate")).toBool() ? QStringLiteral("private")
                                                                  : QStringLiteral("public");
    }
    if (object.contains(QStringLiteral("private"))) {
        return object.value(QStringLiteral("private")).toBool() ? QStringLiteral("private")
                                                                : QStringLiteral("public");
    }
    return QString();
}

} // namespace

QList<ForgeApi::Account> ForgeApi::parseGitHubAccounts(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        return {};
    }

    QList<Account> accounts;
    const QJsonObject hosts = document.object().value(QStringLiteral("hosts")).toObject();
    for (auto host = hosts.constBegin(); host != hosts.constEnd(); ++host) {
        for (const QJsonValue &value : host.value().toArray()) {
            const QJsonObject account = value.toObject();
            if (account.value(QStringLiteral("state")).toString() != QLatin1String("success")
                || !account.value(QStringLiteral("active")).toBool()) {
                continue;
            }
            accounts.append({host.key(), account.value(QStringLiteral("login")).toString()});
        }
    }
    return accounts;
}

QList<ForgeApi::Account> ForgeApi::parseGitLabAccounts(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        return {};
    }

    QList<Account> accounts;
    const QJsonValue hostsValue = document.object().value(QStringLiteral("hosts"));
    if (hostsValue.isArray()) {
        for (const QJsonValue &value : hostsValue.toArray()) {
            const QJsonObject host = value.toObject();
            const QString hostname = host.value(QStringLiteral("host")).toString();
            if (host.value(QStringLiteral("state")).toString() == QLatin1String("success")
                && !hostname.isEmpty()) {
                accounts.append({hostname, host.value(QStringLiteral("user")).toString()});
            }
        }
    }
    return accounts;
}

QList<ForgeApi::Project> ForgeApi::parseGitHubProjects(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (document.isNull()) {
        return {};
    }

    QList<Project> projects;
    for (const QJsonObject &object : objectsFromValue(document.isArray()
                                                           ? QJsonValue(document.array())
                                                           : QJsonValue(document.object()))) {
        QString name = object.value(QStringLiteral("full_name")).toString();
        if (name.isEmpty()) {
            name = object.value(QStringLiteral("nameWithOwner")).toString(
                object.value(QStringLiteral("name")).toString());
        }
        if (name.isEmpty()) {
            continue;
        }
        QString url = object.value(QStringLiteral("html_url")).toString();
        if (url.isEmpty()) {
            url = object.value(QStringLiteral("url")).toString();
        }
        QString updatedAt = object.value(QStringLiteral("updated_at")).toString();
        if (updatedAt.isEmpty()) {
            updatedAt = object.value(QStringLiteral("updatedAt")).toString();
        }
        projects.append({name,
                         object.value(QStringLiteral("description")).toString(),
                         url,
                         updatedAt,
                         visibilityFromObject(object)});
    }
    return projects;
}

QList<ForgeApi::Project> ForgeApi::parseGitLabProjects(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (document.isNull()) {
        return {};
    }

    QList<Project> projects;
    for (const QJsonObject &object : objectsFromValue(document.isArray()
                                                           ? QJsonValue(document.array())
                                                           : QJsonValue(document.object()))) {
        const QString name = object.value(QStringLiteral("path_with_namespace")).toString(
            object.value(QStringLiteral("name")).toString());
        if (name.isEmpty()) {
            continue;
        }
        projects.append({name,
                         object.value(QStringLiteral("description")).toString(),
                         object.value(QStringLiteral("web_url")).toString(),
                         object.value(QStringLiteral("last_activity_at")).toString(),
                         visibilityFromObject(object)});
    }
    return projects;
}
