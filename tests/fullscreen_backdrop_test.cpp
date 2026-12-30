#include "appearance/kawarp_background.h"
#include <QFile>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QVideoFrame>
#include <QVideoSink>
#include <cmath>

class FullscreenBackdropTest : public QObject {
  Q_OBJECT
private slots:
  void initTestCase() { qmlRegisterType<KawarpBackground>("Orchard", 1, 0, "KawarpBackground"); }

  void libraryKeepsItsScreenPositionUntilTheCoverLands() {
    QQmlEngine engine;
    QQmlComponent state(&engine);
    state.setData("import QtQuick\nQtObject { signal fullscreenExited() }", QUrl());
    QScopedPointer<QObject> windowState(state.create());
    QVERIFY(windowState);
    engine.rootContext()->setContextProperty("OrchardWindowState", windowState.data());
    QQuickWindow window;
    window.setGeometry(50, 30, 640, 420);
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(ORCHARD_SOURCE_DIR "/app/qml/views/home/FullscreenRestore.qml")));
    QScopedPointer<QObject> root(component.createWithInitialProperties(
        {{"parent", QVariant::fromValue(window.contentItem())}}));
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *library = qobject_cast<QQuickItem *>(root.data());
    QVERIFY(library);
    const QRectF client(50, 30, 640, 420);
    library->setProperty("client", client);
    window.showFullScreen();
    QTRY_VERIFY(library->property("pinned").toBool());
    QCOMPARE(library->size(), client.size());
    QTRY_COMPARE(library->position() + QPointF(window.x(), window.y()), client.topLeft());
    window.showNormal();
    window.resize(720, 460);
    QTRY_VERIFY(!library->property("pinned").toBool());
    QCOMPARE(library->position(), QPointF());
    QTRY_COMPARE(library->size(), QSizeF(window.size()));
  }

  void idleBackdropStopsAndResumesWithoutReplayingTransitions() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QImage art(32, 32, QImage::Format_RGB32);
    art.fill(Qt::red);
    const auto first = directory.filePath("first.png");
    const auto second = directory.filePath("second.png");
    QVERIFY(art.save(first));
    art.fill(Qt::blue);
    QVERIFY(art.save(second));
    KawarpBackground backdrop;
    backdrop.setRunning(true);
    backdrop.setSource(QUrl::fromLocalFile(first));
    QTRY_VERIFY(backdrop.animating());
    backdrop.setThrottled(true);
    QVERIFY(!backdrop.animating());
    backdrop.setFrameRate(60);
    backdrop.setSpeed(0);
    backdrop.setSource({});
    backdrop.setSource(QUrl::fromLocalFile(second));
    QTRY_VERIFY(backdrop.ready());
    QVERIFY(!backdrop.animating());
    backdrop.setThrottled(false);
    QVERIFY(!backdrop.animating());
    backdrop.setSpeed(1);
    QVERIFY(backdrop.animating());
    backdrop.setThrottled(true);
    backdrop.setRunning(false);
    backdrop.setThrottled(false);
    QVERIFY(!backdrop.animating());
  }

  void followsLiveCoverAcrossLoopSeekPauseAndSourceChanges() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("still.png");
    QImage image(96, 96, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(path));
    QQuickItem host;
    KawarpBackground backdrop(&host);
    backdrop.setRunning(true);
    backdrop.setSource(QUrl::fromLocalFile(path));
    QTRY_VERIFY(backdrop.ready());
    const auto still = backdrop.m_next;
    const auto push = [&](QVideoSink &sink, Qt::GlobalColor color, qint64 timestamp) {
      image.fill(color);
      QVideoFrame frame(image);
      frame.setStartTime(timestamp);
      sink.setVideoFrame(frame);
    };
    QVideoSink sink;
    push(sink, Qt::green, 0);
    backdrop.setMotionSink(&sink);
    QTRY_VERIFY(backdrop.m_live && backdrop.m_next.pixelColor(64, 64).green() > 160);
    QCOMPARE(backdrop.m_previous, still);
    const auto green = backdrop.m_next;
    const QColor greenAccent = backdrop.motionAccent();
    QVERIFY(greenAccent.green() > greenAccent.red() + 60 && greenAccent.green() > greenAccent.blue() + 60);
    QTRY_VERIFY(backdrop.m_blend > 0 && backdrop.m_blend < 1);
    push(sink, Qt::blue, 7000000);
    QTRY_VERIFY(backdrop.m_next.pixelColor(64, 64).blue() > 160);
    const auto blue = backdrop.m_next;
    const QColor blueAccent = backdrop.motionAccent();
    QVERIFY(blueAccent.blue() > blueAccent.red() + 60 && blueAccent.blue() > blueAccent.green() + 60);
    QVERIFY(backdrop.m_previous != blue);
    push(sink, Qt::green, 0);
    QTRY_COMPARE_WITH_TIMEOUT(backdrop.m_next, green, 2000);

    QCOMPARE(backdrop.motionAccent(), greenAccent);
    backdrop.setRunning(false);
    push(sink, Qt::blue, 200000);
    QVERIFY(!backdrop.m_sampleTimer.isActive());
    backdrop.setRunning(true);
    QTRY_COMPARE_WITH_TIMEOUT(backdrop.m_next, blue, 2000);
    backdrop.setVisible(false);
    QVERIFY(!backdrop.m_sampleTimer.isActive());
    push(sink, Qt::green, 600000);
    backdrop.setVisible(true);
    QVERIFY(backdrop.m_sampleTimer.isActive());
    QTRY_COMPARE_WITH_TIMEOUT(backdrop.m_next, green, 2000);
    backdrop.setThrottled(true);
    QVERIFY(!backdrop.m_sampleTimer.isActive());
    backdrop.setWatchAccent(true);
    push(sink, Qt::blue, 900000);
    QTRY_COMPARE_WITH_TIMEOUT(backdrop.motionAccent(), blueAccent, 2000);
    QCOMPARE(backdrop.m_next, green);
    backdrop.setThrottled(false);
    QTRY_COMPARE_WITH_TIMEOUT(backdrop.m_next, blue, 2000);
    backdrop.setWatchAccent(false);

    push(sink, Qt::blue, 1000000);
    backdrop.sampleMotion();
    backdrop.setMotionSink(nullptr);
    QTRY_VERIFY(!backdrop.m_busy);
    QCOMPARE(backdrop.motionAccent().alpha(), 0);
    QCOMPARE(backdrop.m_next, still);
    {
      QVideoSink other;
      push(other, Qt::blue, 600000);
      backdrop.setMotionSink(&other);
      QTRY_COMPARE_WITH_TIMEOUT(backdrop.m_next, blue, 2000);
      other.setVideoFrame({});
      QTRY_COMPARE_WITH_TIMEOUT(backdrop.m_next, still, 2000);
      push(other, Qt::green, 0);
      QTRY_COMPARE_WITH_TIMEOUT(backdrop.m_next, green, 2000);
    }
    QCOMPARE(backdrop.motionSink(), nullptr);
    QCOMPARE(backdrop.m_next, still);
    QVERIFY(!backdrop.m_sampleTimer.isActive());
  }

  void fullscreenInheritsThePausedFrameAndUpdatesTheHiddenScene() {
    KawarpBackground scene, full;
    QVideoSink sink;
    QImage cover(64, 64, QImage::Format_RGB32);
    cover.fill(Qt::blue);
    sink.setVideoFrame(QVideoFrame(cover));
    scene.setRunning(true);
    scene.setMotionSink(&sink);
    QTRY_VERIFY(scene.m_live);
    scene.setRunning(false);
    full.setMotionSource(&scene);
    QCOMPARE(full.m_next, scene.m_next);
    QVERIFY(!full.m_sampleTimer.isActive());
    scene.setVisible(false);
    scene.setWatchAccent(true);
    full.setRunning(true);
    cover.fill(Qt::green);
    sink.setVideoFrame(QVideoFrame(cover));
    QTRY_VERIFY(full.m_next.pixelColor(64, 64).green() > 160);
    QCOMPARE(scene.m_next, full.m_next);
    full.setMotionSource(nullptr);
    QVERIFY(!scene.m_fullscreen && !full.m_live);
    QVERIFY(scene.m_live);
  }

  void visibleCoverCanTintControlsWithTheWarpOff() {
    QQuickItem host;
    KawarpBackground backdrop(&host);
    backdrop.setVisible(false);
    QVideoSink sink;
    QImage image(64, 64, QImage::Format_RGB32);
    image.fill(QColor("#001340"));
    sink.setVideoFrame(QVideoFrame(image));
    backdrop.setMotionSink(&sink);
    QVERIFY(!backdrop.m_sampleTimer.isActive());
    backdrop.setWatchAccent(true);
    QTRY_VERIFY_WITH_TIMEOUT(backdrop.motionAccent().blue() > 200, 2000);
    QVERIFY(backdrop.motionAccent().lightnessF() > .65f);
    QVERIFY(!backdrop.animating() && !backdrop.ready());
    sink.setVideoFrame({});
    QTRY_COMPARE_WITH_TIMEOUT(backdrop.motionAccent().alpha(), 0, 2000);
    backdrop.setWatchAccent(false);
    QVERIFY(!backdrop.m_sampleTimer.isActive());
  }

  void coverGlowUsesOnlyTheDisplayedLoop() { checkGlow(false); }

  void coverGlowRendersLiveTint() {
    if (qEnvironmentVariableIntValue("LIMUSIC_TEST_GLOW") != 1)
      QSKIP("Use LIMUSIC_TEST_GLOW=1 with the native Qt Quick renderer.");
    checkGlow(true);
  }

