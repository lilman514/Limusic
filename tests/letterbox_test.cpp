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

#include "playback/letterbox.h"
#include <QPainter>
#include <QTest>

namespace {

// A 1920x1080 frame of black with a mid-grey picture inside `content` (pixels).
QImage frame(const QRect &content) {
  QImage image(1920, 1080, QImage::Format_RGB32);
  image.fill(Qt::black);
  QPainter(&image).fillRect(content, QColor(120, 110, 100));
  return image;
}

bool near(double a, double b) { return qAbs(a - b) < 0.02; }

} // namespace

class LetterboxTest : public QObject {
  Q_OBJECT

private slots:
  void stopsOnlyWhenTheWholeFrameIsAccountedFor() {
    QVERIFY(!letterbox::complete({}));
    const auto first = letterbox::accumulate({}, QRectF(0.001, 0.12, 0.998, 0.879));
    QVERIFY(!letterbox::complete(first));
    const auto full = letterbox::accumulate(first, QRectF(0, 0.001, 1, 0.9));
    QVERIFY(letterbox::complete(full));
    QCOMPARE(letterbox::accumulate(full, QRectF(0.2, 0.2, 0.6, 0.6)), full);
  }

  void findsBakedInLetterbox() {
    // 2.39:1 picture inside a 16:9 frame.
    const QRectF rect = letterbox::contentRect(frame(QRect(0, 138, 1920, 804)));
    QVERIFY(near(rect.top(), 138.0 / 1080));
    QVERIFY(near(rect.height(), 804.0 / 1080));
    QVERIFY(near(rect.width(), 1.0));
  }

  void findsPillarbox() {
    // 4:3 picture inside a 16:9 frame.
    const QRectF rect = letterbox::contentRect(frame(QRect(240, 0, 1440, 1080)));
    QVERIFY(near(rect.left(), 240.0 / 1920));
    QVERIFY(near(rect.width(), 1440.0 / 1920));
    QVERIFY(near(rect.height(), 1.0));
  }

  void keepsNarrowEncodedBars() {
    // A 1920x1080 video with 40 black columns on each side.
    const auto crop = letterbox::accumulate({}, letterbox::contentRect(frame({40, 0, 1840, 1080})));
    QVERIFY(!letterbox::complete(crop));
    QVERIFY(crop.left() * 1920 >= 40 && crop.left() * 1920 <= 44);
    QVERIFY(crop.right() * 1920 <= 1880 && crop.right() * 1920 >= 1876);
    QCOMPARE(crop.height(), 1.0);
    // Preserve the measured edges when one side of the next scene is in shadow.
    QCOMPARE(letterbox::accumulate(crop, letterbox::contentRect(frame({410, 0, 1470, 1080}))), crop);
    const auto full = letterbox::contentRect(frame({0, 0, 1920, 1080}));
    QCOMPARE(full, QRectF(0, 0, 1, 1));
    QCOMPARE(letterbox::accumulate(crop, full), full);
  }

  void keepsThinHorizontalBars() {
    const auto crop = letterbox::accumulate({}, letterbox::contentRect(frame({0, 10, 1920, 1060})));
    QCOMPARE(crop.width(), 1.0);
    QVERIFY(crop.top() * 1080 >= 10 && crop.top() * 1080 <= 14);
    QVERIFY(crop.bottom() * 1080 <= 1070 && crop.bottom() * 1080 >= 1066);
  }

  void ignoresDarkScenes() {
    QVERIFY(letterbox::contentRect(frame(QRect())).isNull());
    // A lamp in a dark room is not a picture boundary.
    QVERIFY(letterbox::contentRect(frame(QRect(800, 450, 300, 200))).isNull());
  }

  void accumulatesAndSnapsToEdges() {
    QRectF rect = letterbox::accumulate({}, QRectF(0.001, 0.13, 0.998, 0.70));
    QCOMPARE(rect.left(), 0.0);
    QCOMPARE(rect.right(), 1.0);
    QVERIFY(near(rect.top(), 0.13));
    rect = letterbox::accumulate(rect, QRectF(0.2, 0.12, 0.5, 0.76));
    QVERIFY(near(rect.top(), 0.12));
    QVERIFY(near(rect.bottom(), 0.88));
    // A dark sample leaves what was seen untouched.
    QCOMPARE(letterbox::accumulate(rect, QRectF()), rect);
  }
};

QTEST_MAIN(LetterboxTest)
#include "letterbox_test.moc"
