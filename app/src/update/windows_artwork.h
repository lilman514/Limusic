// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "windows_shortcuts.h"
#include "taskbar_reveal.h"

#include <QEvent>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QSaveFile>
#include <QPlatformSurfaceEvent>
#include <QTimer>
#include <QWindow>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>

namespace Limusic::Shortcuts {
inline bool writeIcon(const QString &path, const QImage &image) {
    if (image.isNull() || QFileInfo(path).isSymLink()) return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && image.save(&file, "ICO") && file.commit();
}

enum class Publication { Failed, Primary, Both };

inline Publication updateImage(const QString &path, const QString &alternate,
                               const QImage &image, const QStringList &links) {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto done = qScopeGuard([&] { if (SUCCEEDED(init)) CoUninitialize(); });
    if (!writeIcon(path, image)) return Publication::Failed;
    const bool both = writeIcon(alternate, image);
    const auto notify = [](const QString &source, const QStringList &paths) {
        const auto icon = QDir::toNativeSeparators(source).toStdWString();
        QList<int> indices;
        for (const auto &file : paths) {
            SHFILEINFOW info{};
            const auto name = QDir::toNativeSeparators(file).toStdWString();
            if (SHGetFileInfoW(name.c_str(), 0, &info, sizeof(info), SHGFI_SYSICONINDEX)
                && info.iIcon > 0 && !indices.contains(info.iIcon)) {
                indices.append(info.iIcon);
                SHUpdateImageW(icon.c_str(), 0, 0, info.iIcon);
            }
            SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, name.c_str(), nullptr);
        }
    };
    notify(path, links + QStringList{path});
    if (both) notify(alternate, {alternate});
    return both ? Publication::Both : Publication::Primary;
}

// Set the relaunch metadata before the window ID. Explorer can query the
// group icon independently of both the window and the pinned shortcut.
class WindowIdentity {
public:
    bool attach(HWND window, const QString &icon) {
        clear();
        if (!window || FAILED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(&m_properties)))) return false;
        const auto player = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        if (set(PKEY_AppUserModel_RelaunchCommand, '"' + player + '"') &&
            set(PKEY_AppUserModel_RelaunchDisplayNameResource, '@' + player + ",-101") &&
            refresh(icon)) return true;
        clear();
        return false;
    }

    bool attached() const { return m_properties != nullptr; }

    bool refresh(const QString &path) {
        // Setting the ID last is the Shell's refresh notification, even for the same group.
        return m_properties &&
               set(PKEY_AppUserModel_RelaunchIconResource, QDir::toNativeSeparators(path) + ",0") &&
               set(PKEY_AppUserModel_ID, QString::fromWCharArray(windowsId));
    }

    void clear() {
        if (!m_properties) return;
        PROPVARIANT empty{};
        for (const auto key : {PKEY_AppUserModel_ID, PKEY_AppUserModel_RelaunchIconResource,
                               PKEY_AppUserModel_RelaunchDisplayNameResource, PKEY_AppUserModel_RelaunchCommand})
            m_properties->SetValue(key, empty);
        m_properties.Reset();
    }

private:
    bool set(REFPROPERTYKEY key, const QString &value) {
        PROPVARIANT data{};
        data.vt = VT_LPWSTR;
        data.pwszVal = const_cast<wchar_t *>(reinterpret_cast<const wchar_t *>(value.utf16()));
        return SUCCEEDED(m_properties->SetValue(key, data));
    }

    ComPtr<IPropertyStore> m_properties;
};

// Keep shortcut paths fixed. Alternate the group resource so cached pixels
// from a prior track cannot mask a subsequent change to the same file name.
class TaskbarArtwork final : public QObject {
public:
    static void attach(QWindow *window) {
        const auto root = Packages::root();
        const auto version = QVersionNumber::fromString(QCoreApplication::applicationVersion());
        if (QFileInfo(QCoreApplication::applicationDirPath()) != QFileInfo(Packages::directory(root, version)))
            return;
        const auto path = QDir(root).filePath("Limusic-live.ico");
        const auto original = tile(QGuiApplication::windowIcon());
        if (!writeIcon(path, original)) return;
        const auto managed = sync(root, path);
        new TaskbarArtwork(window, path, original, managed);
    }

