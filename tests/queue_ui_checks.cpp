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
#include "queue_mix_preview_checks.h"
#include <QEventLoop>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <memory>

static bool verifyQueueMixing(QQmlEngine &engine, QTextStream &out) {
  QQmlContext context(engine.rootContext());
  QQmlComponent model(&engine);
  model.setData(R"(
    import QtQuick
    QtObject {
      property bool controlling: false
      property bool showMixVisualizer: true
      property bool djSessionActive: false
      property bool djSessionFrozen: false
      property bool djMixesAvailable: true
      property bool djMixes: false
      property bool crossfadeActive: false
      property bool crossfadeEnabled: true
      property bool renderedMix: true
      property bool djPlaylist: false
      property bool bestMixSorted: false
      property string mixLabel: "Mix at 2:58"
      property var bestMix: ({busy:false, downloading:false, sorting:false, completed:0, total:12})
      property real mixStart: 80
      property real mixDuration: 10
      property real crossfadeProgress: 0.4
      property real position: 0
      property bool lockedBeforeSeek: false
      function seek(value) { lockedBeforeSeek = adaptiveMix.locked; position = value }
      property QtObject adaptiveMix: QtObject {
        property bool available: true
        property bool previewPair: true
        property bool hasPair: true
        property bool ready: true
        property bool preparing: false
        property bool refining: false
        property string comparisonStage: ""
        property bool locked: false
        property int refinementPass: 0
        function lockPlan() { locked = true; refining = false }
        property string status: ""
        property string mode: "adaptive"
        property string pairChoice: "auto"
        property real measuredOverlap: -1
        property string mixStyle: "Vocal overlay"
        property real mixBpm: 150
        property string explanation: "Align the beats"
        property real bassSwap: 6.2
        property var blendDiagram: ({})
        property var mixDiagram: {
          if (mixBpm === 0 || blendDiagram.method) return blendDiagram
          const outgoing = [], incoming = [], shared = []
          const stems = mixStyle !== "Vocal overlay"
          const method = stems ? mixStyle.toLowerCase().replace(" ", "_") : "vocal_carry"
          for (let i = 0; i < 72; ++i) {
            const t = (i + 0.5) * 10 / 72
            const drop = Math.min(1, Math.max(0, (t - 5.7) / 2.1))
            const lift = Math.min(1, Math.max(0, (t - 3.8) / 2.9))
            outgoing.push(Math.round((1 - drop) * (65 + (i * 19 % 31))))
            incoming.push(Math.round(lift * (59 + (i * 11 % 39))))
            shared.push(i >= 32 && i < 56 ? (i === 34 ? 0 : 100) : 0)
          }
          return {method, outgoing, incoming, shared, overlap: 3.2,
                  remixFrom: 1.2, remixTo: 4.6, previewFrom: 0, previewTo: 2.3,
                  drumsAt: 3.8, musicAt: 5.1, dropAt: stems ? 74.3 : -1,
                  longest: 2.8, exchange: 6.2, leadSwap: 7.5, vocalIn: 7.7, beats: 8}
        }
        property var waveform: Array(72).fill(32)
      }
    }
  )", QUrl());
  std::unique_ptr<QObject> playback(model.create(&context));
  if (!playback) { out << model.errorString(); return false; }
  context.setContextProperty("OrchardPlayback", playback.get());
  context.setContextProperty("OrchardConnect", playback.get());
  QQmlComponent component(&engine);
  context.setContextProperty("OrchardHome", QVariantMap{{"homeSource","youtube"}});
  context.setContextProperty("OrchardAppearance", playback.get());
  component.setData(queuePreviewSource, QUrl("qrc:/qt/qml/Orchard/app/qml/QueuePreviewTest.qml"));
  std::unique_ptr<QObject> view(component.create(&context));
  if (!view) { out << component.errorString(); return false; }
  auto *mix = playback->property("adaptiveMix").value<QObject *>();
  auto click = [&](const char *name) {
    auto *button = view->findChild<QQuickItem *>(name);
    return button && button->isVisible() && QMetaObject::invokeMethod(button, "click");
  };
  if (!mix || view->findChild<QObject *>("openDjSession")) return false;
  if (!click("jumpToMix") || !playback->property("lockedBeforeSeek").toBool()
      || playback->property("position").toDouble() != 76) return false;
  mix->setProperty("locked", false);
  for (const char *value : {"short", "full", "auto"})
    if (!click("queueMixOverride") || mix->property("pairChoice").toString() != value) return false;
  if (!verifyOrderedMix(view.get(), playback.get(), mix)) return false;
  playback->setProperty("djSessionActive", true);
  if (click("queueDjMixes") || click("queueMixOverride") || !click("jumpToMix")) return false;
  auto *wave = view->findChild<QQuickItem *>("queueDeckWaveform");
  auto *label = view->findChild<QQuickItem *>("queueMixTiming");
  if (!wave || !wave->isVisible() || !label || !label->property("text").toString().contains("3.2")) {
    out << "Expected a two-deck preview with 3.2 seconds of shared audio.\n";
    return false;
  }
  mix->setProperty("mixStyle", "Stem exchange");
  if (!wave->property("stemExchange").toBool() || wave->property("dropTime").toString() != "1:14") return false;
  auto *range = wave->findChild<QQuickItem *>("queueInsertRange");
  if (!range || range->isVisible()) return false;
  const auto showsRange = [&](const QString &style, double from, double to) {
    mix->setProperty("mixStyle", style);
    return range->isVisible() && wave->property("stemExchange").toBool()
        && wave->property("rangeFrom").toDouble() == from && wave->property("rangeTo").toDouble() == to
        && !wave->property("insertLabel").toString().isEmpty() && wave->property("cue").toString() == "Bass";
  };
  if (!showsRange("Live remix", 1.2, 4.6) || !showsRange("Percussion relay", 0., 2.3)) return false;
  mix->setProperty("mixStyle", "Stem exchange");
  if (range->isVisible()) return false;
  mix->setProperty("mixBpm", 0);
  if (click("jumpToMix")) return false;
  playback->setProperty("djSessionActive", false);
  if (!verifyMixLayout(qobject_cast<QQuickItem *>(view.get()), playback.get(), mix, out)) return false;
  return captureQueuePreview(qEnvironmentVariable("LIMUSIC_DJ_PREVIEW_DIR"), playback.get(),
                             mix, wave, qobject_cast<QQuickItem *>(view.get()));
}