private:
  static void checkGlow(bool render) {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QImage frame(64, 64, QImage::Format_RGB32);
    frame.fill(QColor("#ff6400"));
    const auto file = directory.filePath("orange.png");
    QVERIFY(frame.save(file));

    QQmlEngine engine;
    QQmlPropertyMap windowState, appearance;
    windowState.insert("idle", false);
    windowState.insert("artworkIdle", false);
    appearance.insert("backgroundQuality", "medium");
    engine.rootContext()->setContextProperty("OrchardWindowState", &windowState);
    engine.rootContext()->setContextProperty("OrchardAppearance", &appearance);
    QVideoSink sink;
    QQuickWindow window;
    window.setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    window.setGeometry(-7200, -7200, 360, 360);
    window.setColor(Qt::black);
    QQmlComponent component(&engine);
    component.setData(R"(
      import QtQuick
      Item {
        width: 360; height: 360
        FullscreenBackdrop {
          id: colors
          objectName: "glowColors"
          playing: true
        }
        CoverGlow {
          objectName: "glow"
          anchors.centerIn: parent
          width: 180; height: 180
          playing: true
          reactive: true
          pulse: 1
          motionAccent: colors.motionAccent
        }
        Rectangle { anchors.centerIn: parent; width: 180; height: 180; color: "black" }
      })", QUrl::fromLocalFile(QStringLiteral(ORCHARD_SOURCE_DIR "/app/qml/components/player/glow-test.qml")));
    QScopedPointer<QObject> root(component.createWithInitialProperties({
        {"parent", QVariant::fromValue(window.contentItem())}}));
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *colors = root->findChild<QQuickItem *>("glowColors");
    auto *glow = root->findChild<QQuickItem *>("glow");
    auto *still = root->findChild<QQuickItem *>("coverGlowStill");
    auto *tint = root->findChild<QQuickItem *>("coverGlowTint");
    QVERIFY(colors && glow && still && tint);
    if (render) window.show();
    glow->setProperty("thumbnail", QUrl::fromLocalFile(file));
    QTRY_COMPARE_WITH_TIMEOUT(still->opacity(), 1., 2000);
    const auto color = [&] { return tint->property("color").value<QColor>(); };
    const auto halo = [&](const char *label) {
      // Average the light outside the left edge, clear of the cover and its corners.
      QTest::qWait(150);
      const auto shot = window.grabWindow();
      const auto dpr = window.devicePixelRatio();
      const QRect area(qRound(76*dpr), qRound(146*dpr), qRound(10*dpr), qRound(68*dpr));
      const auto pixel = shot.copy(area).scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixelColor(0, 0);
      qInfo() << "Rendered halo" << label << pixel.name();
      return pixel;
    };

    frame.fill(Qt::blue);
    sink.setVideoFrame(QVideoFrame(frame));
    colors->setProperty("motionSink", QVariant::fromValue<QObject *>(&sink));
    QTRY_VERIFY_WITH_TIMEOUT(color().blue() > color().red() + 60, 2000);
    QCOMPARE(still->opacity(), 0.);
    if (render) {
      const auto blue = halo("blue");
      QVERIFY(blue.blue() > blue.red() + 6);
    }
    glow->setProperty("motionOpacity", .5);
    QCOMPARE(still->opacity(), .5);
    glow->setProperty("motionOpacity", 0.);
    QCOMPARE(still->opacity(), 1.);
    glow->setProperty("motionOpacity", 1.);
    frame.fill(Qt::green);
    sink.setVideoFrame(QVideoFrame(frame));
    QTRY_VERIFY_WITH_TIMEOUT(color().green() > color().blue() + 60, 2000);
    QCOMPARE(still->opacity(), 0.);
    if (render) {
      const auto green = halo("green");
      QVERIFY(green.green() > green.red() + 6);
    }
    colors->setProperty("motionSink", QVariant::fromValue<QObject *>(nullptr));
    QCOMPARE(still->opacity(), 1.);
    QCOMPARE(color(), glow->property("accentColor").value<QColor>());
    if (render) {
      const auto orange = halo("static orange");
      QVERIFY(orange.red() > orange.blue() + 6);
    }
  }

