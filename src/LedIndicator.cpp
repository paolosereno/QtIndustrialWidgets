// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include <QtIndustrialWidgets/LedIndicator.h>

#include "internal/LedIndicator_p.h"

#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPaintEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QRadialGradient>
#include <QtGui/QLinearGradient>
#include <QtGui/QFontMetrics>
#include <QtCore/QTimer>
#include <algorithm>
#include <cmath>

namespace QtIndustrialWidgets {

namespace {

constexpr int kLabelFlags = Qt::AlignLeft | Qt::AlignVCenter;

// #221, #223: the box of the label as paintEvent() draws it (drawText() with kLabelFlags): the advance of the text,
// or more where the last glyph overhangs it, by the line height
QSizeF labelSize(const QFont &font, const QPaintDevice *device, const QString &text)
{
    return QFontMetricsF(font, device).boundingRect(QRectF(), kLabelFlags, text).size();
}

} // namespace

LedIndicator::LedIndicator(QWidget *parent)
    : QWidget(parent)
    , d_ptr(std::make_unique<LedIndicatorPrivate>())
{
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    d_ptr->m_offColor = calculateDefaultOffColor(d_ptr->m_onColor);

    connect(&d_ptr->m_blinkTimer, &QTimer::timeout, this, &LedIndicator::onBlinkTimeout);
}

LedIndicator::LedIndicator(const QColor &onColor, QWidget *parent)
    : LedIndicator(parent)
{
    setOnColor(onColor);
}

LedIndicator::~LedIndicator() = default;

bool LedIndicator::isOn() const { Q_D(const LedIndicator); return d->m_on; }
bool LedIndicator::isBlinking() const { Q_D(const LedIndicator); return d->m_blinking; }
int LedIndicator::blinkRateMs() const { Q_D(const LedIndicator); return d->m_blinkRateMs; }
QColor LedIndicator::onColor() const { Q_D(const LedIndicator); return d->m_onColor; }
QColor LedIndicator::offColor() const { Q_D(const LedIndicator); return d->m_offColor; }
QColor LedIndicator::bezelColor() const { Q_D(const LedIndicator); return d->m_bezelColor; }
bool LedIndicator::isBezelVisible() const { Q_D(const LedIndicator); return d->m_bezelVisible; }
bool LedIndicator::hasGlowEffect() const { Q_D(const LedIndicator); return d->m_glowEffect; }
LedIndicator::LedShape LedIndicator::shape() const { Q_D(const LedIndicator); return d->m_shape; }
QString LedIndicator::labelText() const { Q_D(const LedIndicator); return d->m_labelText; }
QColor LedIndicator::textColor() const { Q_D(const LedIndicator); return d->m_textColor; }
bool LedIndicator::isClickable() const { Q_D(const LedIndicator); return d->m_clickable; }



QSize LedIndicator::sizeHint() const
{
    if (!d_ptr->m_labelText.isEmpty()) {
        QFontMetrics fm(font());
        int textW = fm.horizontalAdvance(d_ptr->m_labelText);
        int textH = fm.height();
        return QSize(28 + 8 + textW + 4, std::max(28, textH + 4));
    }
    return QSize(28, 28);
}

// #221: with a label, the smallest lamp, the spacing and the whole text (measured as the paint draws it) between the
// two margins, and at least the line height of the text; without one, 16x16
QSize LedIndicator::minimumSizeHint() const
{
    if (d_ptr->m_labelText.isEmpty()) {
        return QSize(internal::kLedMinimumSide, internal::kLedMinimumSide);
    }
    d_ptr->m_minimumDpi = logicalDpiY();
    const QSizeF label = labelSize(font(), this, d_ptr->m_labelText);
    const double width = internal::kLedMargin + internal::kLedMinimumLamp + internal::kLedLabelSpacing + label.width()
                         + internal::kLedMargin;
    return QSize(static_cast<int>(std::ceil(width)),
                 std::max(internal::kLedMinimumSide, static_cast<int>(std::ceil(label.height()))));
}

QColor LedIndicator::calculateDefaultOffColor(const QColor &onCol) const
{
    // Deep dark tint corresponding to the unlit LED dye
    return QColor(onCol.red() / 6, onCol.green() / 6, onCol.blue() / 6, 255);
}

void LedIndicator::setOn(bool on)
{
    if (d_ptr->m_on == on) return;
    d_ptr->m_on = on;
    Q_EMIT stateChanged(d_ptr->m_on);
    update();
}

void LedIndicator::setOff()
{
    setOn(false);
}

void LedIndicator::toggle()
{
    setOn(!d_ptr->m_on);
}

void LedIndicator::setBlinking(bool blinking)
{
    if (d_ptr->m_blinking == blinking) return;
    d_ptr->m_blinking = blinking;

    if (d_ptr->m_blinking) {
        d_ptr->m_blinkState = true;
        d_ptr->m_blinkTimer.start(d_ptr->m_blinkRateMs);
    } else {
        d_ptr->m_blinkTimer.stop();
        d_ptr->m_blinkState = true;
    }

    Q_EMIT blinkingChanged(d_ptr->m_blinking);
    update();
}

void LedIndicator::setBlinkRateMs(int rateMs)
{
    int rate = std::max(50, rateMs);
    if (d_ptr->m_blinkRateMs == rate) return;
    d_ptr->m_blinkRateMs = rate;
    if (d_ptr->m_blinking) {
        d_ptr->m_blinkTimer.start(d_ptr->m_blinkRateMs);
    }
    Q_EMIT appearanceChanged();
}

void LedIndicator::onBlinkTimeout()
{
    d_ptr->m_blinkState = !d_ptr->m_blinkState;
    update();
}

void LedIndicator::setOnColor(const QColor &color)
{
    if (d_ptr->m_onColor == color) return;
    d_ptr->m_onColor = color;
    d_ptr->m_offColor = calculateDefaultOffColor(d_ptr->m_onColor);
    Q_EMIT appearanceChanged();
    update();
}

void LedIndicator::setOffColor(const QColor &color)
{
    if (d_ptr->m_offColor == color) return;
    d_ptr->m_offColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void LedIndicator::setBezelColor(const QColor &color)
{
    if (d_ptr->m_bezelColor == color) return;
    d_ptr->m_bezelColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void LedIndicator::setTextColor(const QColor &color)
{
    if (d_ptr->m_textColor == color) return;
    d_ptr->m_textColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void LedIndicator::setBezelVisible(bool visible)
{
    if (d_ptr->m_bezelVisible == visible) return;
    d_ptr->m_bezelVisible = visible;
    Q_EMIT appearanceChanged();
    update();
}

void LedIndicator::setGlowEffect(bool glow)
{
    if (d_ptr->m_glowEffect == glow) return;
    d_ptr->m_glowEffect = glow;
    Q_EMIT appearanceChanged();
    update();
}

void LedIndicator::setShape(LedShape shape)
{
    if (d_ptr->m_shape == shape) return;
    d_ptr->m_shape = shape;
    Q_EMIT appearanceChanged();
    update();
}

void LedIndicator::setLabelText(const QString &text)
{
    if (d_ptr->m_labelText == text) return;
    d_ptr->m_labelText = text;
    updateGeometry();
    Q_EMIT appearanceChanged();
    update();
}

void LedIndicator::setClickable(bool clickable)
{
    if (d_ptr->m_clickable == clickable) return;
    d_ptr->m_clickable = clickable;
    setCursor(d_ptr->m_clickable ? Qt::PointingHandCursor : Qt::ArrowCursor);
    Q_EMIT appearanceChanged();
}

void LedIndicator::mousePressEvent(QMouseEvent *event)
{
    if (d_ptr->m_clickable && event->button() == Qt::LeftButton) {
        toggle();
        Q_EMIT clicked();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void LedIndicator::paintEvent(QPaintEvent *)
{
    // #221: on a screen of another logical DPI the minimum changes (the text follows it): the layout gets it, once
    if (d_ptr->m_minimumDpi != 0.0 && d_ptr->m_minimumDpi != logicalDpiY()) {
        d_ptr->m_minimumDpi = 0.0;
        updateGeometry();
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const bool isLit = d_ptr->m_on && (!d_ptr->m_blinking || d_ptr->m_blinkState);
    const double w = width();
    const double h = height();

    // Determine LED bounding box (leave room for text if present)
    QRectF ledRect;
    QRectF textRect;

    if (!d_ptr->m_labelText.isEmpty()) {
        // #223: the label keeps its room, up to the right edge; the lamp takes what is left, up to 36 px and to the
        // height, never below the lamp of the minimum. So the lamp changes only where the label would pass the edge.
        // In whole pixels, as before, so that the label starts on a whole pixel (the glyphs are placed on the grid)
        const double labelWidth = labelSize(font(), this, d_ptr->m_labelText).width();
        const double room = std::floor(w - internal::kLedMargin - internal::kLedLabelSpacing - labelWidth);
        const double ledSize = std::min({h - 2.0 * internal::kLedMargin, internal::kLedMaximumLamp,
                                         std::max(room, internal::kLedMinimumLamp)});
        ledRect = QRectF(internal::kLedMargin, (h - ledSize) * 0.5, ledSize, ledSize);
        textRect = QRectF(ledRect.right() + internal::kLedLabelSpacing, 0.0,
                          w - ledRect.right() - internal::kLedLabelSpacing, h);
    } else {
        double side = std::min(w, h) - 4.0;
        ledRect = QRectF((w - side) * 0.5, (h - side) * 0.5, side, side);
    }

    d_ptr->m_lastLayout = internal::LedLayout{};
    if (ledRect.width() <= 4.0 || ledRect.height() <= 4.0) {
        return;
    }
    d_ptr->m_lastLayout.lamp = ledRect;

    const QPointF center = ledRect.center();
    const double radius = ledRect.width() * 0.5;

    // 1. Draw Optional Glow Halo (when lit)
    if (isLit && d_ptr->m_glowEffect) {
        QRadialGradient glowGrad(center, radius * 1.35);
        QColor glowCol = d_ptr->m_onColor;
        glowCol.setAlpha(120);
        glowGrad.setColorAt(0.0, glowCol);
        glowCol.setAlpha(40);
        glowGrad.setColorAt(0.7, glowCol);
        glowCol.setAlpha(0);
        glowGrad.setColorAt(1.0, glowCol);

        painter.setPen(Qt::NoPen);
        painter.setBrush(glowGrad);
        if (d_ptr->m_shape == LedShape::Circular) {
            painter.drawEllipse(center, radius * 1.35, radius * 1.35);
        } else {
            painter.drawRoundedRect(ledRect.adjusted(-3.0, -3.0, 3.0, 3.0), 6.0, 6.0);
        }
    }

    // 2. Outer Bezel (Machined aluminum/metal ring)
    QRectF lensRect = ledRect;
    double lensRadius = radius;

    if (d_ptr->m_bezelVisible) {
        if (d_ptr->m_shape == LedShape::Circular) {
            QRadialGradient bezelGrad(center, radius);
            bezelGrad.setColorAt(0.0, d_ptr->m_bezelColor.lighter(130));
            bezelGrad.setColorAt(0.85, d_ptr->m_bezelColor);
            bezelGrad.setColorAt(1.0, d_ptr->m_bezelColor.darker(160));

            painter.setPen(QPen(d_ptr->m_bezelColor.darker(180), 1.0));
            painter.setBrush(bezelGrad);
            painter.drawEllipse(center, radius, radius);

            // Inner dark recess ring
            double recessR = radius * 0.85;
            painter.setPen(QPen(QColor(0, 0, 0, 160), 1.0));
            painter.setBrush(QColor(10, 12, 16));
            painter.drawEllipse(center, recessR, recessR);

            lensRadius = radius * 0.78;
            lensRect = QRectF(center.x() - lensRadius, center.y() - lensRadius,
                              lensRadius * 2.0, lensRadius * 2.0);
        } else {
            // Rectangular Bezel
            QLinearGradient bezelGrad(ledRect.topLeft(), ledRect.bottomRight());
            bezelGrad.setColorAt(0.0, d_ptr->m_bezelColor.lighter(130));
            bezelGrad.setColorAt(1.0, d_ptr->m_bezelColor.darker(150));

            painter.setPen(QPen(d_ptr->m_bezelColor.darker(180), 1.2));
            painter.setBrush(bezelGrad);
            painter.drawRoundedRect(ledRect, 4.0, 4.0);

            lensRect = ledRect.adjusted(3.0, 3.0, -3.0, -3.0);
        }
    }

    // 3. 3D Lens Core
    if (d_ptr->m_shape == LedShape::Circular) {
        QPointF focalPoint(center.x() - lensRadius * 0.25, center.y() - lensRadius * 0.25);
        QRadialGradient lensGrad(center, lensRadius, focalPoint);

        if (isLit) {
            lensGrad.setColorAt(0.0, d_ptr->m_onColor.lighter(170));
            lensGrad.setColorAt(0.5, d_ptr->m_onColor);
            lensGrad.setColorAt(0.9, d_ptr->m_onColor.darker(130));
            lensGrad.setColorAt(1.0, d_ptr->m_onColor.darker(170));
        } else {
            lensGrad.setColorAt(0.0, d_ptr->m_offColor.lighter(130));
            lensGrad.setColorAt(0.6, d_ptr->m_offColor);
            lensGrad.setColorAt(1.0, d_ptr->m_offColor.darker(170));
        }

        painter.setPen(QPen(isLit ? d_ptr->m_onColor.darker(140) : d_ptr->m_offColor.darker(180), 0.8));
        painter.setBrush(lensGrad);
        painter.drawEllipse(center, lensRadius, lensRadius);

        // Specular Reflection (Curved glass dome glare)
        QRectF glareRect(center.x() - lensRadius * 0.65,
                         center.y() - lensRadius * 0.75,
                         lensRadius * 1.3, lensRadius * 0.75);

        QLinearGradient glareGrad(glareRect.topLeft(), glareRect.bottomLeft());
        glareGrad.setColorAt(0.0, QColor(255, 255, 255, isLit ? 220 : 130));
        glareGrad.setColorAt(0.6, QColor(255, 255, 255, isLit ? 80 : 30));
        glareGrad.setColorAt(1.0, QColor(255, 255, 255, 0));

        painter.setPen(Qt::NoPen);
        painter.setBrush(glareGrad);
        painter.drawEllipse(glareRect);

        // Bottom ambient bounce crescent
        QRectF bounceRect(center.x() - lensRadius * 0.45,
                          center.y() + lensRadius * 0.35,
                          lensRadius * 0.9, lensRadius * 0.45);
        QLinearGradient bounceGrad(bounceRect.bottomLeft(), bounceRect.topLeft());
        bounceGrad.setColorAt(0.0, QColor(255, 255, 255, isLit ? 90 : 35));
        bounceGrad.setColorAt(1.0, QColor(255, 255, 255, 0));
        painter.setBrush(bounceGrad);
        painter.drawEllipse(bounceRect);

    } else {
        // Rectangular Lens
        QLinearGradient lensGrad(lensRect.topLeft(), lensRect.bottomRight());
        if (isLit) {
            lensGrad.setColorAt(0.0, d_ptr->m_onColor.lighter(150));
            lensGrad.setColorAt(0.5, d_ptr->m_onColor);
            lensGrad.setColorAt(1.0, d_ptr->m_onColor.darker(140));
        } else {
            lensGrad.setColorAt(0.0, d_ptr->m_offColor.lighter(120));
            lensGrad.setColorAt(1.0, d_ptr->m_offColor.darker(160));
        }

        painter.setPen(QPen(isLit ? d_ptr->m_onColor.darker(130) : d_ptr->m_offColor.darker(170), 0.8));
        painter.setBrush(lensGrad);
        painter.drawRoundedRect(lensRect, 3.0, 3.0);

        // Glare stripe
        QRectF glareRect(lensRect.left() + 2.0, lensRect.top() + 2.0,
                         lensRect.width() - 4.0, lensRect.height() * 0.38);
        QLinearGradient glareGrad(glareRect.topLeft(), glareRect.bottomLeft());
        glareGrad.setColorAt(0.0, QColor(255, 255, 255, isLit ? 190 : 100));
        glareGrad.setColorAt(1.0, QColor(255, 255, 255, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(glareGrad);
        painter.drawRoundedRect(glareRect, 2.0, 2.0);
    }

    // 4. Draw Label Text (if present)
    if (!d_ptr->m_labelText.isEmpty()) {
        painter.setPen(d_ptr->m_textColor.isValid() ? d_ptr->m_textColor : palette().color(QPalette::WindowText));
        QRectF drawn;
        painter.drawText(textRect, kLabelFlags, d_ptr->m_labelText, &drawn);
        d_ptr->m_lastLayout.labelBox = drawn;
        d_ptr->m_lastLayout.labelOrigin = QPointF(drawn.left(), drawn.top() + QFontMetricsF(painter.font(), this).ascent());
    }
}

} // namespace QtIndustrialWidgets
