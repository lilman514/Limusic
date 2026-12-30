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

#include "app_icon.h"
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace {
QColor mix(const QColor &a, const QColor &b, float t)
{
    return QColor::fromRgbF(std::lerp(a.redF(), b.redF(), t),
                            std::lerp(a.greenF(), b.greenF(), t),
                            std::lerp(a.blueF(), b.blueF(), t));
}

double luminance(const QColor &c)
{
    const auto linear = [](double v) {
        return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
    };
    return .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
}

// Lift only dark artwork so the fixed ink stays readable against the whole tile.
QColor readable(const QColor &tint)
{
    if (luminance(tint) >= .25) return tint;
    float lo = 0.f, hi = 1.f;
    for (int i = 0; i < 10; ++i) {
        const float t = (lo + hi) / 2;
        if (luminance(mix(tint, Qt::white, t)) < .25) lo = t;
        else hi = t;
    }
    return mix(tint, Qt::white, hi);
}
}

void drawAppLogo(QPainter *painter, const QRectF &bounds, const QColor &tint)
{
    const auto size = std::min(bounds.width(), bounds.height());
    if (size <= 0.) return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->translate(bounds.center() - QPointF(size / 2, size / 2));
    painter->scale(size / 128., size / 128.);
    const QRectF tile(0., 0., 128., 128.);
    if (!tint.isValid() || !tint.alpha()) {
        static const QImage original(QStringLiteral(":/qt/qml/Orchard/app/qml/assets/limusic.png"));
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->drawImage(tile, original);
        painter->restore();
        return;
    }

    const QColor base = readable(tint);
    QLinearGradient gradient(0., 0., 107.52, 128.);
    gradient.setColorAt(0., mix(base, Qt::white, .42f));
    gradient.setColorAt(.64, base);
    gradient.setColorAt(1., readable(mix(base, Qt::black, .13f)));
    painter->setPen(Qt::NoPen);
    painter->setBrush(gradient);
    painter->drawRoundedRect(tile, 32., 32.);

    // Keep the stroke geometry of assets/limusic.svg at every scale.
    QPainterPath mark;
    mark.moveTo(34., 32.);
    mark.lineTo(34., 86.);
    mark.quadTo(34., 96., 44., 96.);
    mark.lineTo(93., 96.);
    mark.moveTo(55., 51.);
    mark.lineTo(55., 70.);
    mark.moveTo(75., 32.);
    mark.lineTo(75., 70.);
    mark.moveTo(95., 45.);
    mark.lineTo(95., 60.);
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(QColor(16, 35, 34), 13., Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->drawPath(mark);
    painter->restore();
}

QIcon appIcon(const QColor &tint)
{
    QImage image(128, 128, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    drawAppLogo(&painter, image.rect(), tint);
    painter.end();
    return QIcon(QPixmap::fromImage(image));
}
