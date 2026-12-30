// SPDX-License-Identifier: AGPL-3.0-or-later
#include "app_icon.h"
#include <QColor>
#include <QTemporaryDir>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QMediaPlayer>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <QVideoFrame>
#include <QVideoSink>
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
  const auto loop = qEnvironmentVariable("LIMUSIC_TEST_COVER");
  if (!loop.isEmpty()) {
    // A native surface keeps the video texture alive across repeated frame captures.
    window.setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus
                    | Qt::WindowTransparentForInput | Qt::WindowStaysOnBottomHint);
    window.setOpacity(.01);
    window.setPosition(40, 40);
  }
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
  appearance.insert({{"backgroundQuality", "medium"}, {"immersiveBackground", false},
                     {"speed", 1}, {"intensity", 1}, {"saturation", 1}, {"brightness", 0}});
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
      {"controllers", QVariantList{}}, {"devices", QVariantList{}}, {"role", ""}, {"idle", false},
      {"artworkIdle", false}, {"backgroundIdle", false}};
  QQmlPropertyMap playback;
  for (auto it = state.cbegin(); it != state.cend(); ++it) playback.insert(it.key(), it.value());
  playback.insert("animatedArtworkUrl", "");
  context.setContextProperty("OrchardPlayback", &playback);
  QQmlComponent cache(&engine);
  cache.setData(R"(
    import QtQuick
    QtObject {
      signal ready(string remote, string local)
      signal failed(string remote, bool permanent)
      function localUrl(url) { return url }
      function cachedUrl(url) { return url }
    })", QUrl());
  std::unique_ptr<QObject> videos(cache.create());
  if (!videos) return false;
  context.setContextProperty("OrchardArtworkVideos", videos.get());
  for (const auto *name : {"OrchardHome", "OrchardConnect", "OrchardLibrary",
                           "OrchardAuth", "OrchardMusicVideo", "OrchardNetwork", "OrchardWindowState"})
    context.setContextProperty(name, state);
  QQmlComponent component(&engine);
  component.setData(R"(
    import QtQuick
    import Orchard as Limusic
    import "components/player"
    import "components/home"
    Item {
      width: 1160; height: 300
      property bool showingQueue: false
      property real reveal: 0
      property Item testFrame: null
      property color sample: "transparent"
      property bool simulated: true
      Limusic.ArtworkLogo {
        objectName: "logoTest"
        x: 40; y: 110; z: 1
        width: 72; height: 72
        tint: bar.logoAccent
      }
      Rectangle {
        id: scene
        visible: parent.reveal < 1
        anchors.fill: parent
        color: "#14171c"
        layer.enabled: true
        PlaybackBackdrop {
          id: backdropArt
          anchors.fill: parent
          playerVisible: true
          queueArtworkTarget: parent.parent.showingQueue ? queueCover : null
          fullscreenArtworkTarget: largeCover.visible ? largeCover : null
        }
      }
      FullscreenBackdrop {
        id: largeBackdrop
        objectName: "largeBackdrop"
        visible: largeCover.visible
        anchors.fill: largeCover
        playing: visible && OrchardPlayback.playing
        warpRunning: playing
        thumbnail: OrchardPlayback.track.thumbnail || ""
        motionSink: visible ? backdropArt.trackArtwork?.frameSink ?? null : null
        sharedBackdrop: motionSink && backdropArt.trackAccent.a ? backdropArt : null
      }
      CoverGlow {
        objectName: "liveGlow"
        anchors.fill: largeCover
        visible: largeCover.visible
        playing: OrchardPlayback.playing
        reactive: true
        pulse: 1
        thumbnail: largeBackdrop.thumbnail
        motionAccent: largeBackdrop.motionAccent
      }
      Item {
        id: largeCover
        objectName: "fullscreenTestCover"
        readonly property real radius: 18
        visible: parent.reveal > 0
        x: 490; y: 24; width: 184; height: 184
      }
      Item {
        id: queueCover
        objectName: "queueTestCover"
        readonly property real radius: 12
        x: 300; y: 100; width: 96; height: 96
      }
      PlayerBar {
        id: bar
        objectName: "testPlayerBar"
        visible: scene.visible
        coverInFlight: largeCover.visible
        motionAccent: parent.simulated ? parent.sample : backdropArt.trackAccent
        motionCover: parent.testFrame || backdropArt.trackArtwork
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
  window.grabWindow();
  settleBar(loop.isEmpty() ? 750 : 1400); // Allow the first native frame and still palette animation to settle.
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
  auto *logo = root->findChild<QQuickItem *>("logoTest");
  if (!logo) return false;
  const auto logoSample = [&] {
    return window.grabWindow().pixelColor((logo->mapToScene({56, 44}) * window.devicePixelRatio()).toPoint());
  };
  const auto original = logoSample();
  if (!(original.green() > original.red() + 50 && original.green() > original.blue() + 40)) return false;
  const auto check = [&](QColor color, bool live) {
    root->setProperty("sample", live ? color : QColor(Qt::transparent));
    settleBar();
    auto *play = visualChild(bar, "barPlay");
    auto *symbol = part(play, "contentItem");
    if (bar->property("motionActive").toBool() != live || appearance.value("artworkAccent") != global ||
        !matches(bar, "accentColor", color, "accent") ||
        !matches(logo, "tint", live ? color : QColor(Qt::transparent), "logo") ||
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
  if (!check(blue, true) || logoSample().blue() < logoSample().red() + 60 ||
      !check(QColor("#08213a"), true) || !check(orange, true) || logoSample().red() < logoSample().blue() + 60)
    return false;
  for (const auto &tint : {blue, orange, QColor("#08213a"), QColor("#fefefe"), QColor("#111111")}) {
    const QImage icon = appIcon(tint).pixmap(128).toImage();
    const QColor mark = icon.pixelColor(34, 57), tile = icon.pixelColor(100, 80);
    if (icon.pixelColor(0, 0).alpha() || mark != QColor("#102322") ||
        tile.alpha() != 255 || qGray(tile.rgb()) <= qGray(mark.rgb()) + 60) return false;
  }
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
  if (!check(still, false) || logoSample() != original) return false;
  QTemporaryDir dir;
  QImage stillCover(64, 64, QImage::Format_RGB32);
  stillCover.fill(QColor("#2266dd"));
  const auto file = dir.filePath("blue.png");
  if (!dir.isValid() || !stillCover.save(file)) return false;
  playback.insert("track", QVariantMap{{"id", "local:test"}, {"thumbnail", QUrl::fromLocalFile(file).toString()}});
  for (int i = 0; i < 30 && !bar->property("logoAccent").value<QColor>().alpha(); ++i) settleBar(50);
  settleBar(700);
  const auto blueCover = bar->property("accentColor").value<QColor>();
  if (!matches(logo, "tint", blueCover, "still logo") || blueCover.blue() < blueCover.red() + 30) return false;
  root->setProperty("sample", orange);
  playback.insert("crossfadeActive", true);
  playback.insert("crossfadeProgress", .075);
  if (!matches(logo, "tint", bar->property("accentColor").value<QColor>(), "fading logo")) return false;
  playback.insert("crossfadeProgress", .16);
  if (!matches(logo, "tint", blueCover, "release logo")) return false;
  playback.insert("crossfadeActive", false);
  root->setProperty("simulated", false);
  out << "Logo still " << blueCover.name() << ", contrast and crossfade passed.\n";
  auto *frame = find("barCoverFrame");
  auto *mask = qobject_cast<QQuickItem *>(find("barCoverMask"));
  const auto source = [&] { return part(frame, "sourceItem"); };
  const auto fail = [&](const char *what) {
    out << "Player artwork check failed at " << what << '\n';
    return false;
  };
  if (!frame || !mask || source() || mask->isVisible()) return fail("still cover");
  QQuickItem testFrame(window.contentItem());
  testFrame.setSize({96, 96});
  root->setProperty("testFrame", QVariant::fromValue(&testFrame));
  if (source() != &testFrame || !mask->isVisible() || mask->property("radius").toDouble() != 6) return fail("Canopy crop");
  playback.insert("crossfadeActive", true);
  playback.insert("crossfadeProgress", .075);
  if (!qFuzzyCompare(mask->opacity(), .5)) return fail("half fade");
  playback.insert("crossfadeProgress", .16);
  if (source() || mask->isVisible()) return fail("end fade");
  playback.insert("crossfadeActive", false);
  root->setProperty("reveal", .5);
  if (source()) return fail("cover in flight");
  root->setProperty("reveal", 0.);
  appearance.insert("layoutStyle", "glade");
  settleBar();
  window.grabWindow(); // Force layout even when the native test window is off screen.
  if (source() != &testFrame || mask->property("radius").toDouble() != 22) return fail("Glade crop");
  root->setProperty("testFrame", QVariant::fromValue<QQuickItem *>(nullptr));
  if (source()) return fail("frame removal");
  if (loop.isEmpty()) return true;

  playback.insert("animatedArtworkUrl", QUrl::fromLocalFile(loop).toString());
  for (int i = 0; i < 50 && !source(); ++i) settleBar(100);
  auto *cover = qobject_cast<QQuickItem *>(source());
  if (!cover || cover->width() != cover->height() || !mask->isVisible()) return fail("video frame");
  auto *queue = root->findChild<QQuickItem *>("queueTestCover");
  const auto pixels = [&](QQuickItem *item, const QImage &shot) {
    const auto box = item->mapRectToScene(item->boundingRect());
    const auto dpr = window.devicePixelRatio();
    const QRect area((box.center() * dpr).toPoint() - QPoint(8, 8), QSize(16, 16));
    return shot.copy(area);
  };
  settleBar(250);
  const auto start = pixels(mask, window.grabWindow());
  for (int i = 0; i < 30 && !bar->property("motionActive").toBool(); ++i) settleBar(100);
  if (!bar->property("motionActive").toBool()) return fail("live tint");
  const QColor firstTint = logoSample();
  bool changed = false;
  for (int i = 0; i < 55 && !changed; ++i) {
    settleBar(200);
    changed = pixels(mask, window.grabWindow()) != start;
  }
  if (!changed) { out << "Player thumbnail stayed still.\n"; return false; }
  const auto moved = [&] {
    const auto t = logoSample();
    return qAbs(t.red()-firstTint.red()) + qAbs(t.green()-firstTint.green()) + qAbs(t.blue()-firstTint.blue()) > 24;
  };
  for (int i = 0; i < 60 && !moved(); ++i) settleBar(200);
  if (!moved()) { out << "Logo stayed still.\n"; return false; }
  out << "Animated logo " << firstTint.name() << " to " << logoSample().name() << '\n';
  playback.insert("playing", false);
  settleBar(350);
  const auto pausedWindow = window.grabWindow();
  if (!folder.isEmpty()) pausedWindow.save(QDir(folder).filePath("paused-mini.png"));
  const auto paused = pixels(mask, pausedWindow);
  const auto held = logoSample();
  settleBar(300);
  const auto heldWindow = window.grabWindow();
  if (!folder.isEmpty()) heldWindow.save(QDir(folder).filePath("paused-held.png"));
  if (pixels(mask, heldWindow) != paused) return fail("paused frame");
  if (logoSample() != held) return fail("paused tint");
  auto *full = root->findChild<QQuickItem *>("fullscreenTestCover");
  QPointer<QVideoSink> sink = qobject_cast<QVideoSink *>(part(cover, "frameSink"));
  auto *decoder = cover->findChild<QMediaPlayer *>();
  auto *light = root->findChild<QQuickItem *>("liveGlow");
  if (!full || !sink || !decoder || !light) return fail("shared decoder");
  const auto durationUs = decoder->duration() * 1000;
  const auto pausedTime = sink->videoFrame().startTime();
  if (pausedTime < 0) return fail("cover timestamp");
  const auto expand = [&](double reveal, int waitMs) {
    const auto tint = bar->property("motionAccent").value<QColor>();
    const bool playing = playback.value("playing").toBool();
    root->setProperty("reveal", reveal);
    if (!tint.alpha() || !matches(bar, "motionAccent", tint, "expansion tint")) return false;
    settleBar(waitMs);
    window.grabWindow();
    if (!sink || part(bar, "motionCover") != cover || part(cover, "frameSink") != sink.data() ||
        !cover->isVisible() || cover->property("shouldPlay").toBool() != playing ||
        !bar->property("motionActive").toBool()) return false;
    if (reveal > 0) {
      if (!matches(light, "motionAccent", bar->property("motionAccent").value<QColor>(), "glow tint")) return false;
      if (source() || !full->isAncestorOf(cover) || cover->size() != full->size()) return false;
    } else if (source() != cover || full->isAncestorOf(cover)) return false;
    return playing || (sink->videoFrame().startTime() == pausedTime && logoSample() == held);
  };
  for (double reveal : {.3, 1., .6, 0.}) {
    if (!expand(reveal, 70)) return fail("paused fullscreen handoff");
    if (reveal == 1.) {
      const auto fullWindow = window.grabWindow();
      if (!folder.isEmpty()) fullWindow.save(QDir(folder).filePath("paused-full.png"));
      const auto pixel = pixels(full, fullWindow).pixelColor(8, 8);
      const auto mini = paused.pixelColor(8, 8);
      out << "Paused fullscreen " << pixel.name() << " mini " << mini.name() << '\n';
      if (qAbs(pixel.red()-mini.red()) + qAbs(pixel.green()-mini.green()) + qAbs(pixel.blue()-mini.blue()) > 70)
        return fail("paused fullscreen pixels");
    }
  }
  if (pixels(mask, window.grabWindow()) != paused) return fail("paused mini cover after closing");
  out << "Held cover frame at " << pausedTime << " us through expansion and return.\n";
  root->setProperty("showingQueue", true);
  playback.insert("playing", true);
  settleBar(450);
  if (!queue || source() != cover || cover->parentItem()->parentItem() != queue) return fail("queue cover");
  QElapsedTimer elapsed;
  elapsed.start();
  const auto initialTime = sink->videoFrame().startTime();
  qint64 advanced = 0;
  for (double reveal : {.25, 1., .8, .2, .65, 1., .35, 0.}) {
    if (!expand(reveal, 65)) return fail("playing fullscreen reversal");
    auto delta = sink->videoFrame().startTime() - initialTime;
    if (delta < 0) delta += durationUs;
    if (delta < advanced || delta > (elapsed.elapsed() + 200) * 1000) return fail("cover time discontinuity");
    advanced = delta;
  }
  if (!advanced || !queue->isAncestorOf(cover)) return fail("queue playback after closing");
  out << "Continuous cover advanced " << advanced << " us in " << elapsed.elapsed() << " ms across reversals.\n";
  for (const auto *layout : {"glade", "canopy"}) {
    appearance.insert("layoutStyle", layout);
    settleBar(250);
    const auto shot = window.grabWindow();
    const auto center = [&](QQuickItem *item) {
      return shot.pixelColor((item->mapToScene(item->boundingRect().center()) * window.devicePixelRatio()).toPoint());
    };
    const auto mini = center(mask), large = center(queue);
    out << layout << " player " << mini.name() << " queue " << large.name() << '\n';
    if (qAbs(mini.red()-large.red()) + qAbs(mini.green()-large.green()) + qAbs(mini.blue()-large.blue()) > 70)
      return fail("queue frame sync");
  }
  root->setProperty("showingQueue", false);
  settleBar();
  if (source() != cover) return fail("return to player");
  appearance.insert("animatedArtworkEnabled", false);
  return !source() && !mask->isVisible() && matches(logo, "tint", blueCover, "motion disabled");
}
