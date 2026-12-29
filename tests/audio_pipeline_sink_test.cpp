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
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE. See the GNU Affero General Public License for more
 * details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with Orchard. If not, see <https://www.gnu.org/licenses/>.
 */

#include "playback/audio_pipeline.h"
#include "playback/output_health.h"

#include <QAudioSink>
#include <QMediaPlayer>
#include <cmath>
#include <random>
#include <QtTest>

// Qt offers no way to fail a real sink on demand, so failures enter at sinkFailed().
class AudioPipelineSinkTest final : public QObject {
  Q_OBJECT
private slots:
  void soundtrackOverlap_data() {
    QTest::addColumn<int>("lag");
    QTest::newRow("incoming behind") << 834;
    QTest::newRow("incoming ahead") << -735;
    QTest::newRow("in phase") << 0;
  }

  void soundtrackOverlap() {
    QFETCH(int, lag);
    QMediaPlayer album, video;
    AudioPipeline pipe;
    pipe.setCurrentPlayer(&album);
    QVERIFY(pipe.beginCrossfade(&video, "song", 0.38, true));
    constexpr int frames = 24000;
    std::mt19937 rng(98);
    std::vector<float> signal(frames + 4000);
    for (auto &value : signal)
      value = float(rng() % 1000) / 1000.f - 0.5f;
    auto render = [&](QByteArray &bytes, int offset) {
      bytes.resize(frames * AudioPipeline::kFrameBytes);
      auto *dst = reinterpret_cast<float *>(bytes.data());
      for (int i = 0; i < frames; ++i)
        dst[2*i] = dst[2*i+1] = signal[i + 2000 - offset];
    };
    render(pipe.m_crossfadeOutgoingPending, 0);
    render(pipe.m_crossfadeIncomingPending, lag);
    pipe.mixCrossfadePending();
    QCOMPARE(pipe.m_currentPlayer, &video);
    QCOMPARE(pipe.m_pending.size(), (frames - lag) * AudioPipeline::kFrameBytes);
    const auto *out = reinterpret_cast<const float *>(pipe.m_pending.constData());
    for (int i = 0; i < frames - lag; ++i)
      QVERIFY(std::abs(out[2*i] - signal[i + 2000]) < 0.0001);
  }

  void stalledSoundtrackKeepsTheCurrentAudio() {
    QMediaPlayer album, video;
    AudioPipeline pipe;
    pipe.setCurrentPlayer(&album);
    QVERIFY(pipe.beginCrossfade(&video, "song", 0.38, true));
    QByteArray original(6144 * AudioPipeline::kFrameBytes, 0);
    pipe.m_crossfadeOutgoingPending = original;
    pipe.m_crossfadeIncomingPending = QByteArray(128 * AudioPipeline::kFrameBytes, 0);
    pipe.mixCrossfadePending();
    QCOMPARE(pipe.m_pending, original);
    QCOMPARE(pipe.m_currentPlayer, &album);
    QVERIFY(pipe.cancelCrossfade());
    QCOMPARE(pipe.m_pending, original);
  }

  void unrelatedSoundtracksBlendBriefly() {
    QMediaPlayer album, video;
    AudioPipeline pipe;
    pipe.setCurrentPlayer(&album);
    QVERIFY(pipe.beginCrossfade(&video, "song", 0.38, true));
    for (int i = 0; i < 6400; ++i) {
      const float a[] = {0.5f, 0}, b[] = {0, i % 2 ? 0.5f : -0.5f};
      pipe.m_crossfadeOutgoingPending.append(reinterpret_cast<const char *>(a), sizeof(a));
      pipe.m_crossfadeIncomingPending.append(reinterpret_cast<const char *>(b), sizeof(b));
    }
    pipe.mixCrossfadePending();
    QCOMPARE(pipe.m_currentPlayer, &video);
    const auto *out = reinterpret_cast<const float *>(pipe.m_pending.constData());
    QVERIFY(out[0] > 0.49f && std::abs(out[1]) < 0.01f);
    QVERIFY(out[5760] > 0.3f && std::abs(out[5761]) > 0.3f);
    QCOMPARE(out[12000], 0.f);
    QCOMPARE(std::abs(out[12001]), 0.5f);
  }

