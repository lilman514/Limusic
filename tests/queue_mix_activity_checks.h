// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

static bool mixCursorAt(QQuickItem *deck, QQuickItem *cursor, double progress) {
  const double left = deck->property("plotX").toDouble();
  const double width = deck->property("plotWidth").toDouble();
  const double x = cursor->mapToItem(deck, QPointF{}).x();
  return cursor->isVisible() && left >= 0 && width > 0 && left + width <= deck->width() + .5 &&
         qAbs(x - (left + progress * width)) <= 3.;
}

static bool verifyStemRoll(QQuickWindow &window, QQuickItem *deck, QObject *mix, QTextStream &out) {
  const auto raw = mix->property("mixDiagram");
  auto data = raw.metaType() == QMetaType::fromType<QJSValue>() ? raw.value<QJSValue>().toVariant().toMap()
                                                               : raw.toMap();
  QVariantList level, a, b;
  for (int i = 0; i < 72; ++i) {
    level << (i < 36 ? 90 : 85);
    a << (i < 28 ? 100 : 0);
    b << (i < 28 ? 0 : 100);
  }
  const QVariantMap row{{"outLevel",level},{"inLevel",level},{"outGain",a},{"inGain",b}};
  data["stemRoll"] = QVariantMap{{"drums",row}};
  mix->setProperty("blendDiagram", data);
  settleMixPreview(160);
  QQuickItem *drums = nullptr;
  int count = 0;
  for (auto *lane : deck->childItems()) {
    if (!lane->objectName().startsWith("queueStem_")) continue;
    ++count;
    auto *roll = lane->findChild<QQuickItem *>(lane->objectName() + "_roll");
    const bool measured = lane->objectName() == "queueStem_drums";
    if (!roll || !roll->isVisible() || measured != lane->property("measured").toBool() ||
        qAbs(roll->width() - deck->property("plotWidth").toDouble()) > .5) return false;
    if (measured) drums = roll;
  }
  if (!drums || count != 4) return false;
  const auto image = window.grabWindow();
  if (image.isNull()) return false;
  const QPointF pos = drums->mapToScene(QPointF());
  const auto peak = [&](double from, double to, bool red) {
    const auto dpr = image.devicePixelRatio();
    const QRect rect = QRectF((pos.x()+from*drums->width())*dpr,
                              (pos.y()+(red ? .5 : 0.)*drums->height())*dpr,
                              (to-from)*drums->width()*dpr, drums->height()*.5*dpr).toAlignedRect()
                          .intersected(image.rect());
    int best = 0;
    for (int y=rect.top(); y<=rect.bottom(); ++y)
      for (int x=rect.left(); x<=rect.right(); ++x) {
        const QColor p = image.pixelColor(x,y);
        best = qMax(best, (red ? 1 : -1)*(p.red() - p.blue()));
      }
    return best;
  };
  const bool switched = peak(.08,.30,false)>peak(.75,.95,false)+48 &&
                        peak(.75,.95,true)>peak(.08,.30,true)+48;
  if (!switched) out << "Roll did not dim the replaced part on both decks.\n";
  mix->setProperty("blendDiagram", QVariantMap{});
  settleMixPreview(60);
  return switched;
}

