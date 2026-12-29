// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QVariantMap>
#include <algorithm>
#include <cmath>

namespace limusicdiagram {
inline bool envelope(const QJsonValue &value) {
  const QJsonArray samples = value.toArray();
  return samples.count() == 72 && std::all_of(samples.begin(), samples.end(), [](const QJsonValue &x) {
    return static_cast<unsigned>(x.toInt(-1)) <= 100;
  });
}

inline QJsonObject lanes(const QJsonObject &source) {
  QJsonObject result;
  for (QString key : {"voice", "music", "bass", "drums"}) {
    const auto fields = source[key].toObject();
    QJsonObject clean;
    for (QString channel : {"inGain", "outGain", "inLevel", "outLevel"})
      if (envelope(fields[channel])) clean[channel] = fields[channel];
    if (clean.count() == 4) result[key] = clean;
  }
  return result;
}

inline bool section(const QJsonObject &view, const QString &prefix, double limit) {
  const double begin = view[prefix + "From"].toDouble(-1);
  const double end = view[prefix + "To"].toDouble(-1);
  return begin >= 0 && end <= limit && end > begin;
}

inline bool exchange(const QJsonObject &view, double length) {
  if (view.contains("tradeFrom") || view.contains("tradeTo") || view.contains("tradePart")) {
    const auto instrument = view["tradePart"].toString();
    if (instrument != "music" && instrument != "drums") return false;
    const double handoff = view[instrument + "At"].toDouble();
    if (!section(view, "trade", handoff) || view["tradeFrom"].toDouble() <= 0 ||
        view["tradeTo"].toDouble() >= handoff) return false;
  }
  const bool repeat = view.contains("loopBeats");
  if (!repeat && !view.contains("interludeBeats") && !view.contains("interludeFrom") &&
      !view.contains("interludeTo")) return true;
  if (!section(view, "interlude", length)) return false;
  const int beats = view["interludeBeats"].toInt();
  if (beats < 8 || beats % 4) return false;
  if (!repeat) return beats <= 16;
  if (beats > 64 || beats != view["loopBeats"].toInt()) return false;
  const int pitch = view["vocalShift"].toInt();
  return !view.contains("vocalShift") || pitch == -2 || pitch == -1 || pitch == 1 || pitch == 2;
}
}

inline QVariantMap readMixDiagram(const QJsonObject &render, double length, double nextLength) {
  using namespace limusicdiagram;
  QJsonObject view = render["mixDiagram"].toObject();
  const QString method = view["method"].toString();
  const QString name = render["mixMethod"].toString();
  if (method.isEmpty() || !(length > 0)) return {};
  if (name.isEmpty()) {
    QString strategy = render["strategy"].toString();
    if (method != strategy.replace('-', '_').replace(' ', '_') ||
        !envelope(view["inGain"]) || !envelope(view["outGain"])) return {};
  } else if (name != method) return {};
  for (QString field : {"shared", "incoming", "outgoing"})
    if (!envelope(view[field])) return {};
  for (QString field : {"overlap", "longest", "exchange", "vocalIn", "leadSwap"}) {
    const double time = view[field].toDouble(-2);
    if (time == -1 && (field == "vocalIn" || field == "leadSwap")) continue;
    if (time > length + 1e-4 || time < 0) return {};
  }
  if (view["overlap"].toDouble() < view["longest"].toDouble()) return {};
  const bool reply = method == "hook_tease" || method == "drum_tease" || method == "vocal_reply";
  if (reply) {
    const int link = view["lyricLink"].toInt(-1);
    const double source = view["replySource"].toDouble(-1);
    if (!section(view, "reply", length) || view["baseMethod"].toString().isEmpty() ||
        link < 0 || link > (method == "vocal_reply" ? 2 : 0) || source < 0 || source >= length) return {};
  }
  const bool melody = method == "melody_swap" || method == "live_remix";
  const bool drums = method == "percussion_relay";
  const bool swap = method == "stem_exchange" || (reply && view["baseMethod"] == "stem_exchange");
  auto raw = view.take("stemRoll").toObject();
  if (swap || melody || drums) {
    for (QString field : {"interludeBeats", "interludeFrom", "interludeTo", "loopBeats", "vocalShift",
                          "tradeFrom", "tradeTo", "tradePart", "hybrid", "remixOutgoing"}) {
      if (!render.contains(field)) continue;
      if (view.contains(field) && view[field] != render[field]) return {};
      view[field] = render[field];
    }
    for (QString field : {"musicAt", "drumsAt", "remixFrom", "remixTo", "previewFrom", "previewTo"})
      if (!view.contains(field) && render.contains(field)) view[field] = render[field];
    for (QString field : {"musicAt", "drumsAt"}) {
      const double t = view[field].toDouble(-1);
      if (t < 0 || t > length + 1e-4) return {};
    }
    if (method == "stem_exchange" && !exchange(view, length)) return {};
    if (drums && !section(view, "preview", length + 1e-4)) return {};
    if (melody) {
      if (!section(view, "remix", length + 1e-4)) return {};
      if (view.contains("hybrid") && !view["hybrid"].isBool()) return {};
      if ((method == "melody_swap" || view["hybrid"].toBool()) && !view["remixOutgoing"].isBool()) return {};
      const auto shift = view.value("vocalShift");
      if (!shift.isUndefined() && (!shift.isDouble() || shift.toInt() != shift.toDouble())) return {};
    }
    const auto usable = lanes(raw);
    if (!usable.isEmpty()) view["stemRoll"] = usable;
  }
  double drop = view.take("dropAt").toDouble(render["dropAt"].toDouble(-1));
  if (drop >= 0 && (nextLength <= 0 || nextLength > drop) && render["dropMatch"].toBool(true))
    view["dropAt"] = drop;
  if (render["tempoRamp"].toBool()) view["tempoRamp"] = true;
  return view.toVariantMap();
}
