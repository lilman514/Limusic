// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lyrics/dj_wordplay.h"
#include <iostream>

namespace {
QJsonValue line(double a, double b, const QString &label) { return QJsonArray{a, b, label}; }
QJsonArray single(const QJsonArray &row) { return {QJsonValue(row)}; }
QJsonObject run(const QJsonArray &a, const QJsonArray &b) {
  QJsonObject request{{"wordplay", "stale"}};
  djwords::append(request, a, b, 180.);
  return request;
}

bool numericOnly(const QJsonObject &data) {
  for (auto it = data.begin(); it != data.end(); ++it) {
    if (!it.value().isArray()) return false;
    for (const auto &row : it.value().toArray()) {
      const auto values = row.toArray();
      const bool phrase = it.key() == "outgoingPhrases" || it.key() == "incomingPhrases";
      if (values.size() != (phrase ? 4 : it.key() == "wordplay" ? 3 : 2)) return false;
      if (phrase && (!(values.at(0).toDouble() >= 0 && values.at(1).toDouble() > values.at(0).toDouble()) ||
                     values.at(2).toDouble() < 0. || values.at(2).toDouble() > 1. ||
                     values.at(3).toDouble() < 0. || values.at(3).toDouble() > 1.)) return false;
      for (const auto &v : values)
        if (!v.isDouble()) return false;
    }
  }
  return true;
}
} // namespace

#define CHECK(condition) do { if (!(condition)) { std::cerr << "FAIL line " << __LINE__ << '\n'; return 1; } } while (0)