static bool verifyMixActivity(QQuickWindow &window, QQuickItem *panel, QObject *state, QObject *mix,
                              const QString &folder, QTextStream &out) {
  auto find = [panel](const char *name) { return panel->findChild<QQuickItem *>(name); };
  auto *deck = find("queueDeckWaveform"), *cursor = find("queueMixPlayhead");
  auto *note = find("queueMixNote"), *description = find("queueMixDescription");
  if (!deck || !cursor || !note || !description) return false;

  mix->setProperty("mixBpm", 150);
  for (int width : {270, 360}) {
    panel->setWidth(width);
    window.resize(width + 32, 390);
    auto check = [&](const QString &method, const QString &name) {
      const auto bounds = deck->mapRectToItem(panel, deck->boundingRect());
      if (!deck->isVisible() || deck->property("handoff").toString() != method ||
          deck->property("eventText").toString().trimmed().isEmpty() ||
          description->property("text") != mix->property("mixStyle") ||
          bounds.left() < -1 || bounds.right() > width + 1 || bounds.height() <= 0) {
        out << "Invalid handoff display for " << method << " at " << width << " px.\n";
        return false;
      }
      if (folder.isEmpty()) return true;
      const auto image = window.grabWindow();
      const int height = qCeil((panel->height() + 32) * image.devicePixelRatio());
      const auto file = QDir(folder).filePath(QString("queue-%1-%2.png").arg(name).arg(width));
      return height <= image.height() && image.copy(0, 0, image.width(), height).save(file);
    };

    state->setProperty("crossfadeActive", false);
    state->setProperty("mixLabel", "Mix at 2:58");
    mix->setProperty("refining", true);
    mix->setProperty("comparisonStage", "phrases");
    for (bool drums : {true, false}) {
      mix->setProperty("mixStyle", drums ? "Drum bridge" : "Vocal overlay");
      settleMixPreview(100);
      if (cursor->isVisible() || deck->property("stemExchange").toBool() || !note->isVisible() ||
          note->property("text").toString().isEmpty() || note->property("truncated").toBool() ||
          !check(drums ? "drum_bridge" : "vocal_carry", drums ? "drum-bridge" : "vocal-overlay")) {
        out << "Basic handoff preview failed at " << width << " px.\n";
        return false;
      }
    }

    mix->setProperty("refining", false);
    mix->setProperty("comparisonStage", "");
    mix->setProperty("mixStyle", "Stem exchange");
    state->setProperty("mixLabel", "Mixing");
    state->setProperty("crossfadeActive", true);
    for (double progress : {.38, .62}) {
      state->setProperty("crossfadeProgress", progress);
      settleMixPreview(220);
      if (!deck->property("stemExchange").toBool() || !mixCursorAt(deck, cursor, progress)) {
        out << "Active stem playhead missed " << progress << " at " << width << " px.\n";
        return false;
      }
    }
    QSet<QString> incoming;
    for (const auto *lane : deck->childItems())
      if (lane->property("incoming").toBool()) incoming.insert(lane->objectName());
    if (!incoming.contains("queueStem_music") || !incoming.contains("queueStem_drums") ||
        incoming.contains("queueStem_voice") || !check("stem_exchange", "stem-active")) return false;
    state->setProperty("crossfadeActive", false);
    if (!verifyStemRoll(window,deck,mix,out)) return false;
  }
  state->setProperty("crossfadeActive", false);
  state->setProperty("crossfadeProgress", .4);
  state->setProperty("mixLabel", "Mix at 2:58");
  return true;
}

static bool captureQueuePreview(const QString &folder, QObject *playback, QObject *mix,
                                QQuickItem *wave, QQuickItem *panel) {
  if (folder.isEmpty()) return true;
  mix->setProperty("mixBpm", 150);
  playback->setProperty("djSessionActive", true);
  QFile data(QDir(folder).filePath("queue-mix.json"));
  if (data.exists()) {
    if (!data.open(QIODevice::ReadOnly)) return false;
    const auto info = QJsonDocument::fromJson(data.readAll()).object();
    mix->setProperty("mixStyle", info["mixStyle"].toString());
    mix->setProperty("blendDiagram", info["mixDiagram"].toObject().toVariantMap());
    mix->setProperty("mixBpm", info["targetBpm"].toDouble());
    playback->setProperty("mixDuration", info["duration"].toDouble());
    const auto diagram = info["mixDiagram"].toObject();
    if (!diagram.value("stemRoll").toObject().isEmpty()) {
      int measured = 0;
      for (const auto *lane : wave->childItems()) measured += lane->property("measured").toBool();
      if (measured != diagram.value("stemRoll").toObject().size()) return false;
    }
    if ((diagram.contains("replyFrom") || diagram.contains("remixFrom") || diagram.contains("previewFrom"))
        && !wave->property("hasRange").toBool()) return false;
  }
  QQuickWindow window;
  window.setColor(QColor("#121d1b"));
  panel->setParentItem(window.contentItem());
  panel->setPosition(QPointF(14, 12));
  for (bool live : {true, false}) {
    playback->setProperty("djSessionActive", live);
    playback->setProperty("djMixes", !live);
    for (int width : {420, 270}) {
      panel->setWidth(width);
      window.resize(width + 28, qMax(336, qCeil(panel->height()) + 24));
      window.show();
      settleMixPreview(300);
      const auto file = QDir(folder).filePath(QString(live ? "queue-wave-%1.png" : "queue-dj-%1.png").arg(width));
      const auto image = window.grabWindow();
      const int h = qCeil((panel->height()+24)*image.devicePixelRatio());
      if (!image.copy(0, 0, image.width(), h).save(file)) return false;
    }
  }
  if (data.exists() && wave->property("stemExchange").toBool()) {
    panel->setWidth(336);
    window.resize(364,390);
    mix->setProperty("refining",true);
    mix->setProperty("comparisonStage","stems");
    for (bool playing : {false,true}) {
      playback->setProperty("crossfadeActive", playing);
      playback->setProperty("mixLabel", playing ? "Mixing" : "Mix at 2:58");
      playback->setProperty("crossfadeProgress",.71);
      settleMixPreview(310);
      const auto file = QDir(folder).filePath(playing ? "roll-playing.png" : "roll-preview.png");
      const auto image = window.grabWindow();
      const int h = qCeil((panel->height()+24)*image.devicePixelRatio());
      if (h > image.height() || !image.copy(0,0,image.width(),h).save(file)) return false;
    }
  }
  panel->setParentItem(nullptr);
  return true;
}