bool verifyQueueEditing(QQmlEngine &engine, QTextStream &out) {
  if (!verifyQueueMixing(engine, out)) { out << "Queue mix controls failed.\n"; return false; }
  QQuickWindow window;
  window.resize(570, 490);
  window.setColor(QColor("#17161c"));
  QQmlContext context(engine.rootContext());
  QQmlComponent mock(&engine);
  mock.setData(R"(
    import QtQuick
    QtObject {
      property var history: []
      property var queue: []
      property var track: ({id:"now", title:"Current track"})
      property string queueLayout: "upNext"
      property string mixLabel: "Mix ~2:40"
      property bool crossfadeActive: false
      property bool crossfadeEnabled: true
      property bool renderedMix: false
      property bool djPlaylist: true
      property bool djSessionActive: false
      property bool djSessionFrozen: false
      property bool djMixesAvailable: true
      property bool djMixes: false
      property string djSearchStatus: "Looking for an early beatmatch…"
      property bool bestMixSorted: false
      property bool active: false
      property bool endOfTrack: false
      property int remainingSeconds: 0
      property var bestMix: ({error:"", busy:false, sorting:false, downloading:false, total:0, completed:0})
      property bool controlling: false
      property bool showMixVisualizer: true
      property real mixDuration: 6
      property var adaptiveMix: ({mode:"adaptive", status:"", hasPair:false, available:true,
                                  locked:false, refining:false, comparisonStage:"", refinementPass:0,
                                  bassSwap:0, previewPair:false, pairChoice:"auto", explanation:""})
      property int moves: 0
      property int selected: -1
      readonly property string firstId: queue.length ? queue[0].id : ""
      function playHistoryIndex(index) { selected = index }
      function playQueueIndex(index) { selected = 100 + index }
      function moveQueueItem(from, to) {
        const copy = queue.slice()
        copy.splice(to, 0, copy.splice(from, 1)[0])
        queue = copy
        moves++
      }
    }
  )", QUrl());
  std::unique_ptr<QObject> state(mock.create());
  if (!state) return false;
  context.setContextProperty("OrchardPlayback", state.get());
  context.setContextProperty("OrchardSleep", state.get());
  context.setContextProperty("OrchardAppearance", state.get());
  context.setContextProperty("OrchardConnect", state.get());
  QVariantList songs;
  for (int i = 0; i < 35; ++i)
    songs.append(QVariantMap{{"id", QString::number(i)}, {"title", QString("Song %1").arg(i)},
                             {"artist", "Test artist"}, {"duration", "3:42"}});
  state->setProperty("history", songs);
  state->setProperty("queue", songs.mid(0, 15));
  QQmlComponent component(&engine);
  component.setData(R"(
    import QtQuick
    import "components/player"
    FullscreenQueuePane {
      width: 560; height: 480; x: 5; y: 5
      accentColor: "#e9aa52"
      function visibleBottom() {
        const row = list.itemAtIndex(list.leading)
        return row ? row.y + row.height - list.contentY : -1
      }
      queueItems: OrchardPlayback.queue
      continuous: OrchardPlayback.queueLayout === "continuous"
    }
  )", QUrl("qrc:/qt/qml/Orchard/app/qml/QueueTest.qml"));
  std::unique_ptr<QObject> root(component.create(&context));
  if (!root) { out << component.errorString(); return false; }
  qobject_cast<QQuickItem *>(root.get())->setParentItem(window.contentItem());
  window.show();
  auto *list = root->findChild<QQuickItem *>("fullscreenQueueList");
  if (!list) return false;
  auto *time = root->findChild<QQuickItem *>("queueMixTime");
  if (!time || time->property("text") != "Mix ~2:40") return false;
  state->setProperty("mixLabel", "Mix at 2:19");
  if (time->property("text") != "Mix at 2:19") return false;
  auto *control = root->findChild<QQuickItem *>("queueMixControl");
  if (!control || !control->isVisible()) return false;
  state->setProperty("djPlaylist", false);
  if (!control->isVisible() || !verifyDjOrder(control, root.get(), state.get())) return false;
  state->setProperty("djSessionActive", true);
  if (control->isVisible() || control->property("item").value<QObject *>()) return false;
  auto *status = root->findChild<QQuickItem *>("queueDjStatus");
  auto *empty = root->findChild<QQuickItem *>("emptyFullscreenQueue");
  if (!status || !empty || !status->isVisible() || status->property("text") != state->property("djSearchStatus")) return false;
  state->setProperty("queue", QVariantList{});
  state->setProperty("history", QVariantList{});
  state->setProperty("djSearchStatus", "No safe match yet");
  if (empty->isVisible() || !status->isVisible() || status->property("text") != "No safe match yet") return false;
  state->setProperty("djSessionFrozen", true);
  if (status->isVisible() || control->isVisible()) return false;
  state->setProperty("history", songs);
  state->setProperty("queue", songs.mid(0, 15));
  state->setProperty("djSessionFrozen", false);
  state->setProperty("djSessionActive", false);
  state->setProperty("djPlaylist", true);
  if (!control->isVisible()) return false;
  auto settle = [](int ms = 60) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
  };
  settle();
  auto number = [list](const char *key) { return list->property(key).toInt(); };
  auto mouse = [&](QEvent::Type type, int x, int y, bool held = true) {
    const QPointF pos = list->mapToScene(QPointF(x, y));
    QMouseEvent event(type, pos, window.mapToGlobal(pos.toPoint()),
                      type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      !held || type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &event);
    QCoreApplication::processEvents();
  };
  const auto firstBottom = [&] {
    QVariant bottom;
    QMetaObject::invokeMethod(root.get(), "visibleBottom", Q_RETURN_ARG(QVariant, bottom));
    return bottom.toInt();
  };
  const int offset = firstBottom();
  if (offset <= 0 || number("historyStart") <= 0) {
    out << "Missing initial history window at " << offset << '\n'; return false;
  }
  auto hoverCheck = [&](int x, int y, bool shown) {
    mouse(QEvent::MouseMove, x, y, false);
    settle(200);
    int checked = 0;
    auto *content = list->property("contentItem").value<QQuickItem *>();
    if (!content) return false;
    const auto grips = content->childItems();
    for (auto *row : grips) {
      auto *grip = row->findChild<QQuickItem *>("queueDragHandle");
      if (!grip || !row->property("movable").toBool()) continue;
      if (qAbs(grip->opacity() - (shown ? 1.0 : 0.0)) > 0.01) return false;
      if (shown && x < 32 && row->property("queueIndex").toInt() == 2 && !row->property("gripHot").toBool()) return false;
      ++checked;
    }
    return checked >= 2;
  };
  if (!hoverCheck(220, -25, false) || !hoverCheck(220, 186, true) ||
      !hoverCheck(33, 186, true) || !hoverCheck(30, 186, true) || !hoverCheck(15, 186, true) ||
      number("hoveredGrip") != 2 || !hoverCheck(15, -25, false)) {
    out << "Queue grips failed to follow list hover\n"; return false;
  }
  mouse(QEvent::MouseButtonPress, 15, 186);
  mouse(QEvent::MouseMove, 15, 55);
  settle();

  if (number("dragFrom") != 2 || number("dropIndex") != 0 || !list->property("showGrips").toBool()) {
    out << "Grip picked " << number("dragFrom") << " to " << number("dropIndex") << " at " << offset << '\n';
    return false;
  }
  mouse(QEvent::MouseButtonRelease, 15, 55);
  settle();
  if (number("dragFrom") != -1 || state->property("firstId") != "2" || firstBottom() != offset ||
      state->property("selected").toInt() != -1) {
    out << "Drop got " << state->property("firstId").toString() << " at " << firstBottom()
        << " expected " << offset << " played " << state->property("selected").toInt() << '\n';
    return false;
  }
  mouse(QEvent::MouseButtonPress, 15, 55);
  mouse(QEvent::MouseMove, 15, 185);
  state->setProperty("crossfadeActive", true);
  mouse(QEvent::MouseButtonRelease, 15, 185);
  if (state->property("moves").toInt() != 1) { out << "Active blend moved\n"; return false; }
  const int before = number("historyStart");
  list->setProperty("contentY", list->property("originY"));
  settle();
  if (number("historyStart") != before - 10 || number("contentY") - number("originY") < 610 || number("contentY") - number("originY") > 710) {
    out << "History jump " << number("historyStart") << " / " << number("contentY") << '\n'; return false;
  }
  mouse(QEvent::MouseButtonPress, 110, 55);
  mouse(QEvent::MouseButtonRelease, 110, 55);
  if (state->property("selected").toInt() != before) { out << "Wrong history index\n"; return false; }
  state->setProperty("queueLayout", "continuous");
  settle();
  if (number("leading") != 36 || number("historyStart")) return false;
  mouse(QEvent::MouseButtonPress, 15, 200);
  mouse(QEvent::MouseMove, 15, 20);
  mouse(QEvent::MouseButtonRelease, 15, 20);
  return state->property("moves").toInt() == 1;
}