int main() {
  const QJsonArray outgoing{line(171., 173., "Calibrate the telescope.")};
  const QJsonArray incoming{line(25., 27., "Telescope settings saved.")};
  const auto linked = run(outgoing, incoming);
  CHECK(numericOnly(linked));
  CHECK(linked["outgoingLines"].toArray() == single({171., 173.}));
  CHECK(linked["incomingLines"].toArray() == single({25., 27.}));
  CHECK(linked["wordplay"].toArray() == single({173., 25., 1}));
  CHECK(run(outgoing, incoming) == linked);

  const QJsonArray question{line(168., 171., "Did you label the folders?")};
  const QJsonArray reply{line(6., 7., "Yes, I did.")};
  const auto qa = run(question, reply);
  CHECK(numericOnly(qa));
  CHECK(qa["wordplay"].toArray() == single({171., 6., 2}));
  CHECK(run({line(168., 171., "Why did you stop the printer?")},
            {line(3., 5., "Because the tray jammed.")}).contains("wordplay"));
  const auto rejected = [](const QJsonArray &a, const QJsonArray &b) {
    const auto data = run(a, b);
    return numericOnly(data) && !data.contains("wordplay");
  };
  CHECK(rejected(question, {line(1., 2., "No folders here.")}));
  CHECK(rejected({line(160., 162., "Where is the office?")}, reply));
  CHECK(rejected({line(160., 162., "Did you order supplies")}, reply));
  CHECK(rejected(outgoing, {line(1., 3., "Put the telescope away.")}));
  CHECK(rejected({line(160., 162., "Please wait until tonight.")}, {line(1., 3., "Tonight looks busy.")}));
  CHECK(rejected({line(160., 162., "[Telescope]")}, incoming));
  CHECK(rejected({line(160., 162., "telescope")}, {line(1., 3., "Telescope")}));
  CHECK(rejected({line(100., 105., "Check the telescope.")}, incoming));
  CHECK(rejected({line(178., 181., "Check the telescope.")}, incoming));
  CHECK(rejected({line(171., 173., "Check the telescope."), line(173., 175., "Order parts.")}, incoming));
  CHECK(rejected(outgoing, {line(86., 88., "Telescope inventory.")}));
  CHECK(rejected(outgoing, {line(8., 10., "Telescope inventory."), line(8., 10., "Books.")}));
  CHECK(rejected({line(174., 174., "Check the telescope.")}, incoming));
  CHECK(run(single({159., 160.}), incoming)["outgoingLines"].toArray() == single({159., 160.}));
  CHECK(rejected(single({159., 160.}), incoming));
  CHECK(rejected({QJsonArray{"invalid", 170., "telescope"}, QJsonArray{}, "invalid"}, incoming));
  CHECK(rejected({}, {}));
  QJsonArray many;
  for (int i = 0; i < 16; ++i)
    many.append(line(120.+3*i, 122.+3*i, "Test the telescope."));
  CHECK(run(many, incoming)["wordplay"].toArray().size() <= 6);

  const QJsonArray sections{
      line(1., 1., "[Verse 1]"), line(2., 4., "File the invoices"), line(4., 6., "Check the inventory"),
      line(6., 6., "[Chorus: Assistant]"), line(6., 8., "Clear the printer!"), line(8., 10., "Collect the copies"),
      line(14., 14., "[Verse 2]"), line(14., 16., "Archive the originals"),
      line(18., 18., "[Refrain]"), line(18., 20., "CLEAR THE PRINTER"), line(20., 22., "Collect the copies.")};
  const auto structured = run(sections, sections);
  CHECK(numericOnly(structured));
  const auto phrases = structured["incomingPhrases"].toArray();
  CHECK(phrases == structured["outgoingPhrases"].toArray());
  CHECK(phrases.size() == 4);
  CHECK(phrases.at(0).toArray().at(2).toDouble() == 0.);
  const auto hook = phrases.at(1).toArray();
  CHECK(hook.at(0).toDouble() == 6. && hook.at(1).toDouble() == 10.);
  CHECK(hook.at(2).toDouble() > .8 && hook.at(3).toDouble() > .7);
  CHECK(phrases.at(3).toArray().at(2) == hook.at(2));

  const QJsonArray unlabeled{
      line(2., 4., "Open the spreadsheet"), line(4., 6., "Choose a worksheet"),
      line(8., 10., "Read the cells"), line(10., 12., "Add the columns"),
      line(16., 18., "Open the spreadsheet."), line(18., 20., "Choose a worksheet.")};
  const auto inferred = run(unlabeled, {})["outgoingPhrases"].toArray();
  CHECK(inferred.size() == 3);
  CHECK(inferred.at(0).toArray().at(2).toDouble() > inferred.at(1).toArray().at(2).toDouble());
  CHECK(inferred.at(1).toArray().at(3).toDouble() > .7);
  const auto shortLines = run({}, {line(2., 3., "Oh oh"), line(3., 4., "Oh oh"), line(20., 21., "Oh oh")});
  CHECK(shortLines["incomingPhrases"].toArray().at(0).toArray().at(2).toDouble() == 0.);
  CHECK(run({line(3., 5., "One label"), line(3., 5., "Another label")}, {})["outgoingPhrases"].toArray().isEmpty());
  CHECK(run({line(1., 2., "[Chorus]"), line(4., 4., "Untimed"), line(9., 31., "Long caption")}, {})
            ["outgoingPhrases"].toArray().isEmpty());

  auto cached = run({}, {});
  int reads = 0;
  bool ready = false;
  const auto read = [&](const QString &id) {
    ++reads;
    return id == "left" ? outgoing : ready ? incoming : QJsonArray{};
  };
  djwords::refresh(cached, read, "left", "right", 180.);
  CHECK(cached == run(outgoing, {}));
  CHECK(reads == 2);
  djwords::refresh(cached, read, "left", "right", 180.);
  CHECK(reads == 3);
  ready = true;
  djwords::refresh(cached, read, "left", "right", 180.);
  CHECK(cached == linked && reads == 5);
  djwords::refresh(cached, read, "left", "right", 180.);
  CHECK(reads == 5);
  djwords::append(cached, {}, {}, 180.);
  CHECK(cached == run({}, {}));
  std::cout << "PASS local wordplay, phrase groups, repeated hooks, cache refresh and numeric-only cues\n";
}
