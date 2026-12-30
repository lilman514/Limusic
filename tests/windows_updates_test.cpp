// SPDX-License-Identifier: AGPL-3.0-or-later
#include "update/windows_package.h"
#include "update/windows_updates.h"
#include "update/windows_artwork.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>
#include <algorithm>
#include <cstring>

using Limusic::WindowsUpdates;
namespace Packages = Limusic::Packages;

namespace {
const QUrl feed("https://api.github.com/repos/lilman514/Limusic/releases/latest");
const QString packageName("Limusic-Windows-x64.zip");
const QString tag("limusic-v1.10.0");
const QVersionNumber running(1, 9, 9);

QUrl downloadUrl(const QString &version)
{
    return QUrl("https://github.com/lilman514/Limusic/releases/download/" + version + "/" + packageName);
}

QJsonObject package(const QByteArray &data)
{
    const auto digest = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
    return {{"name", packageName}, {"state", "uploaded"}, {"size", qint64(data.size())},
            {"digest", "sha256:" + QString::fromLatin1(digest)}};
}

QByteArray release(const QString &version, const QJsonArray &assets = {}, bool draft = false, bool preview = false)
{
    return QJsonDocument(QJsonObject{{"tag_name", version}, {"assets", assets},
                                    {"draft", draft}, {"prerelease", preview}}).toJson(QJsonDocument::Compact);
}

struct Response {
    int status = 200;
    QByteArray body;
    QUrl redirect;
    QNetworkReply::NetworkError failure = QNetworkReply::NoError;
    bool stall = false;
};

class Reply final : public QNetworkReply {
    Response response;
    qint64 offset = 0;
    int &aborts;
public:
    Reply(const QNetworkRequest &request, Response answer, int &count, QObject *parent)
        : QNetworkReply(parent), response(std::move(answer)), aborts(count)
    {
        setRequest(request);
        setUrl(request.url());
        setOperation(QNetworkAccessManager::GetOperation);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
        if (!response.redirect.isEmpty())
            setAttribute(QNetworkRequest::RedirectionTargetAttribute, response.redirect);
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        QTimer::singleShot(0, this, [this] {
            if (isFinished()) return;
            if (response.failure != NoError) setError(response.failure, "test network failure");
            if (!response.body.isEmpty()) emit readyRead();
            if (isFinished() || response.stall) return;
            setFinished(true);
            emit finished();
        });
    }

    void abort() override
    {
        if (isFinished()) return;
        ++aborts;
        setError(OperationCanceledError, "cancelled");
        setFinished(true);
        emit finished();
    }

    qint64 bytesAvailable() const override { return response.body.size() - offset; }

    qint64 readData(char *destination, qint64 capacity) override
    {
        const auto length = std::min(capacity, bytesAvailable());
        if (length <= 0) return -1;
        std::memcpy(destination, response.body.constData() + offset, size_t(length));
        offset += length;
        return length;
    }
};

class Network final : public QNetworkAccessManager {
public:
    QList<Response> answers;
    QList<QUrl> requests;
    int aborts = 0;
    bool validRequests = true;
    bool onlineMetadata = false;

    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *body) override
    {
        requests.append(request.url());
        validRequests &= op == GetOperation && !body &&
            request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() == QNetworkRequest::ManualRedirectPolicy &&
            request.header(QNetworkRequest::UserAgentHeader).toString().startsWith("Limusic/");
        if (onlineMetadata && requests.size() == 1 && request.url() == feed && validRequests)
            return QNetworkAccessManager::createRequest(op, request, body);
        if (answers.isEmpty()) {
            validRequests = false;
            return new Reply(request, Response{500}, aborts, this);
        }
        return new Reply(request, answers.takeFirst(), aborts, this);
    }
};

bool noDownloads(const QString &home)
{
    return QDir(home).entryList({"download-*"}, QDir::Dirs | QDir::Hidden).isEmpty();
}
} // namespace