bool verifyLyricsSource(QQmlEngine &engine, QTextStream &out) {
  QQuickWindow window;
  window.resize(340, 365);
  window.setColor(QColor("#24201b"));
  QQmlContext context(engine.rootContext());
  QQmlComponent mock(&engine);
  mock.setData(R"(
    import QtQuick
    QtObject {
      property bool active: true
      property bool endOfTrack: true
      property int remainingSeconds: 3600
      property bool available: true
      property bool theater: false
      property string trackId: "song"
      property string status: "ready"
      property QtObject translation: QtObject {
        property bool enabled: false
        property string status: "idle"
        property string message: ""
        function retry() { status = "translating" }
      }
      property string selectedProvider: ""
      property string source: "bini"
      property var providerSettings: ({
        providers: [{id:"bini", name:"Bini Lyrics", enabled:true},
                    {id:"disabled", name:"Disabled", enabled:false},
                    {id:"lrclib", name:"LRCLIB", enabled:true}],
        label: function(id) { return "Bini Lyrics" }
      })
      function selectProvider(id) { selectedProvider = id }
    }
  )", QUrl());
  std::unique_ptr<QObject> state(mock.create());
  if (!state) { out << mock.errorString(); return false; }
  context.setContextProperty("OrchardLyrics", state.get());
  context.setContextProperty("OrchardSleep", state.get());
  auto *translation = state->property("translation").value<QObject *>();
  if (!translation) return false;
  context.setContextProperty("OrchardTranslation", translation);
  const QVariantMap player{{"track", QVariantMap{{"id", "song"}}}, {"isSignedIn", true},
      {"likeBusy", false}, {"likeKnown", true}, {"currentLiked", false}, {"idle", false},
      {"available", true}, {"theater", false}, {"status", "ready"}, {"accent", QColor("white")}};
  for (const auto *name : {"OrchardPlayback", "OrchardAuth", "OrchardLibrary", "OrchardMusicVideo",
                           "OrchardWindowState", "OrchardHome"})
    context.setContextProperty(name, player);
  context.setContextProperty("OrchardAppearance", QVariantMap{{"popupColor", QColor("#201e1c")}});
  context.setContextProperty("OrchardMusicVideo", state.get());
  QQmlComponent component(&engine);
  component.setData(R"(
    import QtQuick
    import "components/player"
    Item {
      width: 340; height: 365
      PlaybackModeBar { availableWidth: parent.width - 96; x: parent.width - width - 22; y: 24 }
      FullscreenControls {
        id: controls
        width: parent.width
        anchors.bottom: parent.bottom
        accentColor: "#efa54a"
        lyricTools.onChosen: pane = "lyrics"
        pane: "queue"
      }
      property alias microphone: controls.lyricsButton
      property alias queue: controls.queueButton
      property alias volume: controls.volumeSlider
      property alias pane: controls.pane
    }
  )", QUrl("qrc:/qt/qml/Orchard/app/qml/SourceTest.qml"));
  std::unique_ptr<QObject> root(component.create(&context));
  if (!root) { out << component.errorString(); return false; }
  auto *stage = qobject_cast<QQuickItem *>(root.get());
  stage->setParentItem(window.contentItem());
  auto *button = stage->findChild<QQuickItem *>("lyricsSourceButton");
  auto *toggle = stage->findChild<QQuickItem *>("translateLyricsButton");
  auto *retry = stage->findChild<QQuickItem *>("retryLyricsTranslation");
  auto *mode = stage->findChild<QQuickItem *>("playbackModeSwitch");
  auto *timer = stage->findChild<QQuickItem *>("sleepTimerButton");
  auto *mic = stage->property("microphone").value<QQuickItem *>();
  auto *queue = stage->property("queue").value<QQuickItem *>();
  auto *volume = stage->property("volume").value<QQuickItem *>();
  if (!button || !toggle || !retry || !mode || !timer || !mic || !queue || !volume) return false;
  window.show();
  auto settle = [] {
    QEventLoop loop;
    QTimer::singleShot(230, &loop, &QEventLoop::quit);
    loop.exec();
  };
  auto click = [&](QObject *item) {
    if (!item || !QMetaObject::invokeMethod(item, "click")) return false;
    settle();
    return true;
  };
  auto bounds = [](QQuickItem *item) { return item->mapRectToScene(item->boundingRect()); };
  for (int width : {560, 280, 340}) {
    window.resize(width, 365);
    stage->setWidth(width);
    settle();
    if (!timer->isVisible() || !mode->isVisible() || bounds(mode).left() < 73.9 ||
        bounds(mode).right() >= bounds(timer).left() || bounds(timer).right() > width - 21.9 ||
        qAbs(bounds(mode).center().y() - bounds(timer).center().y()) > 0.1) {
      out << "Sleep timer overlaps at width " << width << '\n';
      return false;
    }
    if (toggle->isVisible() || retry->isVisible() || bounds(button).intersects(bounds(mode)) ||
        bounds(volume).right() >= bounds(button).left() || bounds(button).right() >= bounds(mic).left() ||
        bounds(mic).right() >= bounds(queue).left() || bounds(queue).right() > width) {
      out << "Lyrics controls overlap at width " << width << '\n';
      return false;
    }
  }
  state->setProperty("available", false);
  state->setProperty("endOfTrack", false);
  settle();
  if (mode->isVisible() || !timer->isVisible() || bounds(timer).right() > stage->width() - 21.9 ||
      !click(timer) || !timer->property("menuOpen").toBool() || !click(timer)) return false;
  auto *menu = button->findChild<QObject *>("lyricsSourceMenu");
  if (!menu || !button->isVisible() || menu->property("visible").toBool() ||
      !click(button) || !menu->property("visible").toBool() || !toggle->isVisible() ||
      retry->isVisible() || toggle->property("checked").toBool() ||
      button->findChild<QQuickItem *>("lyricsSource_disabled")) return false;
  if (!click(toggle) || !translation->property("enabled").toBool() || stage->property("pane") != "lyrics" ||
      menu->property("visible").toBool()) return false;
  translation->setProperty("status", "failed");
  translation->setProperty("message", "Translation failed");
  if (!click(button) || !toggle->property("checked").toBool() || !retry->isVisible() ||
      toggle->property("statusText") != "Translation failed" ||
      !click(retry) || translation->property("status") != "translating" ||
      !click(button) || retry->isVisible() || !click(toggle) || translation->property("enabled").toBool())
    return false;
  state->setProperty("status", "loading");
  if (!click(button) || toggle->isEnabled()) return false;
  state->setProperty("status", "ready");
  settle();
  if (!toggle->isEnabled() || !toggle->isVisible()) return false;
  auto *automatic = button->findChild<QQuickItem *>("lyricsSource_");
  auto *manual = button->findChild<QQuickItem *>("lyricsSource_lrclib");
  if (!automatic || !manual || !automatic->property("selected").toBool() ||
      bounds(manual).bottom() > bounds(toggle).top() || bounds(toggle).bottom() > bounds(button).top()) return false;
  if (!click(manual) || state->property("selectedProvider") != "lrclib" ||
      menu->property("visible").toBool() || !click(button) || !manual->property("selected").toBool())
    return false;
  if (!click(automatic) || !state->property("selectedProvider").toString().isEmpty()) return false;
  stage->setHeight(48);
  button->setProperty("below", true);
  settle();
  if (!click(button) || automatic->mapToScene(QPointF()).y() < 48) return false;
  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QCoreApplication::sendEvent(&window, &escape);
  settle();
  if (menu->property("visible").toBool() || !click(button)) return false;
  state->setProperty("trackId", "local:fixture");
  settle();
  if (menu->property("visible").toBool() || !button->isVisible() || !click(button) ||
      !toggle->isVisible() || button->findChild<QQuickItem *>("lyricsSource_lrclib")) return false;
  return click(toggle) && translation->property("enabled").toBool();
}
