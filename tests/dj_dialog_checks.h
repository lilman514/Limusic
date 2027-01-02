// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <QPointer>
#include <QDir>
#include <QImage>
#include <QKeyEvent>

static bool verifyDjSongMenu(QQmlEngine &engine, QTextStream &output, const QVariantMap &song) {
  QQmlComponent host(&engine);
  host.setData(R"(
    import QtQuick
    Window {
      width: 640; height: 600; visible: true
      property string selectedId
      function openSongDj(track) { selectedId = track.id }
    }
  )", QUrl());
  std::unique_ptr<QObject> scene(host.create());
  auto *window = qobject_cast<QQuickWindow *>(scene.get());
  if (!window) { output << host.errorString(); return false; }
  QQmlComponent component(&engine, QUrl("qrc:/qt/qml/Orchard/app/qml/components/MediaMenu.qml"));
  std::unique_ptr<QObject> menu(component.createWithInitialProperties({
      {"parent", QVariant::fromValue(window->contentItem())}, {"media", song}}));
  if (!menu) { output << component.errorString(); return false; }
  QMetaObject::invokeMethod(menu.get(), "open");
  QCoreApplication::processEvents();
  auto *action = menu->findChild<QQuickItem *>("startSongDjSession");
  if (!action || !action->isVisible() || !action->isEnabled()) {
    output << "Song DJ action was unavailable.\n";
    return false;
  }
  QMetaObject::invokeMethod(action, "click");
  QCoreApplication::processEvents();
  if (window->property("selectedId") != song.value("id")) return false;
  auto local = song;
  local.insert("id", "local:1");
  menu->setProperty("media", local);
  QMetaObject::invokeMethod(menu.get(), "open");
  QCoreApplication::processEvents();
  return !action->isVisible();
}