class WindowsUpdatesTest : public QObject {
    Q_OBJECT
    QTemporaryDir settings;

private slots:
    void initTestCase()
    {
        QVERIFY(settings.isValid());
        QCoreApplication::setOrganizationName("LimusicTests");
        QCoreApplication::setApplicationName("WindowsUpdatesTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.path());
    }

    void cleanup() { QSettings().clear(); }

    void shortcutGrouping()
    {
        using namespace Limusic::Shortcuts;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
        const auto done = qScopeGuard([] { CoUninitialize(); });
        const auto player = QDir::toNativeSeparators(Packages::directory(dir.path(), running) + "/Limusic.exe");
        const auto create = [&](const QString &file, const QString &target, const wchar_t *args) {
            ComPtr<IShellLinkW> link;
            ComPtr<IPersistFile> disk;
            QVERIFY(SUCCEEDED(CoCreateInstance(__uuidof(ShellLink), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))));
            QVERIFY(SUCCEEDED(link.As(&disk)));
            QVERIFY(SUCCEEDED(link->SetPath(target.toStdWString().c_str())));
            QVERIFY(SUCCEEDED(link->SetArguments(args)));
            QVERIFY(SUCCEEDED(disk->Save(QDir::toNativeSeparators(file).toStdWString().c_str(), TRUE)));
        };
        const auto path = dir.filePath("Limusic.lnk");
        create(path, player, L"");
        QCOMPARE(identify(path, dir.path()), Result::Updated);
        QCOMPARE(identify(path, dir.path()), Result::Unchanged);
        const auto icon = dir.filePath("Limusic-live.ico");
        QCOMPARE(identify(path, dir.path(), icon), Result::Updated);
        QCOMPARE(identify(path, dir.path(), icon), Result::Unchanged);
        QCOMPARE(identify(path, dir.path(), dir.filePath("other.ico")), Result::Unchanged);
        create(path, player, L"--custom");
        QCOMPARE(identify(path, dir.path()), Result::Ignored);
        create(path, player, L"");
        QCOMPARE(identify(path, dir.path() + "/other"), Result::Ignored);
    }

