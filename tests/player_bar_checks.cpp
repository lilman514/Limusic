// SPDX-License-Identifier: AGPL-3.0-or-later
#include <QColor>
#include <QDir>
#include <QEventLoop>
#include <QImage>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <memory>

namespace {
void settleBar(int ms = 220) {
  QEventLoop loop;
  QTimer::singleShot(ms, &loop, &QEventLoop::quit);
  loop.exec();
}

// Repeater delegates can have a visual parent without a QObject parent.
QQuickItem *visualChild(QQuickItem *parent, const QString &name) {
  for (auto *item : parent->childItems()) {
    if (item->objectName() == name) return item;
    if (auto *found = visualChild(item, name)) return found;
  }
  return nullptr;
}

QObject *part(QObject *item, const char *property) {
  return item ? item->property(property).value<QObject *>() : nullptr;
}
}

bool verifyPlayerBarColors(QQmlEngine &engine, QTextStream &out) {
  QQuickWindow window;
  window.resize(1160, 300);
  window.setColor(QColor("#14171c"));
  QQmlPropertyMap appearance;
  appearance.insert("layoutStyle", "glade");
  appearance.insert("accent", QColor("#a5c987"));
  appearance.insert("artworkAccent", QColor(Qt::transparent));
  appearance.insert("popupColor", QColor("#14171c"));
  appearance.insert("popupTranslucency", 0.2);
  appearance.insert("showBitrate", false);
  appearance.insert("animatedArtworkEnabled", true);
  QQmlContext context(engine.rootContext());
  context.setContextProperty("OrchardAppearance", &appearance);
  QQmlComponent flags(&engine);
  flags.setData("import QtQuick\nQtObject { property int revision: -1; function probability(id) { return 0 } }", QUrl());
  std::unique_ptr<QObject> slop(flags.create());
  if (!slop) return false;
  const QVariantMap state{
      {"track", QVariantMap{{"id","local:test"}, {"title","Player colors"}, {"artist","Limusic"}}},
      {"transitionTrack", QVariantMap{}}, {"slop", QVariant::fromValue(slop.get())},
      {"volume", 0.6}, {"homeSource", "local"}, {"playing", true}, {"loading", false},
      {"duration", 180}, {"displayDuration", 180}, {"displayPosition", 99}, {"errorMessage", ""},
      {"canGoNext", true}, {"canGoPrevious", true}, {"shuffleEnabled", true}, {"repeatMode", "all"},
      {"crossfadeActive", false}, {"crossfadeProgress", 0.0}, {"djMixes", true}, {"djSessionActive", false},
      {"djMixesAvailable", true}, {"mixLabel", "Ready"}, {"renderedMix", false}, {"adaptiveMix", QVariantMap{}},
      {"nonMusicSkipMode", "off"}, {"nonMusicSegment", QVariantMap{}}, {"currentLiked", true},
      {"likeKnown", true}, {"likeBusy", false}, {"isSignedIn", true}, {"offline", false},
      {"available", false}, {"online", false}, {"message", ""}, {"controlling", false},
      {"controllers", QVariantList{}}, {"devices", QVariantList{}}, {"role", ""}, {"idle", false}};
  for (const auto *name : {"OrchardPlayback", "OrchardHome", "OrchardConnect", "OrchardLibrary",
                           "OrchardAuth", "OrchardMusicVideo", "OrchardNetwork", "OrchardWindowState"})
    context.setContextProperty(name, state);
  QQmlComponent component(&engine);
  component.setData(R"(
    import QtQuick
    import "components/player"
    Item {
      width: 1160; height: 300
      Rectangle { id: scene; anchors.fill: parent; color: "#14171c" }
      PlayerBar {
        objectName: "testPlayerBar"
        width: 1120; height: implicitHeight; x: 20; y: canopy ? 16 : 220
        backdrop: scene
        queueOpen: true
      }
    }
  )", QUrl("qrc:/qt/qml/Orchard/app/qml/PlayerBarTest.qml"));
  std::unique_ptr<QObject> root(component.create(&context));
  if (!root) { out << component.errorString(); return false; }
  qobject_cast<QQuickItem *>(root.get())->setParentItem(window.contentItem());
  window.show();
  settleBar(750); // Let the 600 ms still palette animation settle.
  auto *bar = root->findChild<QQuickItem *>("testPlayerBar");
  if (!bar) return false;
  const auto still = bar->property("stillAccent").value<QColor>();
  const auto global = appearance.value("artworkAccent");
  const auto find = [&](const QString &name) { return bar->findChild<QObject *>(name); };
  const auto matches = [&](QObject *item, const char *property, QColor target, const char *label) {
    const QColor actual = item ? item->property(property).value<QColor>() : QColor();
    if (actual.isValid() && actual.rgba() == target.rgba()) return true;
    out << "Player bar " << label << " expected " << target.name()
        << ", got " << (actual.isValid() ? actual.name() : QStringLiteral("missing")) << '\n';
    return false;
  };
  const auto check = [&](QColor color, bool live) {
    bar->setProperty("motionAccent", live ? color : QColor(Qt::transparent));
    settleBar();
    auto *play = visualChild(bar, "barPlay");
    auto *symbol = part(play, "contentItem");
    if (bar->property("motionActive").toBool() != live || appearance.value("artworkAccent") != global ||
        !matches(bar, "accentColor", color, "accent") ||
        !matches(bar, "stillAccent", still, "still palette") ||
        !matches(find("barProgressFill"), "baseColor", color, "progress fill") ||
        !matches(part(find("barProgress"), "handle"), "color", color, "seek handle") ||
        !matches(find("barVolumeFill"), "color", color, "volume fill") ||
        !matches(part(find("barVolume"), "handle"), "color", color, "volume handle") ||
        !matches(find("barAutoMix"), "color", color, "Auto Mix") ||
        !matches(part(find("barQueue"), "contentItem"), "color", color, "queue") ||
        !matches(part(play, "background"), "color", color, "play background") ||
        !matches(symbol, "color", bar->property("playIconColor").value<QColor>(), "play icon"))
      return false;
    return !live || matches(symbol, "color", color.lightnessF() > .5 ? QColor("#121212") : QColor(Qt::white),
                            "play contrast");
  };
  const QColor blue("#6cb4f9"), orange("#f6a664");
  if (!check(blue, true) || !check(QColor("#08213a"), true) || !check(orange, true)) return false;
  const auto folder = qEnvironmentVariable("LIMUSIC_DJ_PREVIEW_DIR");
  if (!folder.isEmpty() && !window.grabWindow().save(QDir(folder).filePath("bar-glade.png"))) return false;
  appearance.insert("layoutStyle", "canopy");
  auto *popup = find("barVolumePopup");
  if (!bar->property("canopy").toBool() || !popup || !QMetaObject::invokeMethod(popup, "open")) return false;
  auto *content = part(popup, "contentItem");
  auto *slider = content ? content->findChild<QObject *>("barPopupSlider") : nullptr;
  for (const auto &color : {blue, orange}) {
    if (!check(color, true) || !popup->property("visible").toBool() ||
        !matches(part(slider, "handle"), "color", color, "popup volume handle") ||
        !matches(part(popup, "background"), "accent", color, "popup surface")) return false;
    if (color == blue && !folder.isEmpty() && !window.grabWindow().save(QDir(folder).filePath("bar-canopy.png")))
      return false;
  }
  QMetaObject::invokeMethod(popup, "close");
  return check(still, false);
}