static bool verifyDjPlaylist(QQmlEngine &engine, QTextStream &output) {
  const auto song = [](const QString &id) {
    return QVariantMap{{"id", id}, {"mixGenre", "House"}, {"title", id}, {"artist", "Artist"}};
  };
  const QVariantList tracks{song("A"), song("B"), song("C"), song("D"), song("E")};
  const auto group = playlist_selection::select(tracks, 10, [](const QString &id) {
    if (id == "E") return QJsonObject{};
    return QJsonObject{{"bpm", id == "C" ? 97 : id == "B" ? 63 : 124},
                       {"subBassRatio", id == "D" ? -0.9 : 0.2}};
  });
  if (group.size() != 2 || group.at(1).toMap().value("mixBpm").toInt() != 126) return false;
  QQmlComponent mock(&engine);
  mock.setData(R"(
    import QtQuick
    QtObject {
      property var mixPreview: []
      property int mixReady: 0
      property bool mixStems: true
      function startDjPreview() { return startDjSession(mixPreview, true, false) }
      property string mixStatus: ""
      property bool mixBusy: false
      property bool crossfadeActive: false
      property bool djSessionActive: false
      property bool djSessionFrozen: false
      property string djSearchStatus: "Checking 8 candidates…"
      property var djSessionTransition: ({})
      function rateDjTransition(score) {
        djSessionTransition = Object.assign({}, djSessionTransition, {vote: score})
      }
      function rateDjFactor(id, factor, score) {
        if (djSessionTransition.id !== id) return
        const scores = Object.assign({}, djSessionTransition.factors || {})
        if (score) scores[factor] = score
        else delete scores[factor]
        djSessionTransition = Object.assign({}, djSessionTransition, {factors: scores})
      }
      property bool controlling: false
      property var djSessionTracks: []
      property var savedDjSets: []
      property int started: 0
      property int saves: 0
      property int writes: 0
      property string seedId
      function cancelMix() { mixPreview = []; mixReady = 0 }
      function previewMix(tracks, genres, limit, discover, singleSong) {
        if (!discover || genres.length || limit !== 40) return
        if (!singleSong) { mixPreview = tracks; return }
        if (tracks.length !== 1) return
        seedId = tracks[0].id
        mixReady = 1
        mixPreview = [Object.assign({}, tracks[0], {djConsidered: 64, djAnalyzed: 2, djAssessed: 1,
          djBeatmatches: 1, djAlternates: [{id:"DEFGHIJKLMN", title:"Fourth"}]}),
          {id:"BCDEFGHIJKL", title:"Afterglow", artist:"April", djReason:"House remix", djPreviewRemix:true},
          {id:"CDEFGHIJKLM", title:"Moonlit", artist:"Vesper", djReason:"Related pick"}]
      }
      function createMix(title) { writes++ }
      function startDjSession(items, discover, frozen) {
        if (!discover || frozen || items.length !== 2) return false
        djSessionTracks = items
        djSessionActive = true
        started++
        return true
      }
      function saveDjSet(title, items) {
        if (!title || items.length !== 2) return false
        savedDjSets = [{id:"local", title:title, count:items.length}]
        saves++
        return true
      }
    }
  )", QUrl());
  std::unique_ptr<QObject> library(mock.create());
  if (!library) return false;
  for (const auto *name : {"OrchardLibrary", "OrchardPlayback", "OrchardConnect"})
    engine.rootContext()->setContextProperty(name, library.get());
  engine.rootContext()->setContextProperty("OrchardAppearance",
      QVariantMap{{"popupColor", "#202820"}, {"accent", "#80b080"}});
  engine.rootContext()->setContextProperty("OrchardNetwork", QVariantMap{{"offline", false}});
  engine.rootContext()->setContextProperty("OrchardAuth", QVariantMap{{"isSignedIn", true}});
  engine.rootContext()->setContextProperty("OrchardHome", QVariantMap{{"homeSource", "youtube"}});
  engine.rootContext()->setContextProperty("OrchardDownloads", QVariantMap{{"revision", -1}});
  const QVariantMap seed{{"id", "ABCDEFGHIJK"}, {"type", "song"}, {"title", "Daybreak (House Remix)"}, {"artist", "Aster"}};
  if (!verifyDjSongMenu(engine, output, seed)) return false;
  QQuickWindow window;
  window.setColor(QColor("#21251e"));
  window.resize(680, 640);
  window.show();
  const auto capture = [&](const QString &stage) {
    const auto path = qEnvironmentVariable("LIMUSIC_DJ_PREVIEW_DIR");
    if (path.isEmpty()) return;
    QEventLoop wait;
    QTimer::singleShot(350, &wait, &QEventLoop::quit);
    wait.exec();
    window.grabWindow().save(QDir(path).filePath(stage + ".png"));
  };
  for (const auto &qml : {"DjSessionButton", "DjTransitionNotice"}) {
    QQmlComponent item(&engine, QUrl(QString("qrc:/qt/qml/Orchard/app/qml/components/player/%1.qml").arg(qml)));
    if (item.isError()) { output << item.errorString(); return false; }
    if (QLatin1String(qml) != QLatin1String("DjTransitionNotice")) continue;
    std::unique_ptr<QObject> notice(item.createWithInitialProperties({
        {"parent", QVariant::fromValue(window.contentItem())}}));
    auto *panel = qobject_cast<QQuickItem *>(notice.get());
    if (!panel) { output << item.errorString(); return false; }
    library->setProperty("djSessionActive", true);
    library->setProperty("djSessionTransition", QVariantMap{
        {"id", "mix1"}, {"from", song("Daybreak")}, {"to", song("Afterglow")}, {"vote", 0}});
    QEventLoop settle;
    QTimer::singleShot(225, &settle, &QEventLoop::quit);
    settle.exec();
    if (!panel->isVisible() || panel->property("rating").toInt() != 0) return false;
    const auto find = [](auto &&self, QQuickItem *item, const QString &name) -> QQuickItem * {
      if (item->objectName() == name) return item;
      for (auto *child : item->childItems())
        if (auto *control = self(self, child, name)) return control;
      return nullptr;
    };
    auto *first = find(find, panel, QStringLiteral("djRating1"));
    auto *last = find(find, panel, QStringLiteral("djRating5"));
    auto *close = find(find, panel, QStringLiteral("dismissDjRating"));
    if (!first || !last || !close) return false;
    for (int value : {1, 2, 3, 5, 4}) {
      auto *star = find(find, panel, QString("djRating%1").arg(value));
      if (!star || !star->isVisible() || !QMetaObject::invokeMethod(star, "click") ||
          panel->property("rating").toInt() != value || !star->property("selected").toBool()) {
        output << "Could not set DJ transition rating " << value << '\n';
        return false;
      }
    }
    const auto starFor = [&](const QString &factor, int score) {
      return find(find, panel, QString("djRating%1%2").arg(factor).arg(score));
    };
    int score = 1;
    for (const auto *key : {"timing", "energy", "vocals", "blend"}) {
      auto *star = starFor(key, score++);
      if (!star || !star->isVisible() || !QMetaObject::invokeMethod(star, "click") ||
          !star->property("selected").toBool() || panel->property("rating").toInt() != 4) return false;
    }
    auto *vocal = starFor("vocals", 3);
    if (!QMetaObject::invokeMethod(vocal, "click") || vocal->property("selected").toBool()) return false;
    QKeyEvent five(QEvent::KeyPress, Qt::Key_5, Qt::NoModifier);
    QCoreApplication::sendEvent(vocal, &five);
    if (!starFor("vocals", 5)->property("selected").toBool() ||
        !starFor("timing", 1)->property("selected").toBool()) return false;
    capture("rating-4");
    window.resize(330, 300);
    QCoreApplication::processEvents();
    if (!panel->property("compact").toBool() || first->mapToItem(panel, QPointF()).x() < 0 ||
        last->mapToItem(panel, QPointF()).x() + last->width() > panel->width()) return false;
    auto *bottom = starFor("blend", 5);
    const auto edge = bottom->mapToItem(window.contentItem(), QPointF(bottom->width(), bottom->height()));
    if (panel->y() < 0 || edge.x() > window.width() || edge.y() > window.height()) return false;
    capture("rating-compact");
    if (!QMetaObject::invokeMethod(find(find, panel, QStringLiteral("djRating4")), "click") ||
        panel->property("rating").toInt() != 0) return false;
    QKeyEvent digit(QEvent::KeyPress, Qt::Key_3, Qt::NoModifier);
    QCoreApplication::sendEvent(first, &digit);
    if (panel->property("rating").toInt() != 3) return false;
    if (!QMetaObject::invokeMethod(close, "click") || panel->property("showing").toBool()) return false;
    library->setProperty("djSessionActive", false);
    library->setProperty("djSessionTransition", QVariantMap{
        {"id", "playlist-mix"}, {"playlist", true}, {"from", song("Daybreak")},
        {"to", song("Afterglow")}, {"vote", 3}});
    if (starFor("vocals", 5)->property("selected").toBool() ||
        !QMetaObject::invokeMethod(starFor("timing", 4), "click") ||
        !starFor("timing", 4)->property("selected").toBool() || panel->property("rating").toInt() != 3) return false;
    if (!panel->property("showing").toBool() || !panel->isEnabled() ||
        !QMetaObject::invokeMethod(last, "click") || panel->property("rating").toInt() != 5) return false;
    library->setProperty("djSessionTransition", QVariantMap{});
    if (panel->isEnabled() || panel->property("showing").toBool()) return false;
    window.resize(680, 640);
  }
  QQmlComponent component(&engine,
      QUrl("qrc:/qt/qml/Orchard/app/qml/views/playlist/DjPlaylistDialog.qml"));
  {
    std::unique_ptr<QObject> single(component.createWithInitialProperties({
        {"parent", QVariant::fromValue(window.contentItem())}, {"sourceName", seed.value("title")},
        {"singleSong", true}, {"tracks", QVariantList{seed}}}));
    if (!single) { output << component.errorString(); return false; }
    QMetaObject::invokeMethod(single.get(), "open");
    QCoreApplication::processEvents();
    auto *filters = single->findChild<QQuickItem *>("djFilters");
    if (!filters || !filters->isVisible() || !single->property("reviewing").toBool()) return false;
    QMetaObject::invokeMethod(filters, "click");
    QCoreApplication::processEvents();
    auto *find = single->findChild<QQuickItem *>("previewDjMix");
    if (!find || !find->isEnabled() || !find->isVisible()) return false;
    capture("song");
    QMetaObject::invokeMethod(find, "click");
    QCoreApplication::processEvents();
    if (library->property("seedId") != seed.value("id") || !single->property("reviewing").toBool()) return false;
    auto *notice = single->findChild<QQuickItem *>("djPlayNotice");
    if (!notice || !notice->isVisible() || !notice->property("text").toString().contains("Auto Mix") ||
        !notice->property("text").toString().contains("only after its stem mix is ready")) return false;
    auto *summary = single->findChild<QQuickItem *>("djPreviewSummary");
    if (!summary || !summary->property("text").toString().contains("Stem mix ready")) return false;
    capture("song-preview");
    auto *list = single->findChild<QQuickItem *>("djPreviewSongs");
    if (!list || list->property("count").toInt() != 2) return false;
    single->setProperty("showPool", true);
    QCoreApplication::processEvents();
    if (list->property("count").toInt() != 1) return false;
    single->setProperty("showPool", false);
    QCoreApplication::processEvents();
    QMetaObject::invokeMethod(list, "forceLayout");
    auto *first = list->property("currentItem").value<QQuickItem *>();
    auto *remove = first ? first->findChild<QQuickItem *>("removeDjPick") : nullptr;
    if (!first || !first->property("pinned").toBool() || !remove || remove->isVisible() || remove->isEnabled()) {
      output << "Missing pinned DJ starter.\n"; return false;
    }
    list->setProperty("currentIndex", 1);
    QMetaObject::invokeMethod(list, "forceLayout");
    auto *next = list->property("currentItem").value<QQuickItem *>();
    bool labeled = false;
    if (next) for (auto *item : next->findChildren<QQuickItem *>())
      if (item->property("text").toString() == "Stem mix ready" && item->isVisible()) labeled = true;
    if (!labeled) { output << "Missing verified stem label.\n"; return false; }
  }
  QPointer<QObject> dialog(component.createWithInitialProperties({
      {"parent", QVariant::fromValue(window.contentItem())}, {"sourceName", "Liked Songs"}, {"tracks", group}}));
  if (!dialog) {
    for (const auto &error : component.errors()) output << error.toString() << '\n';
    return false;
  }
  QMetaObject::invokeMethod(dialog.data(), "open");
  QCoreApplication::processEvents();
  auto *preview = dialog->findChild<QQuickItem *>("previewDjMix");
  auto *confirm = dialog->findChild<QQuickItem *>("confirmDjMix");
  if (!preview || !confirm || !preview->isVisible() || confirm->isVisible()) return false;
  capture("start");
  QMetaObject::invokeMethod(preview, "click");
  QCoreApplication::processEvents();
  if (library->property("writes").toInt() || !confirm->isVisible() || !confirm->isEnabled()) return false;
  auto *notice = dialog->findChild<QQuickItem *>("djPlayNotice");
  if (!notice || !notice->isVisible() || !notice->property("text").toString().contains("download audio")) return false;
  auto *summary = dialog->findChild<QQuickItem *>("djPreviewSummary");
  if (!summary || !summary->property("text").toString().contains("No stem mix ready yet") ||
      confirm->property("text") != "Play while searching" ||
      !notice->property("text").toString().contains("start empty")) return false;
  library->setProperty("mixStems", false);
  QCoreApplication::processEvents();
  if (!notice->property("text").toString().contains("Beatmatches only")) return false;
  library->setProperty("mixStems", true);
  QCoreApplication::processEvents();
  capture("preview");
  QMetaObject::invokeMethod(confirm, "click");
  delete dialog.data();
  if (library->property("started").toInt() != 1 || library->property("saves").toInt() != 0) return false;
  std::unique_ptr<QObject> current(component.createWithInitialProperties({
      {"parent", QVariant::fromValue(window.contentItem())}, {"page", "session"}}));
  if (!current) return false;
  QMetaObject::invokeMethod(current.get(), "open");
  QCoreApplication::processEvents();
  auto *save = current->findChild<QQuickItem *>("saveDjSet");
  if (!save || !save->isVisible() || !save->isEnabled()) return false;
  auto *status = current->findChild<QQuickItem *>("djPlayNotice");
  if (!status || !status->isVisible() || status->property("text") != library->property("djSearchStatus")) return false;
  library->setProperty("djSearchStatus", "Stem mix ready");
  if (status->property("text") != library->property("djSearchStatus")) return false;
  capture("playing");
  library->setProperty("djSessionFrozen", true);
  if (status->isVisible()) return false;
  QMetaObject::invokeMethod(save, "click");
  capture("saved");
  if (library->property("writes").toInt() || library->property("saves").toInt() != 1) return false;
  return current->property("page").toString() == "saved";
}
