// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreCAD.org

#include "lc_releasechecker.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>
#include <QVersionNumber>

#ifdef Q_OS_WIN
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <memory>
#include <qt_windows.h>
#include <winhttp.h>
#else
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
#endif

namespace {
constexpr char startupKey[] = "Startup/CheckForNewVersions";

bool managedPackage(bool fromStore)
{
    // The strictly confined LibreCAD snap has no network plug and updates via snapd.
    return fromStore || qgetenv("SNAP_NAME") == "librecad";
}

bool readStartupChoice(bool firstRun = false)
{
    // Only this profile can opt in. Qt normally inherits organization and
    // system defaults when a key is missing from the user's application store.
    QSettings settings;
    settings.setFallbacksEnabled(false);
    // Dismissing Welcome also completes setup. Persist the unchecked default
    // before the user can edit the checkbox, without changing existing choices.
    if (firstRun && !settings.contains(startupKey))
        settings.setValue(startupKey, false);

    const QString value = settings.value(startupKey).toString();
    return value == "true" || value == "1";
}
}

void LC_ReleaseChecker::initOption(QCheckBox* option, bool firstRun)
{
    if (managedPackage(LC_StorePackage::runsFromStorePackage())) {
        option->hide();
        return;
    }
    option->setChecked(readStartupChoice(firstRun));
}

void LC_ReleaseChecker::saveOption(const QCheckBox* option)
{
    if (!option->isHidden())
        QSettings().setValue(startupKey, option->isChecked());
}

bool LC_ReleaseChecker::shouldCheckOnStartup(bool setupAccepted, bool fromStore)
{
    return setupAccepted && !managedPackage(fromStore) && readStartupChoice();
}

QString LC_ReleaseChecker::newerReleaseTag(const QString& currentVersion, const QByteArray& response)
{
    const auto release = QJsonDocument::fromJson(response).object();
    if (release.value("draft").toBool(true) || release.value("prerelease").toBool(true))
        return {};

    // qmake may embed git describe (v2.2.1.6-42-gabcdef), CMake a bare number.
    static const QRegularExpression local(
        R"(\Av?([0-9]{1,9}(?:\.[0-9]{1,9}){2,3})([_-]rc[0-9]+)?(?:-[0-9]+-g[0-9a-f]+)?\z)");
    static const QRegularExpression published(R"(\Av?([0-9]{1,9}(?:\.[0-9]{1,9}){2,3})\z)");
    const QString tag = release.value("tag_name").toString();
    const auto current = local.match(currentVersion);
    const auto latest = published.match(tag);
    if (!current.hasMatch() || !latest.hasMatch())
        return {};
    const auto installed = QVersionNumber::fromString(current.captured(1)).normalized();
    const auto available = QVersionNumber::fromString(latest.captured(1)).normalized();
    // A final release supersedes a candidate with the same numeric version.
    const bool candidate = !current.captured(2).isEmpty();
    return (available > installed || (candidate && available == installed)) ? tag : QString();
}

namespace {
constexpr int maxResponseSize = 1024 * 1024;

void showNewRelease(QWidget* parent, const QByteArray& response)
{
    const auto tag = LC_ReleaseChecker::newerReleaseTag(QCoreApplication::applicationVersion(), response);
    if (tag.isEmpty() || !readStartupChoice())
        return;

    auto* prompt = new QMessageBox(QMessageBox::Information,
        QCoreApplication::translate("LC_ReleaseChecker", "New LibreCAD version"),
        QCoreApplication::translate("LC_ReleaseChecker",
            "LibreCAD %1 is available. Open the release page on GitHub?").arg(tag),
        QMessageBox::Yes | QMessageBox::No, parent);
    prompt->setAttribute(Qt::WA_DeleteOnClose);
    prompt->setDefaultButton(QMessageBox::No);
    prompt->setModal(false);
    QObject::connect(prompt, &QMessageBox::finished, prompt, [tag](int result) {
        if (result == QMessageBox::Yes)
            QDesktopServices::openUrl(QUrl("https://github.com/LibreCAD/LibreCAD/releases/tag/" + tag));
    });
    prompt->show();
}

#ifdef Q_OS_WIN
// windeployqt does not bundle OpenSSL for Qt 5. Use the system HTTPS
// implementation on a worker thread, without adding a TLS runtime to the installer.
QByteArray fetchLatestRelease()
{
    QElapsedTimer elapsed;
    elapsed.start();
    using Handle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    Handle session(WinHttpOpen(L"LibreCAD", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, 0), WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(), 3000, 5000, 5000, 5000))
        return {};
    Handle connection(WinHttpConnect(session.get(), L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0),
                      WinHttpCloseHandle);
    if (!connection)
        return {};
    Handle request(WinHttpOpenRequest(connection.get(), L"GET", L"/repos/LibreCAD/LibreCAD/releases/latest",
                                      nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      WINHTTP_FLAG_SECURE), WinHttpCloseHandle);
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy)) ||
        !WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
        return {};

    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) || status != 200)
        return {};

    QByteArray response;
    char buffer[8192];
    DWORD bytes = 0;
    while (elapsed.elapsed() < 15000 && WinHttpReadData(request.get(), buffer, sizeof(buffer), &bytes)) {
        if (!bytes)
            return response;
        if (response.size() + int(bytes) > maxResponseSize)
            break;
        response.append(buffer, int(bytes));
    }
    return {};
}
#endif
}

void LC_ReleaseChecker::checkOnStartup(QWidget* parent, bool setupAccepted)
{
    if (!shouldCheckOnStartup(setupAccepted))
        return;

#ifdef Q_OS_WIN
    auto* watcher = new QFutureWatcher<QByteArray>(parent);
    QObject::connect(watcher, &QFutureWatcher<QByteArray>::finished, parent, [watcher, parent] {
        watcher->deleteLater();
        showNewRelease(parent, watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(fetchLatestRelease));
#else
    auto* network = new QNetworkAccessManager(parent);
    QNetworkRequest request(QUrl("https://api.github.com/repos/LibreCAD/LibreCAD/releases/latest"));
    request.setRawHeader("User-Agent", "LibreCAD");
    auto* reply = network->get(request);
    reply->setReadBufferSize(maxResponseSize + 1);
    QTimer::singleShot(15000, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::finished, parent, [network, reply, parent] {
        network->deleteLater();
        if (reply->error() != QNetworkReply::NoError || reply->bytesAvailable() > maxResponseSize ||
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
            return;
        showNewRelease(parent, reply->readAll());
    });
#endif
}
