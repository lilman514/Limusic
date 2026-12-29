/* SPDX-License-Identifier: AGPL-3.0-or-later */

#include <memory>
#include <QCoreApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextStream>

bool verifyWelcomeChoices(QQmlEngine &engine, QTextStream &output) {
  QQmlContext context(engine.rootContext());
  QQmlPropertyMap appearance;
  appearance.insert("layoutStyle", "glade");
  appearance.insert("accentStrong", "#95cea9");
  appearance.insert("immersiveBackground", false);
  appearance.insert("animatedArtworkEnabled", true);
  appearance.insert("showBitrate", false);
  context.setContextProperty("OrchardAppearance", &appearance);
  QQmlPropertyMap mix;
  mix.insert("available", true);
  mix.insert("mode", "standard");
  QQmlPropertyMap playback;
  playback.insert("adaptiveMix", QVariant::fromValue(static_cast<QObject *>(&mix)));
  playback.insert("streamQuality", "normal");
  playback.insert("crossfadeEnabled", false);
  playback.insert("djMixes", false);
  playback.insert("djMixesAvailable", true);
  playback.insert("djSessionActive", false);
  for (const auto *key : {"exponentialVolumeEnabled", "gaplessEnabled", "autoplayEnabled", "youtubeHistoryEnabled"})
    playback.insert(key, true);
  context.setContextProperty("OrchardPlayback", &playback);

  QQuickWindow window;
  window.resize(640, 700);
  window.show();
  const auto page = [&](const QString &file) {
    QQmlComponent component(&engine, QUrl("qrc:/qt/qml/Orchard/app/qml/components/welcome/" + file));
    std::unique_ptr<QObject> object(component.create(&context));
    if (auto *item = qobject_cast<QQuickItem *>(object.get())) {
      item->setParentItem(window.contentItem());
      item->setWidth(window.width());
    } else {
      output << component.errorString() << '\n';
    }
    return object;
  };

  const auto layout = page("WelcomeAppearancePage.qml");
  if (!layout) return false;
  auto *glade = layout->findChild<QQuickItem *>("welcomeGlade");
  auto *canopy = layout->findChild<QQuickItem *>("welcomeCanopy");
  if (!glade || !canopy || !glade->property("selected").toBool() || canopy->property("selected").toBool())
    return false;
  QMetaObject::invokeMethod(canopy, "click");
  if (appearance.value("layoutStyle") != "canopy" || !canopy->property("selected").toBool())
    return false;

  const auto sound = page("WelcomePlaybackPage.qml");
  auto *picker = sound ? sound->findChild<QObject *>("welcomeCrossfade") : nullptr;
  if (!picker || picker->property("currentValue") != "off")
    return false;
  QMetaObject::invokeMethod(picker, "picked", Q_ARG(QVariant, QVariant("adaptive")));
  if (!playback.value("crossfadeEnabled").toBool() || mix.value("mode") != "adaptive")
    return false;
  QMetaObject::invokeMethod(picker, "picked", Q_ARG(QVariant, QVariant("dj")));
  if (!playback.value("djMixes").toBool() || picker->property("currentValue") != "dj") return false;
  playback.insert("djSessionActive", true);
  QMetaObject::invokeMethod(picker, "picked", Q_ARG(QVariant, QVariant("off")));
  if (!playback.value("djMixes").toBool() || picker->property("enabled").toBool()) return false;
  playback.insert("djSessionActive", false);
  QMetaObject::invokeMethod(picker, "picked", Q_ARG(QVariant, QVariant("standard")));
  if (mix.value("mode") != "standard" || picker->property("currentValue") != "standard"
      || playback.value("djMixes").toBool()) return false;
  playback.insert("djMixesAvailable", false);
  mix.insert("available", false);
  for (const auto *mode : {"dj", "adaptive"}) {
    QMetaObject::invokeMethod(picker, "picked", Q_ARG(QVariant, QVariant(mode)));
    if (picker->property("currentValue") != "standard" || playback.value("djMixes").toBool()) return false;
  }
  QMetaObject::invokeMethod(picker, "picked", Q_ARG(QVariant, QVariant("off")));
  return !playback.value("crossfadeEnabled").toBool() && picker->property("currentValue") == "off";
}
