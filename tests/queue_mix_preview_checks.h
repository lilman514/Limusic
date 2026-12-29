// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <QDir>
#include <QEventLoop>
#include <QImage>
#include <QJSValue>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtMath>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <QTextStream>

static constexpr auto queuePreviewSource = R"(
    import QtQuick
    import QtQuick.Layouts
    import "components/player"
    Item {
      id: panelRoot
      property var queue: ["next", "after"]
      readonly property string queueOrder: queue.join("|")
      property bool continuous: false
      property color primaryText: "#eaeaea"
      property color secondaryText: "#aaaaaa"
      property color mutedText: "#929292"
      property color accentColor: "#55edbe"
      width: 270
      height: column.implicitHeight
      ColumnLayout {
        id: column
        anchors.fill: parent
        spacing: 12
        QueuePanel.Actions { panel: panelRoot; locked: 0; Layout.fillWidth: true; Layout.minimumWidth: 0 }
        QueueMixPreview { panel: panelRoot; showTime: true; Layout.fillWidth: true; Layout.minimumWidth: 0 }
      }
    }
  )";

static void settleMixPreview(int milliseconds) {
  QEventLoop loop;
  QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
  loop.exec();
}

#include "queue_mix_activity_checks.h"

static QVariantMap earlyBlendDiagram(bool together) {
  QVariantList outgoing, incoming, shared, outGain, inGain;
  constexpr double bin = 15.4 / 72;
  for (int i = 0; i < 72; ++i) {
    const double t = (i + .5) * bin;
    const double span = together ? 4.8 : .4;
    const double mix = qBound(0., .5 + (t - 7.39) / span, 1.);
    const double angle = mix*mix*(3.-2.*mix)*1.57079632679;
    const double left = qCos(angle), right = qSin(angle);
    outGain.append(qRound(100*left));
    inGain.append(qRound(100*right));
    outgoing.append(qRound(left * (68 + i*19 % 31)));
    incoming.append(qRound(right * (64 + i*11 % 36)));
    auto share = [i](double start, double end) {
      return qMax(0., qMin((i+1)*bin, end) - qMax(i*bin, start));
    };
    shared.append(together ? qRound(100*(share(6.2,8.5) + share(8.6,8.7))/bin) : 0);
  }
  return {{"method","energy_blend"}, {"beats",0}, {"exchange",7.39},
          {"outgoing",outgoing}, {"incoming",incoming}, {"shared",shared},
          {"outGain",outGain}, {"inGain",inGain},
          {"overlap",together ? 2.4 : 0.}, {"longest",together ? 2.3 : 0.},
          {"leadSwap",-1.}, {"vocalIn",-1.}};
}

static bool verifyEarlyBlend(QQuickWindow &window, QQuickItem *panel, QObject *state, QObject *mix,
                             const QString &folder, QTextStream &out) {
  auto find = [panel](const char *name) { return panel->findChild<QQuickItem *>(name); };
  auto *decks = find("queueDeckWaveform"), *single = find("queueSingleWaveform");
  auto *cursor = find("queueMixPlayhead"), *stats = find("queueMixTiming");
  if (!decks || !single || !cursor || !stats) { out << "Missing blend preview items.\n"; return false; }
  const auto accent = panel->property("accentColor");
  panel->setProperty("accentColor", QColor("#53bcff"));
  state->setProperty("mixDuration", 15.4);
  state->setProperty("crossfadeProgress", .425);
  mix->setProperty("mixStyle", "Early blend");
  mix->setProperty("mixBpm", 0);
  for (int width : {270, 360}) {
    panel->setWidth(width);
    window.resize(width + 32, 290);
    for (const QString mode : {"preview","active","zero"}) {
      const bool active = mode == "active", together = mode != "zero";
      state->setProperty("mixLabel", active ? "Mixing" : "Mix at 2:45");
      state->setProperty("crossfadeActive", active);
      mix->setProperty("measuredOverlap", together ? 2.4 : 0.);
      mix->setProperty("blendDiagram", earlyBlendDiagram(together));
      settleMixPreview(active ? 220 : 120);
      const auto rect = decks->mapRectToItem(panel, decks->boundingRect());
      if (!decks->isVisible() || single->isVisible() || cursor->isVisible() != active ||
          (active && (!mixCursorAt(decks, cursor, .425) ||
                      find("queueMixPhase")->property("text") != "6.5 s into mix")) ||
          rect.left() < -1 || rect.right() > width+1 || rect.height() <= 0 ||
          !decks->property("hasFaders").toBool() || decks->property("handoff") != "energy_blend" || decks->property("stemExchange").toBool() ||
          decks->property("hasRange").toBool() || decks->property("vocals").toBool() ||
          !decks->property("dropTime").toString().isEmpty() ||
          find("queueMixDescription")->property("text") != "Early blend" ||
          stats->property("text").toString() != (together ? "2.4 s together" : "0.0 s together")) {
        out << "Early blend preview failed at " << width << " px in " << mode << ".\n";
        return false;
      }
      if (!folder.isEmpty()) {
        const auto image = window.grabWindow();
        const auto file = QDir(folder).filePath(QString("queue-blend-%1-%2.png").arg(mode).arg(width));
        const int height = qCeil((panel->height()+32)*image.devicePixelRatio());
        if (!image.copy(0,0,image.width(),height).save(file)) return false;
      }
    }
  }
  mix->setProperty("blendDiagram", QVariantMap{});
  panel->setProperty("accentColor", accent);
  state->setProperty("mixDuration", 10.);
  state->setProperty("crossfadeProgress", .4);
  state->setProperty("mixLabel", "Mix at 2:58");
  return single->isVisible() && !decks->isVisible();
}

