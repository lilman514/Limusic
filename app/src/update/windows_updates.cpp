// SPDX-License-Identifier: AGPL-3.0-or-later
#include "windows_updates.h"
#include "windows_package.h"
#include <QCoreApplication>
#include <QDir>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QtConcurrent/QtConcurrentRun>

namespace Limusic {
namespace {
const QString repository = QStringLiteral("lilman514/Limusic");
const QString archive = QStringLiteral("Limusic-Windows-x64.zip");
constexpr auto automaticKey = "updates/checkOnStartup";

bool trustedRedirect(const QUrl &url) {
    return url.isValid() && url.scheme() == "https" && url.userInfo().isEmpty() && url.port(443) == 443
        && (url.host() == "release-assets.githubusercontent.com" || url.host() == "objects.githubusercontent.com");
}
}

WindowsUpdates::WindowsUpdates()
    : WindowsUpdates(Packages::root(), QVersionNumber::fromString(QCoreApplication::applicationVersion()),
                     nullptr, Packages::packaged(QCoreApplication::applicationDirPath())) {}

WindowsUpdates::WindowsUpdates(QString root, QVersionNumber version, QNetworkAccessManager *network, bool enabled)
    : m_root(std::move(root)), m_version(std::move(version)), m_network(network), m_enabled(enabled),
      m_autoUpdate(enabled && QSettings().value(automaticKey, true).toBool()) {
    m_deadline.setSingleShot(true);
    connect(&m_deadline, &QTimer::timeout, this, [this] {
        finish("error", tr("The update check timed out. You can try again later."));
    });
}

WindowsUpdates::~WindowsUpdates() {
    if (m_cancel) m_cancel->store(true);
    if (auto *reply = m_reply.data()) {
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
    }
    m_file.close();
}

void WindowsUpdates::setAutoUpdate(bool enabled) {
    if (!m_enabled || enabled == m_autoUpdate) return;
    m_autoUpdate = enabled;
    QSettings().setValue(automaticKey, enabled);
    emit changed();
}

bool WindowsUpdates::busy() const {
    return m_state == "checking" || m_state == "downloading" || m_state == "staging";
}

void WindowsUpdates::finish(const QString &state, const QString &error) {
    m_deadline.stop();
    if (m_cancel) m_cancel->store(true);
    m_cancel.reset();
    if (auto *reply = m_reply.data()) {
        m_reply.clear();
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
    m_file.close();
    m_stage.reset();
    m_error = error;
    m_state = state;
    emit changed();
    emit completed();
}

void WindowsUpdates::cancelDownload() {
    if (busy()) finish("cancelled");
}

void WindowsUpdates::checkForUpdates() {
    if (!m_enabled || busy()) return;
    m_latest = Packages::latest(m_root);
    if (m_latest > m_version) {
        finish("ready");
        return;
    }
    if (!m_network) m_network = new QNetworkAccessManager(this);
    m_latest = {};
    m_error.clear();
    m_json.clear();
    m_hash.reset();
    m_downloaded = m_total = 0;
    m_state = "checking";
    m_deadline.start(4000);
    get(QUrl("https://api.github.com/repos/" + repository + "/releases/latest"), true);
    emit changed();
}

void WindowsUpdates::get(const QUrl &url, bool metadata, bool redirected) {
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Limusic/" + currentVersion());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    request.setTransferTimeout(metadata ? 4000 : 30000);
    auto *reply = m_network->get(request);
    m_reply = reply;
    reply->setReadBufferSize(512 * 1024);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, metadata] {
        readChunk(reply, metadata);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, metadata, redirected] {
        if (m_reply != reply) return;
        readChunk(reply, metadata);
        if (m_reply != reply) return;
        m_reply.clear();
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto location = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        if (reply->error() != QNetworkReply::NoError)
            return finish("error", tr("Couldn’t reach GitHub. Check your connection and try again."));
        if (!metadata && !redirected && (status == 302 || status == 307) && trustedRedirect(location))
            return get(location, false, true);
        if (status != 200) return finish("error", tr("GitHub did not return the expected release."));
        if (metadata) {
            m_deadline.stop();
            selectRelease();
        } else {
            stage();
        }
    });
}

