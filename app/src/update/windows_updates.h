// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTemporaryDir>
#include <QTimer>
#include <QVersionNumber>
#include <atomic>
#include <memory>

class InstanceCoordinator;
class WindowsUpdatesTest;

namespace Limusic {

class WindowsUpdates final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool managed READ available CONSTANT)
    Q_PROPERTY(QString state MEMBER m_state NOTIFY changed)
    Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
    Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY changed)
    Q_PROPERTY(QString channel READ channel CONSTANT)
    Q_PROPERTY(QString error MEMBER m_error NOTIFY changed)
    Q_PROPERTY(QString downloadUrl READ downloadUrl CONSTANT)
    Q_PROPERTY(qint64 downloaded MEMBER m_downloaded NOTIFY changed)
    Q_PROPERTY(qint64 total MEMBER m_total NOTIFY changed)
    Q_PROPERTY(bool autoUpdate MEMBER m_autoUpdate NOTIFY changed)

public:
    WindowsUpdates();
    ~WindowsUpdates() override;
    bool startup(const InstanceCoordinator &instance);
    bool available() const { return m_enabled; }
    QString currentVersion() const { return m_version.toString(); }
    QString latestVersion() const { return m_latest.toString(); }
    QString channel() const { return QStringLiteral("stable"); }
    QString downloadUrl() const { return {}; }

    Q_INVOKABLE void checkForUpdates();
    Q_INVOKABLE void cancelDownload();
    Q_INVOKABLE void restartToUpdate();
    Q_INVOKABLE void setAutoUpdate(bool enabled);
    Q_INVOKABLE void setChannel(const QString &) {}

signals:
    void changed();
    void noticeRequested(const QString &message);
    void completed();

private:
    friend class ::WindowsUpdatesTest;
    WindowsUpdates(QString root, QVersionNumber version, QNetworkAccessManager *network, bool enabled);
    bool launch(const QVersionNumber &version, const QStringList &arguments, bool checked);
    bool busy() const;
    void finish(const QString &state, const QString &error = {});
    void get(const QUrl &url, bool metadata, bool redirected = false);
    void readChunk(QNetworkReply *reply, bool metadata);
    void selectRelease();
    void stage();

    const QString m_root;
    const QVersionNumber m_version;
    QVersionNumber m_latest;
    QNetworkAccessManager *m_network;
    const bool m_enabled;
    bool m_autoUpdate;
    QString m_state = QStringLiteral("idle");
    QString m_error;
    QByteArray m_json, m_digest;
    QPointer<QNetworkReply> m_reply;
    QTimer m_deadline;
    qint64 m_downloaded = 0, m_total = 0;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    QFile m_file;
    std::shared_ptr<QTemporaryDir> m_stage;
    std::shared_ptr<std::atomic_bool> m_cancel;
};

} // namespace Limusic