static bool verifyRemixLanes(QQuickItem *deck, const QVariantMap &data, QTextStream &out) {
  bool hasX = false, hasWidth = false;
  const double x = deck->property("plotX").toDouble(&hasX);
  const double width = deck->property("plotWidth").toDouble(&hasWidth);
  if (!hasX || !hasWidth || !(x >= 0 && width > 0 && x + width <= deck->width() + .5)) {
    out << "Invalid mix plot at " << x << " + " << width << " in " << deck->width() << " px.\n";
    return false;
  }

  const auto raw = deck->property("lanes");
  const auto lanes = raw.metaType() == QMetaType::fromType<QJSValue>()
      ? raw.value<QJSValue>().toVariant().toList() : raw.toList();
  QMap<QString, QPair<double,double>> expected;
  const auto swap = [&](const QString &name, const QString &key) {
    const double at = data.value(key).toDouble();
    expected.insert(name, {at, at});
  };
  swap("drums", "drumsAt");
  swap("bass", "exchange");
  swap("music", "musicAt");
  const double off = data.value("leadSwap", -1.).toDouble(), on = data.value("vocalIn", -1.).toDouble();
  if (off >= 0 || on >= 0) expected.insert("vocals", {off, on});
  if (lanes.size() != expected.size()) {
    out << "Rendered " << lanes.size() << " stem lanes, expected " << expected.size() << ".\n";
    return false;
  }
  for (const auto &entry : lanes) {
    const auto lane = entry.toMap();
    auto name = lane.value("label").toString().trimmed().toLower();
    if (name == "melody") name = "music";
    if (name == "vocal") name = "vocals";
    if (!expected.contains(name)) {
      out << "Unexpected or duplicate stem lane '" << name << "'.\n";
      return false;
    }
    const auto [expectedOut, expectedIn] = expected.take(name);
    bool hasOut = false, hasIn = false;
    const double outAt = lane.value("outAt").toDouble(&hasOut);
    const double inAt = lane.value("inAt").toDouble(&hasIn);
    if (!hasOut || !hasIn || !qFuzzyCompare(outAt, expectedOut) || !qFuzzyCompare(inAt, expectedIn)) {
      out << "Wrong " << name << " handoff " << outAt << " / " << inAt
          << " s, expected " << expectedOut << " / " << expectedIn << " s.\n";
      return false;
    }
  }
  return expected.isEmpty();
}

