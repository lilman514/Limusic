// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "app_icon.h"
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

class ArtworkLogo : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QColor tint READ tint WRITE setTint NOTIFY tintChanged)

public:
    QColor tint() const { return m_tint; }

    void setTint(const QColor &color) {
        if (color.rgba() == m_tint.rgba()) return;
        m_tint = color;
        update();
        emit tintChanged();
    }

    void paint(QPainter *painter) override { drawAppLogo(painter, boundingRect(), m_tint); }

signals:
    void tintChanged();

private:
    QColor m_tint{Qt::transparent};
};