    static QImage tile(const QIcon &icon) {
        return icon.pixmap(QSize(48,48), 1.).toImage().convertToFormat(QImage::Format_ARGB32);
    }

    static bool different(const QImage &a, const QImage &b) {
        if (a.isNull() || b.isNull() || a.size() != b.size()) return true;
        // The ink never changes. Sample across the tile, including its margins.
        for (int y=3; y<a.height(); y+=6) {
            for (int x=3; x<a.width(); x+=6) {
                const auto p = a.pixelColor(x,y), q = b.pixelColor(x,y);
                if (std::max({std::abs(p.red()-q.red()), std::abs(p.green()-q.green()),
                              std::abs(p.blue()-q.blue())}) >= 8) return true;
            }
        }
        return false;
    }

    TaskbarArtwork(QWindow *window, const QString &path, const QImage &original, const QStringList &links = {})
        : QObject(window), m_path(path), m_frame(path + ".frame.ico"), m_links(links), m_original(original) {
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this] { publish(); });
        m_reveal.setInterval(400);
        connect(&m_reveal, &QTimer::timeout, this, [this] {
            if (!m_busy && m_replay.ready(taskbarVisible())) {
                m_reveal.stop();
                refreshGroup();
            }
        });
        connect(&m_job, &QFutureWatcher<Publication>::finished, this, [this] {
            m_busy = false;
            if (m_closed) return;
            const auto result = m_job.result();
            if (result != Publication::Failed) {
                m_failures = 0;
                m_written = m_active;
                m_both = result == Publication::Both;
                refreshGroup();
                if (m_identity.attached()) {
                    m_replay.arm();
                    if (!m_reveal.isActive()) m_reveal.start();
                }
            } else if (++m_failures <= 3 && !m_timer.isActive()) {
                m_timer.start(500 * m_failures);
            }
            if (m_pending != m_active && !m_timer.isActive()) publish();
        });
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { reset(); });
        if (QGuiApplication::platformName() == "windows")
            m_identity.attach(reinterpret_cast<HWND>(window->winId()), m_path);
        window->installEventFilter(this);
        queue(window->icon());
    }

    ~TaskbarArtwork() override { reset(); }

private:
    bool eventFilter(QObject *source, QEvent *event) override {
        auto *window = static_cast<QWindow *>(source);
        if (event->type() == QEvent::WindowIconChange) queue(window->icon());
        if (!m_closed && event->type() == QEvent::PlatformSurface && QGuiApplication::platformName() == "windows") {
            const auto *surface = static_cast<QPlatformSurfaceEvent *>(event);
            if (surface->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
                m_identity.clear();
            else
                m_identity.attach(reinterpret_cast<HWND>(window->winId()), m_path);
        }
        return false;
    }

    void queue(const QIcon &icon) {
        if (m_closed) return;
        m_pending = tile(icon);
        if (!m_timer.isActive()) m_timer.start(350);
    }

    void refreshGroup() {
        const bool next = m_both && !m_alternate;
        if (m_identity.refresh(next ? m_frame : m_path)) m_alternate = next;
    }

    void publish() {
        if (m_closed || m_busy || m_pending.isNull() || !different(m_written, m_pending)) return;
        m_active = m_pending;
        m_busy = true;
        m_job.setFuture(QtConcurrent::run(updateImage, m_path, m_frame, m_active, m_links));
    }

    void reset() {
        if (m_closed) return;
        m_closed = true;
        m_identity.clear();
        m_timer.stop();
        m_reveal.stop();
        m_job.waitForFinished();
        if (m_active != m_original || m_written != m_original) updateImage(m_path, m_frame, m_original, m_links);
    }

    WindowIdentity m_identity;
    QString m_path, m_frame;
    QStringList m_links;
    QImage m_original, m_written, m_pending, m_active;
    QTimer m_timer, m_reveal;
    RevealRetry m_replay;
    QFutureWatcher<Publication> m_job;
    int m_failures = 0;
    bool m_both = false, m_alternate = false;
    bool m_closed = false, m_busy = false;
};
} // namespace Limusic::Shortcuts