static bool verifyRefinement(QQuickWindow &window, QQuickItem *panel, QObject *state, QObject *mix,
                             const QString &folder, QTextStream &out) {
  auto find = [panel](const char *name) { return panel->findChild<QQuickItem *>(name); };
  auto *deck = find("queueDeckWaveform"), *phase = find("queueMixPhase"), *note = find("queueMixNote");
  auto *jump = find("jumpToMix"), *caption = find("queueRemixCaption");
  if (!deck || !phase || !note || !jump || !caption) return false;
  const auto blue = QColor("#5db1ff"), red = QColor("#ff7075");
  if (deck->property("currentColor").value<QColor>() != blue || deck->property("nextColor").value<QColor>() != red)
    return false;
  for (int width : {270, 300, 420}) {
    panel->setWidth(width);
    window.resize(width + 32, 390);
    state->setProperty("mixDuration", 15.4);
    mix->setProperty("refinementPass", 0);
    mix->setProperty("locked", false);
    mix->setProperty("refining", true);
    mix->setProperty("measuredOverlap", 2.4);
    mix->setProperty("blendDiagram", earlyBlendDiagram(true));
    settleMixPreview(80);
    if (!phase->isVisible() || phase->property("text") != "Mix ready" || note->property("text").toString().isEmpty()
        || !jump->isVisible() || !deck->property("hasFaders").toBool()) return false;
    auto capture = [&](const QString &name) {
      if (folder.isEmpty()) return true;
      const auto image = window.grabWindow();
      const auto file = QDir(folder).filePath(QString("queue-%1-%2.png").arg(name).arg(width));
      int height = qCeil((panel->height()+32)*image.devicePixelRatio());
      return height <= image.height() && image.copy(0,0,image.width(),height).save(file);
    };
    if (!capture("refining")) return false;
    // Simulated, independent handoffs in a 20-second mix.
    state->setProperty("mixDuration", 20.);
    mix->setProperty("mixBpm", 168);
    mix->setProperty("measuredOverlap", 9.4);
    QVariantList first, second, both;
    for (int i = 0; i < 72; ++i) {
      const double start = i * (20. / 72), end = (i+1) * (20. / 72);
      const double share = qMax(0., qMin(13.6, end) - qMax(4.2, start)) / (end - start);
      first.append(qRound(qBound(0., (16.-start)/6., 1.) * (61 + i*21 % 36)));
      second.append(qRound(qBound(0., (end-2.)/6., 1.) * (62 + i*11 % 35)));
      both.append(qRound(100 * share));
    }
    for (int pass : {1, 2, 3}) {
      const bool melody = pass < 3, current = pass != 2;
      QVariantMap data{{"outgoing",first}, {"incoming",second}, {"shared",both}, {"longest",9.4}};
      data.insert("method", melody ? "melody_swap" : "live_remix");
      data.insert("overlap", 9.4);
      data.insert("remixOutgoing", current);
      data.insert("remixFrom", pass == 1 ? 10.1 : pass == 2 ? 6.6 : 4.2);
      data.insert("remixTo", pass == 1 ? 12.8 : pass == 2 ? 9.5 : 8.1);
      data.insert("drumsAt", pass == 2 ? 13.1 : 6.3);
      data.insert("exchange", 9.8);
      data.insert("musicAt", pass == 2 ? 6.3 : 13.1);
      data.insert("leadSwap", pass == 1 ? -1. : 8.5);
      data.insert("vocalIn", pass == 1 ? -1. : 12.7);
      mix->setProperty("blendDiagram", data);
      mix->setProperty("mixStyle", melody ? "Melody swap" : "Live remix");
      mix->setProperty("refinementPass", pass);
      mix->setProperty("refining", pass == 1);
      settleMixPreview(80);
      const QString expected = pass == 1 ? "Current melody over next groove"
                             : pass == 2 ? "Next melody over current groove" : "Current vocal over next instrumental";
      if (!verifyRemixLanes(deck, data, out)) {
        out << "Stem lane check failed on pass " << pass << " at " << width << " px.\n";
        return false;
      }
      const auto points = deck->property("stemCues");
      const auto cues = points.metaType() == QMetaType::fromType<QJSValue>()
          ? points.value<QJSValue>().toVariant().toList() : points.toList();
      if (!caption->isVisible() || caption->property("text") != expected ||
          caption->property("color").value<QColor>() != (current ? blue : red) ||
          phase->property("text") != "Mix improved" || note->property("text").toString().isEmpty() == (pass == 1)
          || cues.size() != (pass == 1 ? 3 : 5)) {
        out << "Unexpected remix cues " << cues.size() << " on pass " << pass << " at " << width << " px.\n";
        return false;
      }
      double previous = -1;
      for (const auto &cue : cues) {
        const double time = cue.toMap().value("time").toDouble();
        if (time < previous || time < 0 || time > 20) return false;
        previous = time;
      }
      for (auto *item : {deck, caption, phase, note, jump, find("queueMixTiming"), find("queueMixDescription")}) {
        if (!item) return false;
        auto bounds = item->mapRectToItem(panel, item->boundingRect());
        if (bounds.left() < -1 || bounds.right() > width+1 || item->property("truncated").toBool()) {
          out << "Refinement overflow on " << item->objectName() << " at " << width << " px.\n";
          return false;
        }
      }
      if (!capture(QString("remix-%1").arg(pass))) return false;
      if (pass == 3) {
        auto *pitch = find("queueVocalPitch");
        if (!pitch || pitch->isVisible()) return false;
        auto show = [&](const QString &style) {
          mix->setProperty("mixStyle", style);
          mix->setProperty("blendDiagram", data);
          settleMixPreview(80);
          return caption->isVisible() && !caption->property("truncated").toBool()
              && !find("queueMixDescription")->property("truncated").toBool();
        };
        data.insert("hybrid", true);
        for (int shift : {-2, 0, 1}) {
          data.insert("vocalShift", shift);
          data.insert("remixOutgoing", shift > 0);
          const QString label = shift < 0 ? "-2 semitones" : shift > 0 ? "+1 semitone" : "";
          if (!show("Vocal mashup") || pitch->isVisible() != (shift != 0) || pitch->property("text") != label) return false;
          if (shift == 1 && !capture("vocal-mashup")) return false;
        }
        for (const auto *field : {"hybrid", "vocalShift", "remixFrom", "remixTo", "remixOutgoing"}) data.remove(field);
        data.insert("method", "stem_exchange");
        data.insert("tradeFrom", 4.2);
        data.insert("tradeTo", 7.8);
        data.insert("drumsAt", 11.4);
        for (const auto *field : {"music", "drums"}) {
          const QString part = QString::fromLatin1(field);
          data.insert("tradePart", part);
          const auto final = data.value(part + "At").toDouble();
          if (!show(part == "drums" ? "Drum trade" : "Music trade") || !verifyRemixLanes(deck, data, out) || pitch->isVisible() ||
              !caption->property("text").toString().contains(QString::number(final, 'f', 1))) return false;
          int trades = 0;
          for (auto *lane : deck->childItems()) {
            if (!lane->property("trading").toBool()) continue;
            ++trades;
            auto *band = lane->findChild<QQuickItem *>(lane->objectName() + "_trade");
            const auto scale = deck->property("plotWidth").toDouble() / 20.;
            if (lane->objectName() != "queueStem_" + part || !band || !band->isVisible() ||
                band->property("color").value<QColor>() != red || qAbs(band->x() - scale * 4.2) > .1 ||
                qAbs(band->width() - scale * 3.6) > .1 || qAbs(lane->property("leave").toDouble()*20. - final) > .01)
              return false;
          }
          if (trades != 1 || !capture(part + "-trade")) return false;
        }
        for (const auto *field : {"tradeFrom", "tradeTo", "tradePart"}) data.remove(field);
        auto *range = find("queueInsertRange");
        for (bool loop : {false, true}) {
          const int bars = loop ? 16 : width == 270 ? 2 : width == 300 ? 3 : 4;
          const double start = width == 270 ? 0. : 4.2, length = bars * 240. / 168;
          state->setProperty("mixDuration", 28.);
          data.insert("interludeFrom", start);
          data.insert("interludeTo", start + length);
          data.insert("interludeBeats", 4 * bars);
          if (loop) data.insert("loopBeats", 4 * bars);
          if (loop && width != 300) data.insert("vocalShift", 2);
          const auto scale = deck->property("plotWidth").toDouble() / 28.;
          if (!show(loop ? "Loop remix" : "Stem interlude") || !range || !range->isVisible() ||
              caption->property("color").value<QColor>() != (loop ? blue : red) ||
              pitch->isVisible() != (loop && width != 300) || (range->y() == 0.) != loop ||
              !caption->property("text").toString().contains(QString("%1 bars").arg(bars)) ||
              qAbs(range->x() - deck->property("plotX").toDouble() - start * scale) > .1 ||
              qAbs(range->width() - length * scale) > .1 || !capture(loop ? "loop" : "interlude")) return false;
        }
      }
    }
    state->setProperty("lockedBeforeSeek", false);
    mix->setProperty("refining", true);
    if (!QMetaObject::invokeMethod(jump, "click") || !state->property("lockedBeforeSeek").toBool() ||
        phase->property("text") != "Mix locked" || !note->property("text").toString().isEmpty()) return false;
  }
  mix->setProperty("locked", false);
  mix->setProperty("refinementPass", 0);
  mix->setProperty("blendDiagram", QVariantMap{});
  mix->setProperty("measuredOverlap", -1.);
  state->setProperty("mixDuration", 10.);
  return true;
}