void WindowsUpdates::readChunk(QNetworkReply *reply, bool metadata) {
    if (m_reply != reply) return;
    if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
        reply->readAll();
        return;
    }
    while (reply->bytesAvailable() > 0) {
        const QByteArray data = reply->read(128 * 1024);
        if (data.isEmpty()) break;
        if (metadata) {
            m_json.append(data);
            if (m_json.size() > 1024 * 1024) return finish("error", tr("Release information is too large."));
        } else {
            if (m_downloaded + data.size() > m_total)
                return finish("error", tr("Unexpected update size."));
            if (m_file.write(data) != data.size())
                return finish("error", tr("Couldn’t save the update. Check available disk space."));
            m_hash.addData(data);
            m_downloaded += data.size();
        }
    }
    if (!metadata) emit changed();
}

void WindowsUpdates::selectRelease() {
    const QJsonObject release = QJsonDocument::fromJson(m_json).object();
    const QString tag = release.value("tag_name").toString();
    m_latest = Packages::parseTag(tag);
    if (m_latest.isNull() || release.value("draft").toBool(true) || release.value("prerelease").toBool(true))
        return finish("error", tr("Couldn’t verify the latest stable release."));
    if (m_latest <= m_version) return finish("up-to-date");

    QJsonObject asset;
    for (const auto entry : release.value("assets").toArray()) {
        auto candidate = entry.toObject();
        if (candidate.value("name").toString() != archive) continue;
        if (!asset.isEmpty()) return finish("error", tr("The release has duplicate Windows packages."));
        asset = candidate;
    }
    const auto digest = asset.value("digest").toString();
    m_total = asset.value("size").toInteger();
    static const QRegularExpression checksum(QStringLiteral("\\Asha256:[0-9a-fA-F]{64}\\z"));
    if (!checksum.match(digest).hasMatch() || m_total <= 0 || m_total > Packages::maxArchiveSize ||
        asset.value("state").toString() != "uploaded")
        return finish("error", tr("The Windows package or its checksum is missing."));
    m_digest = digest.mid(7).toLatin1().toLower();
    if (!QDir().mkpath(m_root)) return finish("error", tr("Couldn’t create the updates folder."));
    m_stage = std::make_shared<QTemporaryDir>(m_root + "/download-XXXXXX");
    m_file.setFileName(m_stage->filePath("app.zip"));
    if (!m_stage->isValid() || !m_file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return finish("error", tr("Couldn’t save the Windows package."));
    m_state = "downloading";
    get(QUrl("https://github.com/" + repository + "/releases/download/" + tag + "/" + archive), false);
    emit changed();
}

void WindowsUpdates::stage() {
    const bool flushed = m_file.flush();
    m_file.close();
    if (!flushed || m_downloaded != m_total || m_hash.result().toHex() != m_digest)
        return finish("error", tr("The download failed verification. Your installed version is unchanged."));
    m_state = "staging";
    m_cancel = std::make_shared<std::atomic_bool>(false);
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, token = m_cancel] {
        watcher->deleteLater();
        if (token != m_cancel) return;
        const QString error = watcher->result();
        if (!error.isEmpty()) return finish("error", error);
        m_latest = Packages::latest(m_root);
        if (m_latest <= m_version) return finish("error", tr("The new player could not be verified."));
        finish("ready");
    });
    watcher->setFuture(QtConcurrent::run([root = m_root, version = m_latest, folder = m_stage, token = m_cancel] {
        return Packages::install(root, version, folder->filePath("app.zip"), token);
    }));
    emit changed();
}
} // namespace Limusic