private slots:

  void preservesFallbackAnimationState() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QImage artwork(32, 32, QImage::Format_RGB32);
    artwork.fill(Qt::red);
    const QString path = directory.filePath("art.png");
    QVERIFY(artwork.save(path));
    QQmlEngine engine;
    QQmlPropertyMap appearance;
    appearance.insert(QStringLiteral("backgroundQuality"), QStringLiteral("medium"));
    engine.rootContext()->setContextProperty(QStringLiteral("OrchardAppearance"), &appearance);
    QQmlPropertyMap windowState;
    windowState.insert(QStringLiteral("idle"), false);
    windowState.insert(QStringLiteral("artworkIdle"), false);
    engine.rootContext()->setContextProperty(QStringLiteral("OrchardWindowState"), &windowState);
    QQmlComponent component(&engine);
    const QByteArray qml = QByteArrayLiteral("import QtQuick\nimport \"")
        + QUrl::fromLocalFile(QStringLiteral(ORCHARD_SOURCE_DIR "/app/qml/components/player")).toEncoded()
        + QByteArrayLiteral("\"\nFullscreenBackdrop { width: 800; height: 600; playing: false }");
    component.setData(qml, QUrl());
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    auto loader = [&]() -> QQuickItem * {
      for (auto *item : root->findChildren<QQuickItem *>())
        if (item->inherits("QQuickLoader")) return item;
      return nullptr;
    }();
    QVERIFY(loader);
    QVERIFY(loader->property("active").toBool());
    root->setProperty("thumbnail", QUrl::fromLocalFile(path));
    QTRY_VERIFY_WITH_TIMEOUT(!loader->property("active").toBool(), 3000);
    QVERIFY(!loader->property("item").value<QObject *>());
    root->setProperty("fallbackRotation", 137.0);
    root->setProperty("reveal", 0.5);
    QVERIFY(loader->property("active").toBool());
    QObject *fallback = loader->property("item").value<QObject *>();
    QVERIFY(fallback);
    QCOMPARE(fallback->property("rotation").toDouble(), 137.0);
    QTRY_COMPARE_WITH_TIMEOUT(fallback->property("opacity").toDouble(), 0.9, 1000);
    root->setProperty("reveal", 1.0);
    QVERIFY(!loader->property("active").toBool());
    QCOMPARE(root->property("fallbackRotation").toDouble(), 137.0);
    QVideoSink sink;
    const auto accent = [&] { return root->property("motionAccent").value<QColor>(); };
    root->setProperty("warpRunning", true);
    root->setProperty("warpThrottled", true);
    root->setProperty("playing", true);
    artwork.fill(Qt::green);
    sink.setVideoFrame(QVideoFrame(artwork));
    root->setProperty("motionSink", QVariant::fromValue<QObject *>(&sink));
    QTRY_VERIFY_WITH_TIMEOUT(accent().green() > accent().red() + 60, 2000);
    artwork.fill(Qt::blue);
    sink.setVideoFrame(QVideoFrame(artwork));
    QTRY_VERIFY_WITH_TIMEOUT(accent().blue() > accent().green() + 60, 2000);
    root->setProperty("motionSink", QVariant::fromValue<QObject *>(nullptr));
    QCOMPARE(accent().alpha(), 0);
    root->setProperty("playing", false);
    root->setProperty("thumbnail", QUrl());
    QTRY_VERIFY_WITH_TIMEOUT(loader->property("active").toBool(), 2000);
    QVERIFY(loader->property("item").value<QObject *>());
  }

  void playerFollowsOnlyMatchingArtworkWithoutTheBackground() {
    QQmlEngine engine;
    QQmlPropertyMap appearance, state, playback, cover;
    appearance.insert({{"backgroundQuality", "medium"}, {"immersiveBackground", false},
                       {"animatedArtworkEnabled", true}, {"speed", 1}, {"saturation", 1},
                       {"intensity", 1}, {"brightness", 0}});
    state.insert({{"artworkIdle", false}, {"backgroundIdle", true}});
    playback.insert({{"playing", true}, {"animatedArtworkUrl", ""}, {"crossfadeActive", false},
                     {"track", QVariantMap{{"id", "track"}, {"thumbnail", "cover"}}}});
    engine.rootContext()->setContextProperty("OrchardAppearance", &appearance);
    engine.rootContext()->setContextProperty("OrchardWindowState", &state);
    engine.rootContext()->setContextProperty("OrchardPlayback", &playback);
    QVideoSink sink;
    QImage image(32, 32, QImage::Format_RGB32);
    image.fill(Qt::blue);
    sink.setVideoFrame(QVideoFrame(image));
    cover.insert("source", "detail-loop");
    cover.insert("frameSink", QVariant::fromValue<QObject *>(&sink));
    QQmlComponent cache(&engine);
    cache.setData(R"(
      import QtQuick
      QtObject {
        property string loop: ""
        signal ready(string remote, string local)
        signal failed(string remote, bool permanent)
        function localUrl(remote) { return loop }
        function cachedUrl(remote) { return loop }
      })", QUrl());
    QScopedPointer<QObject> videos(cache.create());
    QVERIFY(videos);
    engine.rootContext()->setContextProperty("OrchardArtworkVideos", videos.data());
    QQuickWindow window;
    window.resize(240, 240);
    window.show();
    QQuickItem &host = *window.contentItem();
    QQmlComponent component(&engine, QUrl::fromLocalFile(
        QStringLiteral(ORCHARD_SOURCE_DIR "/app/qml/components/home/PlaybackBackdrop.qml")));
    QScopedPointer<QObject> root(component.createWithInitialProperties({
        {"parent", QVariant::fromValue(&host)}, {"cover", QVariant::fromValue<QObject *>(&cover)},
        {"detailThumbnail", "cover"}, {"playerVisible", true}}));
    QVERIFY2(root, qPrintable(component.errorString()));
    const auto accent = [&] { return root->property("trackAccent").value<QColor>(); };
    QTRY_VERIFY_WITH_TIMEOUT(accent().blue() > accent().red() + 60, 2000);
    QVERIFY(!root->property("visible").toBool());
    QVERIFY(!root->property("running").toBool());
    image.fill(Qt::red);
    sink.setVideoFrame(QVideoFrame(image));
    QTRY_VERIFY_WITH_TIMEOUT(accent().red() > accent().blue() + 60, 2000);
    appearance.insert("animatedArtworkEnabled", false);
    QCOMPARE(accent().alpha(), 0);
    appearance.insert("animatedArtworkEnabled", true);
    root->setProperty("detailThumbnail", "unrelated");
    QCOMPARE(accent().alpha(), 0);
    playback.insert("track", QVariantMap{{"id", "no-artwork"}});
    QTRY_VERIFY_WITH_TIMEOUT(root->property("displayAccent").value<QColor>().alpha() > 0, 2000);
    QCOMPARE(accent().alpha(), 0);
    const auto loop = qEnvironmentVariable("LIMUSIC_TEST_COVER");
    if (!loop.isEmpty()) videos->setProperty("loop", QUrl::fromLocalFile(loop).toString());
    playback.insert("animatedArtworkUrl", "test-loop");
    QVERIFY(!root->property("detailCover").toBool());
    auto *player = root->findChild<QQuickItem *>("trackCover");
    QVERIFY(player && player->property("shouldPlay").toBool());
    if (!loop.isEmpty()) {
      QTRY_VERIFY_WITH_TIMEOUT(accent().alpha() > 0, 5000);
      const auto initial = accent();
      const auto changed = [&] {
        const auto value = accent();
        return value.alpha() > 0 && (qAbs(initial.red() - value.red()) > 24
            || qAbs(initial.blue() - value.blue()) > 24 || qAbs(initial.green() - value.green()) > 24);
      };
      QTRY_VERIFY_WITH_TIMEOUT(changed(), 15000);
      qInfo() << "Animated player tint" << initial.name() << accent().name();
    }
    playback.insert("playing", false);
    QVERIFY(!player->property("shouldPlay").toBool());
    playback.insert("playing", true);
    state.insert("artworkIdle", true);
    QVERIFY(!player->property("shouldPlay").toBool());
    state.insert("artworkIdle", false);
    root->setProperty("playerVisible", false);
    QVERIFY(!root->property("watchAccent").toBool());
  }

  void qualitySetsWarpScaleAndFrameRate() {
    QQmlEngine engine;
    QQmlPropertyMap appearance;
    appearance.insert(QStringLiteral("backgroundQuality"), QStringLiteral("low"));
    engine.rootContext()->setContextProperty(QStringLiteral("OrchardAppearance"), &appearance);
    QQmlComponent component(&engine);
    const QByteArray qml = QByteArrayLiteral("import QtQuick\nimport \"")
        + QUrl::fromLocalFile(QStringLiteral(ORCHARD_SOURCE_DIR "/app/qml/components/home")).toEncoded()
        + QByteArrayLiteral("\"\nImmersiveBackground { width: 1920; height: 1080 }");
    component.setData(qml, QUrl());
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QCOMPARE(root->property("frameRate").toInt(), 20);
    QCOMPARE(root->property("renderScale").toDouble(), 0.25);
    appearance.insert(QStringLiteral("backgroundQuality"), QStringLiteral("medium"));
    QCOMPARE(root->property("frameRate").toInt(), 30);
    QCOMPARE(root->property("renderScale").toDouble(), 0.4);
    appearance.insert(QStringLiteral("backgroundQuality"), QStringLiteral("high"));
    QCOMPARE(root->property("frameRate").toInt(), 60);
    QCOMPARE(root->property("renderScale").toDouble(), 0.6);
    // The pixel cap wins on large windows.
    root->setProperty("width", 3840);
    root->setProperty("height", 2160);
    QVERIFY(qAbs(root->property("renderScale").toDouble() - std::sqrt(1280.0 * 720 / (3840.0 * 2160))) < 1e-9);
  }
};
QTEST_MAIN(FullscreenBackdropTest)
#include "fullscreen_backdrop_test.moc"