static bool verifyMixLayout(QQuickItem *panel, QObject *state, QObject *mix, QTextStream &out) {
  auto find = [panel](const char *name) { return panel->findChild<QQuickItem *>(name); };
  auto *method = find("queueMixDescription"), *stats = find("queueMixTiming");
  if (!method || !stats) return false;
  const auto folder = qEnvironmentVariable("LIMUSIC_DJ_PREVIEW_DIR");
  QQuickWindow window;
  window.setColor(QColor("#121d1b"));
  panel->setParentItem(window.contentItem());
  panel->setPosition(QPointF(16, 16));
  state->setProperty("djMixes", true);
  mix->setProperty("locked", false);
  const auto idle = state->property("bestMix");
  for (int width : {270, 288, 300, 348, 420}) {
    panel->setWidth(width);
    window.resize(width + 32, 290);
    window.show();
    for (const QString mode : {"idle", "download", "analyze", "sort", "restore"}) {
      const bool busy = mode != "idle" && mode != "restore";
      state->setProperty("bestMixSorted", mode == "restore");
      state->setProperty("bestMix", QVariantMap{{"busy",busy}, {"sorting",mode == "sort"},
          {"downloading",mode == "download"}, {"total",50}, {"downloaded",32}, {"completed",19}});
      mix->setProperty("mixStyle", busy ? "Early blend" : "Vocal overlay");
      mix->setProperty("mixBpm", busy ? 0 : 168);
      mix->setProperty("measuredOverlap", busy ? 1.8 : 3.2);
      settleMixPreview(60);
      for (auto *name : {"queueActions","queueMixVisualizer","queueOrderText","clearQueue","queueDjMixes",
                         "queueMixClock","jumpToMix","queueMixDescription","queueMixTiming","queueMixOverride",
                         busy ? "queueSingleWaveform" : "queueDeckWaveform"}) {
        auto *item = find(name);
        if (!item || !item->isVisible()) { out << "Missing " << name << " in " << mode << '\n'; return false; }
        auto bounds = item->mapRectToItem(panel, item->boundingRect());
        if (bounds.left() < -1 || bounds.right() > width + 1 || bounds.width() < 4 ||
            item->property("truncated").toBool()) {
          out << "Queue overflow in " << mode << " at " << width << " px on " << name
              << " (" << bounds.left() << " to " << bounds.right() << ")\n";
          return false;
        }
      }
      if (mode == "idle" && find("queueOrderText")->property("text") != "Reorder") {
        out << "Missing Reorder label at " << width << " px\n";
        return false;
      }
      if (method->property("text") != mix->property("mixStyle") ||
          !stats->property("text").toString().contains(busy ? "1.8 s together" : "3.2 s together")) {
        out << "Missing timing " << method->property("text").toString() << " " << stats->property("text").toString() << '\n';
        return false;
      }
      if (!folder.isEmpty() && width == 300 && (mode == "sort" || mode == "restore")) {
        auto image = window.grabWindow();
        int height = qCeil((panel->height()+32)*image.devicePixelRatio());
        if (!image.copy(0,0,image.width(),height).save(QDir(folder).filePath("queue-" + mode + ".png"))) return false;
      }
    }
  }
  state->setProperty("bestMixSorted", false);
  state->setProperty("bestMix", idle);
  if (!verifyEarlyBlend(window, panel, state, mix, folder, out)) return false;
  if (!verifyRefinement(window, panel, state, mix, folder, out)) {
    out << "Progressive mix display failed.\n";
    return false;
  }
  if (!verifyMixActivity(window, panel, state, mix, folder, out)) return false;
  mix->setProperty("mixBpm", 168);
  state->setProperty("crossfadeActive", true);
  mix->setProperty("mixStyle", "Live remix");
  if (method->property("text") != "Live remix") { out << "Missing active method.\n"; return false; }
  state->setProperty("renderedMix", false);
  if (method->property("text") != "Short fade" || !stats->property("text").toString().isEmpty()) {
    out << "Stale plan " << method->property("text").toString() << " " << stats->property("text").toString() << '\n';
    return false;
  }
  state->setProperty("renderedMix", true);
  state->setProperty("crossfadeActive", false);
  state->setProperty("djMixes", false);
  mix->setProperty("mixStyle", "Stem exchange");
  mix->setProperty("mixBpm", 150);
  mix->setProperty("measuredOverlap", -1);
  state->setProperty("djSessionActive", true);
  settleMixPreview(60);
  if (!find("jumpToMix")->isVisible() || find("queueDjMixes")->isVisible() || find("queueMixOverride")->isVisible()) {
    out << "Live session controls failed to switch.\n";
    return false;
  }
  state->setProperty("djSessionActive", false);
  panel->setParentItem(nullptr);
  return true;
}