    void taskbarIdentity()
    {
        using namespace Limusic::Shortcuts;
        const auto window = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
        QVERIFY(window);
        const auto close = qScopeGuard([&] { DestroyWindow(window); });
        WindowIdentity identity;
        QVERIFY(identity.attach(window, "C:/test/live.ico"));
        ComPtr<IPropertyStore> properties;
        QVERIFY(SUCCEEDED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(&properties))));
        const auto value = [&](REFPROPERTYKEY key) {
            PROPVARIANT v{};
            const auto clear = qScopeGuard([&] { PropVariantClear(&v); });
            return SUCCEEDED(properties->GetValue(key, &v)) && v.vt == VT_LPWSTR
                ? QString::fromWCharArray(v.pwszVal) : QString();
        };
        QCOMPARE(value(PKEY_AppUserModel_ID), QString::fromWCharArray(Limusic::windowsId));
        QCOMPARE(value(PKEY_AppUserModel_RelaunchIconResource), QDir::toNativeSeparators("C:/test/live.ico,0"));
        identity.clear();
        QVERIFY(value(PKEY_AppUserModel_ID).isEmpty() && value(PKEY_AppUserModel_RelaunchIconResource).isEmpty());
    }

    void pinnedArtwork()
    {
        using namespace Limusic::Shortcuts;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("test.ico");
        QImage original(48,48,QImage::Format_ARGB32);
        original.fill(Qt::green);
        QVERIFY(writeIcon(path, original));
        QWindow player;
        auto change = [&](QColor color) {
            auto tile = original;
            tile.fill(color);
            tile.setPixelColor(36,36,QColor(16,35,34));
            player.setIcon(QIcon(QPixmap::fromImage(tile)));
        };
        change(Qt::green);
        {
            TaskbarArtwork artwork(&player, path, original);
            change(Qt::blue);
            QTRY_COMPARE(QImage(path).pixelColor(24,24), QColor(Qt::blue));
            change(Qt::yellow);
            change(Qt::red);
            QTRY_COMPARE(QImage(path).pixelColor(24,24), QColor(Qt::red));
        }
        QCOMPARE(QImage(path).pixelColor(24,24), QColor(Qt::green));
    }

    void switchPersistsWithoutDisablingManualChecks()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        Network network;
        WindowsUpdates disabled(home.path(), running, &network, false);
        disabled.setAutoUpdate(true);
        disabled.checkForUpdates();
        QVERIFY(!disabled.available() && !disabled.m_autoUpdate && network.requests.isEmpty());
        WindowsUpdates first(home.path(), running, &network, true);
        QVERIFY(first.m_autoUpdate);
        QSignalSpy changes(&first, &WindowsUpdates::changed);
        first.setAutoUpdate(false);
        first.setAutoUpdate(false);
        QCOMPARE(changes.count(), 1);
        WindowsUpdates reopened(home.path(), running, &network, true);
        QVERIFY(!reopened.m_autoUpdate);
        network.answers.append(Response{200, release("limusic-v1.9.9")});
        reopened.checkForUpdates();
        QTRY_COMPARE(reopened.m_state, QString("up-to-date"));
        QCOMPARE(network.requests, QList<QUrl>{feed});
        reopened.setAutoUpdate(true);
        WindowsUpdates next(home.path(), running, &network, true);
        QVERIFY(next.m_autoUpdate);
    }

    void cannotDowngradeOrRedownload()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        Network network;
        WindowsUpdates updater(home.path(), running, &network, true);
        for (const QString &version : {QString("limusic-v1.9.8"), QString("limusic-v1.9.9")}) {
            network.answers.append(Response{200, release(version, {package("inert")})});
            updater.checkForUpdates();
            QTRY_COMPARE(updater.m_state, QString("up-to-date"));
            QCOMPARE(updater.latestVersion(), version.mid(9));
            QVERIFY(updater.m_error.isEmpty() && !updater.m_file.isOpen());
        }
        QCOMPARE(network.requests, (QList<QUrl>{feed, feed}));
        QVERIFY(network.validRequests);
    }

    void refusesInvalidMetadata()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        Network network;
        WindowsUpdates updater(home.path(), running, &network, true);
        const auto asset = package("sample");
        QList<QByteArray> invalid = {
            "not json", "{}", QByteArray(1024 * 1024 + 1, 'x'),
            release(tag), release(tag, {asset, asset}), release("limusic-v1.10.0-dev", {asset}),
            release(tag, {asset}, true), release(tag, {asset}, false, true)
        };
        for (const auto &pair : QList<QPair<QString, QJsonValue>>{
                 {"name", "another.zip"}, {"size", 0}, {"size", 1073741825},
                 {"state", "processing"}, {"digest", "sha256:1234"}}) {
            auto malformed = asset;
            malformed.insert(pair.first, pair.second);
            invalid.append(release(tag, {malformed}));
        }
        QSignalSpy done(&updater, &WindowsUpdates::completed);
        for (const auto &body : invalid) {
            done.clear();
            network.answers.append(Response{200, body});
            updater.checkForUpdates();
            QTRY_COMPARE(done.count(), 1);
            QCOMPARE(updater.m_state, QString("error"));
            QVERIFY(!updater.m_error.isEmpty() && !updater.m_stage && !updater.m_deadline.isActive());
        }
        QCOMPARE(network.requests.size(), invalid.size());
        QVERIFY(network.validRequests && noDownloads(home.path()));
    }

    void networkFailureAndRetry()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        Network network;
        WindowsUpdates updater(home.path(), running, &network, true);
        network.answers = {Response{0, {}, {}, QNetworkReply::HostNotFoundError}, Response{403},
                           Response{302, {}, QUrl("https://objects.githubusercontent.com/meta")},
                           Response{200, release("limusic-v1.9.9")}};
        for (int i = 0; i < 3; ++i) {
            updater.checkForUpdates();
            QTRY_COMPARE(updater.m_state, QString("error"));
            QVERIFY(!updater.m_error.isEmpty());
        }
        updater.checkForUpdates();
        QTRY_COMPARE(updater.m_state, QString("up-to-date"));
        QVERIFY(updater.m_error.isEmpty() && network.validRequests);
        QCOMPARE(network.requests.size(), 4);
    }

    void downloadFailurePreservesInstallation()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        Network network;
        WindowsUpdates updater(home.path(), running, &network, true);
        const auto existing = Packages::directory(home.path(), running);
        QVERIFY(QDir().mkpath(existing));
        QFile saved(existing + "/keep.txt");
        QVERIFY(saved.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        QCOMPARE(saved.write("unchanged"), 9);
        saved.close();
        bool staged = false;
        connect(&updater, &WindowsUpdates::changed, this, [&] {
            if (updater.m_state == "staging") staged = true;
        });
        const QByteArray expected(300000, 'a');
        const auto metadata = release(tag, {package(expected)});
        for (const Response &answer : {Response{200, QByteArray(expected.size(), 'b')},
                                      Response{200, expected.left(5)}, Response{200, expected + 'b'},
                                      Response{404}, Response{200, expected}}) {
            staged = false;
            network.answers = {Response{200, metadata}, answer};
            network.requests.clear();
            QSignalSpy done(&updater, &WindowsUpdates::completed);
            updater.checkForUpdates();
            QTRY_COMPARE(done.count(), 1);
            QCOMPARE(updater.m_state, QString("error"));
            QCOMPARE(network.requests, (QList<QUrl>{feed, downloadUrl(tag)}));
            QVERIFY(network.validRequests && !updater.m_stage && !updater.m_file.isOpen());
            QCOMPARE(staged, answer.status == 200 && answer.body == expected);
            QVERIFY(!QFileInfo::exists(Packages::directory(home.path(), QVersionNumber(1, 10, 0))));
            QVERIFY(saved.open(QIODevice::ReadOnly));
            QCOMPARE(saved.readAll(), QByteArray("unchanged"));
            saved.close();
            QTRY_VERIFY(noDownloads(home.path()));
        }
    }

    void redirectPolicy()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        Network network;
        WindowsUpdates updater(home.path(), running, &network, true);
        const auto metadata = release(tag, {package("fixture")});
        for (const char *address : {"https://example.org/file", "http://release-assets.githubusercontent.com/file",
                                    "https://objects.githubusercontent.com:8080/file",
                                    "https://test@release-assets.githubusercontent.com/file"}) {
            network.answers = {Response{200, metadata}, Response{302, {}, QUrl(address)}};
            network.requests.clear();
            updater.checkForUpdates();
            QTRY_COMPARE(updater.m_state, QString("error"));
            QCOMPARE(network.requests, (QList<QUrl>{feed, downloadUrl(tag)}));
        }
        const QUrl cdn("https://objects.githubusercontent.com/package");
        network.answers = {Response{200, metadata}, Response{307, "discard redirect body", cdn}, Response{302, {}, cdn}};
        network.requests.clear();
        updater.checkForUpdates();
        QTRY_COMPARE(updater.m_state, QString("error"));
        QCOMPARE(network.requests, (QList<QUrl>{feed, downloadUrl(tag), cdn}));
        QVERIFY(network.validRequests && noDownloads(home.path()));
    }

    void cancellationAndTimeout()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        Network network;
        WindowsUpdates updater(home.path(), running, &network, true);
        const Response stall{200, {}, {}, QNetworkReply::NoError, true};
        QSignalSpy done(&updater, &WindowsUpdates::completed);
        network.answers = {stall, stall, Response{200, release(tag, {package("fixture")})},
                           Response{200, "fi", {}, QNetworkReply::NoError, true}};
        updater.checkForUpdates();
        updater.checkForUpdates();
        QCOMPARE(network.requests.size(), 1);
        updater.cancelDownload();
        updater.cancelDownload();
        QCOMPARE(done.count(), 1);
        QCOMPARE(updater.m_state, QString("cancelled"));
        updater.checkForUpdates();
        updater.m_deadline.start(1);
        QTRY_COMPARE(done.count(), 2);
        QCOMPARE(updater.m_state, QString("error"));
        updater.checkForUpdates();
        QTRY_COMPARE(updater.m_downloaded, 2);
        QCOMPARE(updater.m_state, QString("downloading"));
        updater.cancelDownload();
        QCOMPARE(done.count(), 3);
        QCOMPARE(updater.m_state, QString("cancelled"));
        QCOMPARE(network.aborts, 3);
        QVERIFY(!updater.m_file.isOpen() && !updater.m_stage && !updater.m_reply);
        QVERIFY(noDownloads(home.path()) && network.validRequests);
    }

    void verifiedUpgrade()
    {
        const QString fileName = qEnvironmentVariable("LIMUSIC_TEST_ZIP");
        if (fileName.isEmpty()) QSKIP("Set LIMUSIC_TEST_ZIP and LIMUSIC_TEST_VERSION to exercise a packaged build.");
        const auto value = qEnvironmentVariable("LIMUSIC_TEST_VERSION");
        const QString version = value.startsWith("limusic-v") ? value : "limusic-v" + value;
        const auto expected = Packages::parseTag(version);
        const QVersionNumber prior(1, 1, 7);
        QVERIFY(expected > prior);
        QFile file(fileName);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        QCOMPARE(bytes.size(), file.size());
        QTemporaryDir home;
        QVERIFY(home.isValid());
        Network network;
        const QUrl cdn("https://release-assets.githubusercontent.com/asset");
        network.answers = {Response{200, release(version, {package(bytes)})}, Response{302, "redirect", cdn},
                           Response{200, bytes}};
        WindowsUpdates updater(home.path(), prior, &network, true);
        QStringList states;
        connect(&updater, &WindowsUpdates::changed, this, [&] {
            if (states.isEmpty() || states.last() != updater.m_state) states.append(updater.m_state);
        });
        QSignalSpy done(&updater, &WindowsUpdates::completed);
        updater.checkForUpdates();
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 120000);
        QVERIFY2(updater.m_state == "ready", qPrintable(updater.m_error));
        QCOMPARE(states, (QStringList{"checking", "downloading", "staging", "ready"}));
        QCOMPARE(network.requests, (QList<QUrl>{feed, downloadUrl(version), cdn}));
        QVERIFY(network.validRequests && !updater.m_stage);
        QCOMPARE(updater.m_downloaded, qint64(bytes.size()));
        QCOMPARE(Packages::latest(home.path()), expected);
        QTRY_VERIFY(noDownloads(home.path()));
        updater.checkForUpdates();
        QCOMPARE(done.count(), 2);
        QCOMPARE(updater.m_state, QString("ready"));
        QCOMPARE(network.requests.size(), 3);
    }

    void publicUpgrade()
    {
        if (qEnvironmentVariableIntValue("LIMUSIC_TEST_LIVE_UPGRADE") != 1)
            QSKIP("Set LIMUSIC_TEST_LIVE_UPGRADE=1 to download the public build into a temporary folder.");
        QTemporaryDir home;
        QVERIFY(home.isValid());
        WindowsUpdates updater(home.path(), QVersionNumber(1, 1, 7), nullptr, true);
        QSignalSpy done(&updater, &WindowsUpdates::completed);
        updater.checkForUpdates();
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 240000);
        QVERIFY2(updater.m_state == "ready", qPrintable(updater.m_error));
        QCOMPARE(Packages::latest(home.path()).toString(), updater.latestVersion());
        QCOMPARE(updater.m_downloaded, updater.m_total);
        qInfo() << "Installed from GitHub" << updater.latestVersion() << updater.m_downloaded << "bytes";
    }

    void publicFeed()
    {
        if (qEnvironmentVariableIntValue("LIMUSIC_TEST_ONLINE") != 1)
            QSKIP("Set LIMUSIC_TEST_ONLINE=1 to check public GitHub metadata.");
        QTemporaryDir home;
        QVERIFY(home.isValid());
        Network network;
        network.onlineMetadata = true;
        WindowsUpdates updater(home.path(), QVersionNumber(65535, 0, 0), &network, true);
        QSignalSpy done(&updater, &WindowsUpdates::completed);
        updater.checkForUpdates();
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 10000);
        QVERIFY2(updater.m_state == "up-to-date", qPrintable(updater.m_error));
        QCOMPARE(network.requests, QList<QUrl>{feed});
        QVERIFY(network.validRequests && noDownloads(home.path()));
        qInfo() << "Latest stable release" << updater.latestVersion();
    }
};

QTEST_MAIN(WindowsUpdatesTest)
#include "windows_updates_test.moc"
