// SPDX-License-Identifier: AGPL-3.0-or-later
#include "windows_updates.h"
#include "windows_package.h"
#include "windows_shortcuts.h"
#include "instance_coordinator.h"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QSettings>
#include <QWindow>

namespace Limusic {
namespace {
void configureStems(const QString &root, const QVersionNumber &version) {
    const auto app = QCoreApplication::applicationDirPath();
    const auto valid = [](const QString &path) {
        return QDir::isAbsolutePath(path) && QFileInfo(path + "/separate.py").isFile() &&
               QFileInfo(path + "/env/Scripts/python.exe").isFile() && QFileInfo(path + "/umxhq").isDir();
    };
    QSettings settings;
    const auto key = QStringLiteral("updates/localStemDirectory");
    const QString models = app + "/dj-stems";
    if (valid(models)) {
        if (QFileInfo(app) == QFileInfo(Packages::directory(root, version)))
            settings.setValue(key, QFileInfo(models).canonicalFilePath());
        return;
    }
    if (qEnvironmentVariableIsSet("LIMUSIC_STEMS_DIR")) return;
    const QString saved = settings.value(key).toString();
    if (valid(saved)) qputenv("LIMUSIC_STEMS_DIR", saved.toUtf8());
}
}

bool WindowsUpdates::launch(const QVersionNumber &version, const QStringList &arguments, bool checked) {
    if (version <= m_version) return false;
    const QString folder = Packages::directory(m_root, version);
    QProcess child;
    child.setProgram(folder + "/Limusic.exe");
    child.setWorkingDirectory(folder);
    child.setArguments(arguments);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LIMUSIC_HANDOFF", (checked ? "checked-" : "forward-") + version.toString());
    if (QFileInfo(env.value("ORCHARD_FFMPEG")) == QFileInfo(QCoreApplication::applicationDirPath() + "/ffmpeg.exe"))
        env.remove("ORCHARD_FFMPEG");
    child.setProcessEnvironment(env);
    return child.startDetached();
}

void WindowsUpdates::restartToUpdate() {
    if (m_state != "ready") return;
    if (launch(Packages::latest(m_root), {}, true))
        QCoreApplication::quit();
    else
        finish("error", tr("Couldn’t start the new player. Your current player is still open."));
}

bool WindowsUpdates::startup(const InstanceCoordinator &instance) {
    const QString handoff = qEnvironmentVariable("LIMUSIC_HANDOFF");
    qunsetenv("LIMUSIC_HANDOFF");
    if (!m_enabled) return false;
    configureStems(m_root, m_version);
    Shortcuts::sync(m_root);

    const auto arguments = [&instance] {
        auto args = QCoreApplication::arguments().mid(1);
        // Include links sent to this instance while the startup check was open.
        args.removeIf([](const QString &arg) { return arg.contains("://"); });
        return args + instance.pendingLinks();
    };
    // Shortcuts to an older version keep working even without a network connection.
    const auto installed = Packages::latest(m_root);
    if (installed > m_version) return launch(installed, arguments(), false);
    if (!m_autoUpdate || handoff == "checked-" + currentVersion()) return false;

    const bool quitOnClose = QApplication::quitOnLastWindowClosed();
    QApplication::setQuitOnLastWindowClosed(false);
    QEventLoop wait;
    std::unique_ptr<QQmlApplicationEngine> splash;
    QTimer delay;
    delay.setSingleShot(true);
    const auto showProgress = [&] {
        if (!busy() || splash) return;
        splash = std::make_unique<QQmlApplicationEngine>();
        splash->rootContext()->setContextProperty("OrchardUpdates", this);
        splash->load(QUrl("qrc:/qt/qml/Orchard/app/qml/StartupUpdate.qml"));
        if (splash->rootObjects().isEmpty()) cancelDownload();
    };
    connect(&delay, &QTimer::timeout, &wait, showProgress);
    connect(this, &WindowsUpdates::changed, &wait, [&] {
        if (m_state == "downloading") showProgress();
    });
    connect(this, &WindowsUpdates::completed, &wait, &QEventLoop::quit);
    delay.start(450);
    checkForUpdates();
    if (busy()) wait.exec();
    delay.stop();
    splash.reset();
    QApplication::setQuitOnLastWindowClosed(quitOnClose);
    if (m_state != "ready") return false;
    if (launch(m_latest, arguments(), true)) return true;
    finish("error", tr("Couldn’t start the new player. Try again from Settings."));
    return false;
}
} // namespace Limusic