static bool verifyOrderedMix(QObject *view, QObject *state, QObject *mix) {
  auto *toggle = view->findChild<QQuickItem *>("queueDjMixes");
  auto *visualizer = view->findChild<QQuickItem *>("queueMixVisualizer");
  auto *wave = view->findChild<QQuickItem *>("queueDeckWaveform");
  auto *label = view->findChild<QQuickItem *>("queueMixDescription");
  if (!toggle || toggle->property("text") != "Auto Mix" || !visualizer || !wave || !label) return false;
  const auto queue = view->property("queueOrder");
  state->setProperty("crossfadeEnabled", false);
  mix->setProperty("hasPair", false);
  if (!toggle->isVisible() || label->isVisible() || !QMetaObject::invokeMethod(toggle, "click") ||
      !state->property("djMixes").toBool() || !toggle->property("checked").toBool()) return false;
  state->setProperty("crossfadeEnabled", true);
  mix->setProperty("hasPair", true);
  if (!wave->isVisible() || !label->isVisible() ||
      view->property("queueOrder") != queue || state->property("djSessionActive").toBool()) return false;
  if (!QMetaObject::invokeMethod(visualizer, "click") || wave->isVisible() || !label->isVisible() ||
      state->property("showMixVisualizer").toBool() || !state->property("djMixes").toBool()) return false;
  if (!QMetaObject::invokeMethod(toggle, "click") || state->property("djMixes").toBool() ||
      wave->isVisible() || !visualizer->isVisible()) return false;
  state->setProperty("djMixesAvailable", false);
  if (toggle->isVisible() || !QMetaObject::invokeMethod(visualizer, "click") ||
      !wave->isVisible() || state->property("djMixes").toBool() || view->property("queueOrder") != queue) return false;
  state->setProperty("djMixesAvailable", true);
  return toggle->isVisible();
}

static bool verifyDjOrder(QQuickItem *control, QObject *root, QObject *state) {
  state->setProperty("crossfadeEnabled", false);
  auto *action = control->property("item").value<QObject *>();
  auto *toggle = root->findChild<QQuickItem *>("queueDjMixes");
  auto *visualizer = root->findChild<QQuickItem *>("queueMixVisualizer");
  if (!action || action->property("text") != "Reorder" || !toggle || !toggle->isVisible() ||
      !visualizer || !visualizer->isVisible() || !QMetaObject::invokeMethod(visualizer, "click") ||
      state->property("showMixVisualizer").toBool() || state->property("djMixes").toBool()) return false;
  state->setProperty("bestMixSorted", true);
  if (action->property("text") != "Restore order" || !QMetaObject::invokeMethod(toggle, "click") ||
      !state->property("djMixes").toBool()) return false;
  state->setProperty("bestMixSorted", false);
  state->setProperty("crossfadeEnabled", true);
  state->setProperty("djMixes", false);
  state->setProperty("djMixesAvailable", false);
  return action->property("text") == "Reorder";
}
