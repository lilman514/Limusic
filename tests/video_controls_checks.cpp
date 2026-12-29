/*
 * Copyright (C) 2026 SFG545
 *
 * This file is part of Orchard.
 *
 * Orchard is free software: you can redistribute it and/or modify it under the
 * terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option) any
 * later version.
 *
 * Orchard is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR
 * A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
 * details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with Orchard. If not, see <https://www.gnu.org/licenses/>.
 */

#include <QCoreApplication>
#include <QEventLoop>
#include <QMediaPlayer>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <QVideoFrame>
#include <QVideoSink>
#include <memory>

bool verifyVideoLayout(QQmlEngine &engine, QTextStream &output) {
  QQuickWindow window;
  window.resize(960, 600);
  QQmlContext context(engine.rootContext());
  QQmlComponent model(&engine);
  model.setData(R"(
    import QtQuick
    QtObject {
      property bool available: false
      property bool theater: false
      property bool open: theater
      function show() { theater = true }
      function hide() { theater = false }
      property bool nativePicture: false
      property rect contentRect: Qt.rect(0, 0.1, 1, 0.8)
      property bool upscaling: true
      property real sharpness: 0.8
      property bool playing: false
      property real position: 0
      property url source: ""
      property string status: "ready"
      property int miniCorner: 3
      property real volume: 0.23
      property bool controlling: false
      property real remoteVolume: 0.6
      function setRemoteVolume(level) { remoteVolume = level }
      property var track: ({id: "example", title: "Fixture", artist: "Artist"})
      property real duration: 210
      property bool canGoPrevious: true
      property bool canGoNext: true
      property bool currentLiked: false
      property bool likeKnown: true
      property bool likeBusy: false
      property bool isSignedIn: true
      property color accent: "white"
      property color popupColor: "black"
      property int height: 1080
      property int maxHeight: 0
      property string qualityNote: ""
      function watchFrames(sink) {}
      function releaseFrames(sink) {}
      function attachNative(item) {}
      function detachNative(item) {}
    }
  )", QUrl());
  std::unique_ptr<QObject> state(model.create());
  if (!state) return false;
  context.setContextProperty("OrchardMusicVideo", state.get());
  context.setContextProperty("OrchardPlayback", state.get());
  for (const auto *name : {"OrchardConnect", "OrchardHome", "OrchardAuth", "OrchardLibrary", "OrchardAppearance"})
    context.setContextProperty(name, state.get());
  QQmlComponent view(&engine);
  view.setData(R"(
    import QtQuick
    import "components/player"
    Item {
      id: stage
      width: 960
      height: 600
      property bool docked: false
      property alias decoder: sharedPlayer.item
      Loader { id: sharedPlayer; sourceComponent: MusicVideoPlayer {} }
      PlaybackModeSwitch { objectName: "switch"; z: 2 }
      TheaterBottomBar {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 120
      }
      TheaterPicture {
        objectName: "theater"
        anchors.fill: parent
        player: sharedPlayer.item
        live: !stage.docked
      }
      Loader {
        active: stage.docked
        sourceComponent: MiniVideo {
          objectName: "pip"
          area: stage
          player: sharedPlayer.item
        }
      }
    }
  )", QUrl("qrc:/qt/qml/Orchard/app/qml/VideoLayoutTest.qml"));
  std::unique_ptr<QObject> root(view.create(&context));
  if (!root) {
    output << view.errorString();
    return false;
  }
  qobject_cast<QQuickItem *>(root.get())->setParentItem(window.contentItem());
  window.show();
  auto *player = root->property("decoder").value<QMediaPlayer *>();
  auto *picture = root->findChild<QQuickItem *>("theater");
  if (!player || !picture || !player->videoSink()) return false;
  auto *sink = player->videoSink();
  QImage image(640, 360, QImage::Format_RGB32);
  image.fill(Qt::green);
  sink->setVideoFrame(QVideoFrame(image));
  QCoreApplication::processEvents();
  auto *frame = picture->property("output").value<QQuickItem *>();
  if (!frame || !picture->property("known").toBool()) return false;
  for (const QSize size : {QSize(1500, 600), QSize(900, 1150), QSize(1280, 720)}) {
    root->setProperty("width", size.width());
    root->setProperty("height", size.height());
    const QRectF content(frame->x(), frame->y() + frame->height() * .1, frame->width(), frame->height() * .8);
    if (!content.adjusted(-.01, -.01, .01, .01).contains(picture->boundingRect()) ||
        qAbs(frame->width() / frame->height() - 16. / 9.) > .001 ||
        picture->property("upscaled").toBool() || player->videoSink() != sink)
      return false;
  }
  QEventLoop wait;
  QTimer::singleShot(300, &wait, &QEventLoop::quit);
  wait.exec();
  if (!picture->property("upscaled").toBool()) return false;
  root->setProperty("width", 900);
  root->setProperty("height", 600);
  QCoreApplication::processEvents();
  const auto mouse = [&](QEvent::Type type, QPointF pos) {
    QMouseEvent event(type, pos, window.mapToGlobal(pos.toPoint()),
                      type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &event);
    QCoreApplication::processEvents();
  };
  const auto click = [&](QPointF point) {
    mouse(QEvent::MouseButtonPress, point);
    mouse(QEvent::MouseButtonRelease, point);
  };
  auto *selector = root->findChild<QQuickItem *>("switch");
  if (!selector || selector->isVisible()) return false;
  state->setProperty("available", true);
  if (!selector->isVisible() || selector->property("watching").toBool()) return false;
  click(selector->mapToScene(QPointF(selector->width() * .75, selector->height() / 2)));
  if (!selector->property("watching").toBool()) return false;
  click(selector->mapToScene(QPointF(selector->width() * .25, selector->height() / 2)));
  if (selector->property("watching").toBool()) return false;
  state->setProperty("available", false);
  if (selector->isVisible()) return false;
  auto *volume = root->findChild<QQuickItem *>("theaterVolume");
  auto *mute = root->findChild<QQuickItem *>("theaterMute");
  if (!volume || !mute || volume->width() < 60 || volume->height() < 30) return false;
  const auto center = mute->mapToScene(mute->boundingRect().center());
  click(center);
  if (state->property("volume").toDouble() != 0) { output << "Mute failed\n"; return false; }
  click(center);
  if (state->property("volume").toDouble() != 0.23) { output << "Unmute failed\n"; return false; }
  click(volume->mapToScene(volume->boundingRect().center()));
  const double level = state->property("volume").toDouble();
  if (qAbs(level - 0.5) > 0.02) { output << "Slider failed\n"; return false; }
  state->setProperty("controlling", true);
  click(center);
  if (state->property("remoteVolume").toDouble() != 0 || state->property("volume").toDouble() != level)
    return false;
  root->setProperty("docked", true);
  auto *pip = root->findChild<QQuickItem *>("pip");
  if (!pip || pip->property("radius").toDouble() <= 0 || !player->videoSink() ||
      player->videoSink() == sink || pip->window() != picture->window())
    return false;
  auto *miniSink = player->videoSink();
  miniSink->setVideoFrame(QVideoFrame(image));
  const QPointF start = pip->mapToScene(QPointF(55, 68));
  mouse(QEvent::MouseButtonPress, start);
  mouse(QEvent::MouseMove, start - QPointF(30, 15));
  mouse(QEvent::MouseMove, start - QPointF(440, 210));
  const QPointF dropped = pip->position();
  mouse(QEvent::MouseButtonRelease, start - QPointF(440, 210));
  const QPointF dest(20, 72);
  const auto distance = [pip, dest] { return QLineF(pip->position(), dest).length(); };
  if (state->property("miniCorner").toInt() != 0 || distance() < 80 || QLineF(pip->position(), dropped).length() > 20) {
    output << "PiP release jumped or drag failed at " << dropped.x() << ", " << dropped.y() << '\n';
    return false;
  }
  const double remaining = distance();
  QTimer::singleShot(85, &wait, &QEventLoop::quit);
  wait.exec();
  if (distance() >= remaining || distance() < 1) { output << "PiP glide failed\n"; return false; }
  if (player->videoSink() != miniSink || !miniSink->videoFrame().isValid()) {
    output << "PiP lost the picture during the glide\n";
    return false;
  }
  QTimer::singleShot(550, &wait, &QEventLoop::quit);
  wait.exec();
  if (distance() > 0.1) { output << "PiP dock failed\n"; return false; }
  root->setProperty("docked", false);
  return player->videoSink() == sink;
}