  void timersFollowPlayback() {
    AudioPipeline pipeline;
    QVERIFY(!pipeline.m_flushTimer.isActive());
    QVERIFY(!pipeline.m_meterTimer.isActive());
    for (int pass = 0; pass < 2; ++pass) {
      pipeline.setPlaying(true);
      QVERIFY(pipeline.m_flushTimer.isActive());
      QVERIFY(pipeline.m_meterTimer.isActive());
      QSignalSpy levels(&pipeline, &AudioPipeline::metersChanged);
      QTRY_VERIFY(!levels.isEmpty());
      pipeline.setPlaying(false);
      QVERIFY(!pipeline.m_flushTimer.isActive());
      QVERIFY(!pipeline.m_meterTimer.isActive());
      QCOMPARE(levels.last().at(1).value<QList<float>>(), QList<float>(10, 0.0f));
      levels.clear();
      QTest::qWait(120);
      QVERIFY(levels.isEmpty());
    }
  }

  void failedSinkIsRebuiltWhilePlaying() {
    AudioPipeline pipeline;
    pipeline.setPlaying(true);
    const auto *dead = pipeline.m_sink.get();
    QVERIFY(dead);
    pipeline.m_sinkRetryTimer.stop();
    const int failures = OutputHealth::sinkFailures;
    pipeline.m_pending = QByteArray(64, 'a');
    pipeline.sinkFailed();
    QCOMPARE(pipeline.m_sinkDevice, nullptr);
    QCOMPARE(int(OutputHealth::sinkFailures), failures + 1);
    QVERIFY(pipeline.m_sinkRetryTimer.isActive());
    QTRY_VERIFY(pipeline.m_sink.get() != dead);
    QCOMPARE(pipeline.m_pending, QByteArray(64, 'a'));
  }

  void pausedSinkWaitsForPlayback() {
    AudioPipeline pipeline;
    pipeline.setPlaying(true);
    pipeline.setPlaying(false);
    pipeline.m_sinkRetryTimer.stop();
    const auto *dead = pipeline.m_sink.get();
    pipeline.sinkFailed();
    QVERIFY(!pipeline.m_sinkRetryTimer.isActive());
    QTest::qWait(AudioPipeline::kSinkRetryMinMs * 2);
    QCOMPARE(pipeline.m_sink.get(), dead);
    pipeline.setPlaying(true);
    QVERIFY(pipeline.m_sink.get() != dead);
  }

  void pausingCancelsAPendingRetry() {
    AudioPipeline pipeline;
    pipeline.setPlaying(true);
    pipeline.sinkFailed();
    QVERIFY(pipeline.m_sinkRetryTimer.isActive());
    pipeline.setPlaying(false);
    QVERIFY(!pipeline.m_sinkRetryTimer.isActive());
  }

  void retriesBackOffToACap() {
    AudioPipeline pipeline;
    pipeline.setPlaying(true);
    pipeline.m_sinkRetryMs = AudioPipeline::kSinkRetryMinMs;
    for (int attempt = 0; attempt < 8; ++attempt)
      pipeline.sinkFailed();
    QCOMPARE(pipeline.m_sinkRetryMs, AudioPipeline::kSinkRetryMaxMs);
    QCOMPARE(pipeline.m_sinkRetryTimer.interval(), AudioPipeline::kSinkRetryMaxMs);
  }

  void cleanStopIsNotAFailure() {
    AudioPipeline pipeline;
    pipeline.setPlaying(true);
    if (pipeline.m_sink->error() != QtAudio::NoError)
      QSKIP("No usable audio output on this machine");
    const auto *device = pipeline.m_sinkDevice.data();
    const int failures = OutputHealth::sinkFailures;
    pipeline.onSinkStateChanged(QtAudio::StoppedState);
    QCOMPARE(pipeline.m_sinkDevice, device);
    QCOMPARE(int(OutputHealth::sinkFailures), failures);
    QVERIFY(!pipeline.m_sinkRetryTimer.isActive());
  }

  void flushingPausedPlaybackReleasesTheWriterUntilPlaybackResumes() {
    AudioPipeline pipeline;
    pipeline.setPlaying(true);
    if (!pipeline.m_sinkDevice)
      QSKIP("No usable audio output on this machine");
    pipeline.setPlaying(false);
    pipeline.flush();
    QVERIFY(!pipeline.m_sinkDevice);
    QCOMPARE(pipeline.m_sink->state(), QtAudio::StoppedState);
    pipeline.setPlaying(true);
    QVERIFY(pipeline.m_sinkDevice);
  }
};

QTEST_MAIN(AudioPipelineSinkTest)
#include "audio_pipeline_sink_test.moc"
