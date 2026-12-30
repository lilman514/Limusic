// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <QDir>

static bool verifyStartupUpdate(QQmlEngine &engine, QTextStream &output) {
  QQmlContext context(engine.rootContext());
  QQmlComponent stub(&engine);
  stub.setData(R"(import QtQuick
    QtObject {
      property string state: "checking"
      property string latestVersion: "1.2.0"
      property string currentVersion: "1.1.7"
      property int downloaded: 66060288
      property int total: 104857600
      property int skips: 0
      function cancelDownload() { ++skips }
    })", QUrl());
  std::unique_ptr<QObject> updates(stub.create());
  if (!updates) return false;
  context.setContextProperty("OrchardUpdates", updates.get());
  QQmlComponent startup(&engine, QUrl("qrc:/qt/qml/Orchard/app/qml/StartupUpdate.qml"));
  std::unique_ptr<QObject> root(startup.createWithInitialProperties({{"visible",false}}, &context));
  auto *window = qobject_cast<QQuickWindow *>(root.get());
  if (!window) {
    output << startup.errorString();
    return false;
  }
  window->setFlags(window->flags() | Qt::Tool | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
  window->setPosition(-7200, -7200);
  window->show();
  auto *skip = window->findChild<QQuickItem *>("startupSkip");
  auto *bar = window->findChild<QQuickItem *>("startupProgress");
  if (!skip || !bar || !window->property("canSkip").toBool()) return false;
  const auto folder = qEnvironmentVariable("LIMUSIC_DJ_PREVIEW_DIR");
  int count = 0;
  for (const auto *state : {"checking", "downloading", "staging"}) {
    updates->setProperty("state", state);
    QEventLoop settle;
    QTimer::singleShot(120, &settle, &QEventLoop::quit);
    settle.exec();
    auto shot = window->grabWindow();
    if (shot.isNull() || !skip->isVisible() || !skip->isEnabled() || bar->width() <= 0) return false;
    if (!folder.isEmpty() && !shot.save(QDir(folder).filePath(QString("update-%1.png").arg(state)))) return false;
    if (!QMetaObject::invokeMethod(skip, "clicked") || updates->property("skips").toInt() != ++count) return false;
    const auto expected = QString(state) == "downloading" ? .63 : 0.;
    if (window->property("fraction").toDouble() != expected) return false;
  }
  if (window->close() || updates->property("skips").toInt() != 4) return false;
  window->hide();
  output << "Player update window: progress, skip and close passed.\n";
  return true;
}
