// SPDX-License-Identifier: AGPL-3.0-or-later
#include "best_mix_controller.h"
#include "integrations/apple_music.h"
#include "integrations/catalog_source.h"
#include "playlist_selection.h"
#include <QTimer>

namespace {
QString songKey(const QVariantMap &track) {
  const auto appleId = track.value("appleId").toString();
  if (!appleId.isEmpty()) return appleId;
  const auto id = track.value("id").toString();
  const auto prefix = QStringLiteral("am.songs.");
  return id.startsWith(prefix) ? id.mid(prefix.size()) : QString();
}
} // namespace

void BestMixController::setAppleMusic(AppleMusic *account, CatalogSource *source) {
  m_account = account;
  m_catalog = source;
}

void BestMixController::appleOrder() {
  if (!m_account || !m_account->connected() || !m_catalog || !m_catalog->apple()) {
    fail(tr("Connect Apple Music to sort this queue by tempo."));
    return;
  }
  QStringList keys{songKey(m_current)};
  for (const auto &row : m_snapshot) keys.append(songKey(row.toMap()));
  m_total = keys.size();
  const auto revision = m_revision;
  QTimer::singleShot(30000, this, [this, revision] {
    if (m_busy && m_revision == revision) fail(tr("Apple Music analysis timed out."));
  });
  emit changed();
  QPointer<BestMixController> self(this);
  m_account->audioAnalysis(keys, [self, keys, revision](const QJsonObject &page, const QString &) {
    if (!self || !self->m_busy || self->m_revision != revision) return;
    if (!self->m_catalog || !self->m_catalog->apple() || !self->m_account || !self->m_account->connected()) {
      self->cancel();
      return;
    }
    const auto songs = page.value("items").toObject();
    const auto tempo = [&songs](const QString &key) {
      const auto field = songs.value(key).toObject().value("bpm");
      const auto bpm = field.isDouble() ? field.toDouble() : field.toObject().value("main").toDouble();
      return playlist_selection::closestPulse(bpm, 0);
    };
    QList<double> tempos;
    int available = 0;
    for (int i = 1; i < keys.size(); ++i) {
      const auto bpm = tempo(keys.at(i));
      tempos.append(bpm);
      if (bpm <= 0) continue;
      ++available;
      const auto id = self->m_snapshot.at(i - 1).toMap().value("id").toString();
      self->m_tempos.insert(id, bpm);
    }
    if (available < 2) {
      self->fail(tr("Apple Music did not provide enough tempo information to sort this queue."));
      return;
    }
    self->m_downloaded = self->m_total;
    self->publish(playlist_selection::byTempo(tempo(keys.first()), tempos));
  });
}
