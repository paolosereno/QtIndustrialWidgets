// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include <QtIndustrialWidgets/IndustrialSwitch.h>
#include "internal/IndustrialSwitch_p.h"

#include "internal/FontScale.h"
#include "internal/IndustrialSwitchAccessible.h"
#include "internal/IndustrialSwitchLayout.h"
#include "internal/ValueStateDrawing.h"

#include <QtCore/QEvent>
#include <QtCore/QVariantAnimation>
#include <QtCore/QEasingCurve>
#include <QtGui/QPixmap>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QMouseEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QWheelEvent>
#include <QtGui/QRadialGradient>
#include <QtGui/QLinearGradient>
#include <cmath>
#include <algorithm>

namespace QtIndustrialWidgets {



namespace {

internal::SwitchLayoutInput layoutInput(const QWidget &w, const IndustrialSwitchPrivate *d)
{
    internal::SwitchLayoutInput in;
    in.size = w.size();
    in.orientation = d->m_orientation;
    in.positions = d->m_positionCount;
    in.guard = d->m_hasSafetyGuard;
    in.font = QFont(w.font(), &w); // #282: at the logical DPI of the widget, which font() can lag from Qt 6.6
    in.title = d->m_label;
    in.on = d->m_labelOn;
    in.off = d->m_labelOff;
    in.center = d->m_labelCenter;
    return in;
}

internal::SwitchLayout layoutOf(const QWidget &w, const IndustrialSwitchPrivate *d)
{
    return internal::layoutSwitch(layoutInput(w, d));
}

// #183: where the focus ring may be drawn: the widget less the boxes of the texts, the glow of the LED and the guard
// (closed, with its shadow, tab and brackets, and open), 1 px around each. The boxes are united, not added to one
// path: with the odd-even fill of a path, two boxes that overlap would cancel out where they overlap
QPainterPath focusRingClip(const internal::SwitchLayout &L, const QRectF &widget, bool led, bool guard)
{
    QPainterPath keepOut;
    const auto leaveOut = [&keepOut](const QRectF &box) {
        if (!box.isEmpty()) {
            QPainterPath one;
            one.addRect(box.adjusted(-1, -1, 1, 1));
            keepOut = keepOut.united(one);
        }
    };
    for (const QRectF &box : {L.titleBox, L.onBox, L.offBox, L.centerBox}) {
        leaveOut(box);
    }
    if (led) {
        const double r = internal::kSwitchLedGlow;
        leaveOut(QRectF(L.led.x() - r, L.led.y() - r, 2 * r, 2 * r));
    }
    if (guard) {
        leaveOut(L.guardOuter);
        leaveOut(L.openGuard);
    }
    QPainterPath clip;
    clip.addRect(widget);
    return clip.subtracted(keepOut);
}

} // namespace

IndustrialSwitch::IndustrialSwitch(QWidget *parent)
    : QWidget(parent)
    , d_ptr(std::make_unique<IndustrialSwitchPrivate>())
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover, true);
    internal::IndustrialSwitchAccessible::installFactory(); // #183

    d_ptr->m_switchAnim = new QVariantAnimation(this);
    d_ptr->m_switchAnim->setDuration(130);
    d_ptr->m_switchAnim->setEasingCurve(QEasingCurve::OutBack);
    connect(d_ptr->m_switchAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &val) {
        d_ptr->m_currentPos = val.toDouble();
        update();
    });

    d_ptr->m_guardAnim = new QVariantAnimation(this);
    d_ptr->m_guardAnim->setDuration(180);
    d_ptr->m_guardAnim->setEasingCurve(QEasingCurve::OutCubic);
    connect(d_ptr->m_guardAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &val) {
        d_ptr->m_guardOpenFactor = val.toDouble();
        update();
    });
}

IndustrialSwitch::~IndustrialSwitch() = default;

IndustrialSwitch::SwitchType IndustrialSwitch::switchType() const { Q_D(const IndustrialSwitch); return d->m_switchType; }
int IndustrialSwitch::positionCount() const { Q_D(const IndustrialSwitch); return d->m_positionCount; }
int IndustrialSwitch::position() const { Q_D(const IndustrialSwitch); return d->m_position; }
bool IndustrialSwitch::isChecked() const { Q_D(const IndustrialSwitch); return d->m_position == (d->m_positionCount - 1); }
Qt::Orientation IndustrialSwitch::orientation() const { Q_D(const IndustrialSwitch); return d->m_orientation; }
bool IndustrialSwitch::hasSafetyGuard() const { Q_D(const IndustrialSwitch); return d->m_hasSafetyGuard; }
bool IndustrialSwitch::isGuardOpen() const { Q_D(const IndustrialSwitch); return d->m_isGuardOpen; }
bool IndustrialSwitch::isAnimated() const { Q_D(const IndustrialSwitch); return d->m_animated; }
bool IndustrialSwitch::hasLed() const { Q_D(const IndustrialSwitch); return d->m_hasLed; }
QString IndustrialSwitch::label() const { Q_D(const IndustrialSwitch); return d->m_label; }
QString IndustrialSwitch::labelOff() const { Q_D(const IndustrialSwitch); return d->m_labelOff; }
QString IndustrialSwitch::labelOn() const { Q_D(const IndustrialSwitch); return d->m_labelOn; }
QString IndustrialSwitch::labelCenter() const { Q_D(const IndustrialSwitch); return d->m_labelCenter; }
QColor IndustrialSwitch::plateColor() const { Q_D(const IndustrialSwitch); return d->m_plateColor; }
QColor IndustrialSwitch::leverColor() const { Q_D(const IndustrialSwitch); return d->m_leverColor; }
QColor IndustrialSwitch::ledColor() const { Q_D(const IndustrialSwitch); return d->m_ledColor; }
QColor IndustrialSwitch::textColor() const { Q_D(const IndustrialSwitch); return d->m_textColor; }
QColor IndustrialSwitch::guardColor() const { Q_D(const IndustrialSwitch); return d->m_guardColor; }


// #44: both size hints depend on the font, orientation, positions, guard and texts; they are
// computed when one of these changes (the font is compared by value, so setFont() is covered). #282: and on the
// logical DPI of the widget, at which the font is measured
static void updateSizeHints(const IndustrialSwitch &w, const IndustrialSwitchPrivate *d)
{
    const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8|%9")
                            .arg(w.font().toString())
                            .arg(w.logicalDpiY())
                            .arg(static_cast<int>(d->m_orientation))
                            .arg(d->m_positionCount)
                            .arg(d->m_hasSafetyGuard)
                            .arg(d->m_label, d->m_labelOn, d->m_labelOff, d->m_labelCenter);
    if (key == d->m_hintKey) {
        return;
    }
    const bool vertical = d->m_orientation == Qt::Vertical;
    const internal::SwitchLayoutInput in = layoutInput(w, d);
    d->m_minimumHint = internal::switchMinimumSize(in, vertical ? QSize(50, 80) : QSize(80, 50));
    const QSize base = vertical ? QSize(75, 125) : QSize(125, 75);
    // With a guard and 3 positions: large enough for the switch at its natural size
    const QSize preferred = (d->m_hasSafetyGuard && d->m_positionCount == 3) ? internal::switchSizeHint(in, base) : base;
    d->m_preferredHint = preferred.expandedTo(d->m_minimumHint);
    d->m_hintKey = key;
}

QSize IndustrialSwitch::sizeHint() const
{
    updateSizeHints(*this, d_ptr.get());
    return d_ptr->m_preferredHint;
}

QSize IndustrialSwitch::minimumSizeHint() const
{
    // #44: the smallest size at which every text fits whole in the plate and nothing covers it,
    // from the real metrics of the widget font (guard, number of positions and texts included)
    updateSizeHints(*this, d_ptr.get());
    return d_ptr->m_minimumHint;
}

void IndustrialSwitch::setSwitchType(SwitchType type)
{
    if (d_ptr->m_switchType == type) return;
    d_ptr->m_switchType = type;
    d_ptr->m_cacheValid = false;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setPositionCount(int count)
{
    count = std::clamp(count, 2, 3);
    if (d_ptr->m_positionCount == count) return;
    const bool checkedBefore = isChecked();
    d_ptr->m_positionCount = count;
    const bool clamped = d_ptr->m_position >= d_ptr->m_positionCount;
    if (clamped) {
        // #204: the lever stops on the clamped position, also if it was moving to the position removed
        d_ptr->m_switchAnim->stop();
        d_ptr->m_position = d_ptr->m_positionCount - 1;
        d_ptr->m_currentPos = static_cast<double>(d_ptr->m_position);
    }
    d_ptr->m_cacheValid = false;
    updateGeometry(); // sizeHint() depends on it with a guard and 3 positions (#44)
    Q_EMIT appearanceChanged();
    update();
    // #204: told as setPosition() does; toggled() also when only isChecked() changes (position == positionCount - 1)
    if (clamped) {
        Q_EMIT positionChanged(d_ptr->m_position);
    }
    if (clamped || isChecked() != checkedBefore) {
        Q_EMIT toggled(isChecked());
        d_ptr->notifyPosition(this); // #183: with the new count, a change of the checked state (2) or of the value (3)
    }
}

void IndustrialSwitch::setPosition(int position)
{
    position = std::clamp(position, 0, d_ptr->m_positionCount - 1);
    if (d_ptr->m_position == position) return;

    d_ptr->m_position = position;

    if (d_ptr->m_animated) {
        d_ptr->m_switchAnim->stop();
        d_ptr->m_switchAnim->setStartValue(d_ptr->m_currentPos);
        d_ptr->m_switchAnim->setEndValue(static_cast<double>(d_ptr->m_position));
        d_ptr->m_switchAnim->start();
    } else {
        d_ptr->m_currentPos = static_cast<double>(d_ptr->m_position);
        update();
    }

    Q_EMIT positionChanged(d_ptr->m_position);
    Q_EMIT toggled(isChecked());
    d_ptr->notifyPosition(this); // #183
}

void IndustrialSwitch::setChecked(bool checked)
{
    int target = checked ? (d_ptr->m_positionCount - 1) : 0;
    setPosition(target);
}

void IndustrialSwitch::toggle()
{
    if (d_ptr->m_positionCount == 2) {
        setPosition(d_ptr->m_position == 0 ? 1 : 0);
    } else {
        // 3-position toggle sequence: 0 -> 1 -> 2 -> 1 -> 0
        int next = (d_ptr->m_position + 1) % d_ptr->m_positionCount;
        setPosition(next);
    }
}

void IndustrialSwitch::setOrientation(Qt::Orientation orientation)
{
    if (d_ptr->m_orientation == orientation) return;
    d_ptr->m_orientation = orientation;
    d_ptr->m_cacheValid = false;
    updateGeometry();
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setHasSafetyGuard(bool guard)
{
    if (d_ptr->m_hasSafetyGuard == guard) return;
    const bool readOnlyBefore = d_ptr->accessibleReadOnly();
    d_ptr->m_hasSafetyGuard = guard;
    d_ptr->m_isGuardOpen = false;
    if (d_ptr->accessibleReadOnly() != readOnlyBefore) {
        d_ptr->notifyReadOnly(this); // #183
    }
    d_ptr->m_guardOpenFactor = 0.0;
    d_ptr->m_cacheValid = false;
    updateGeometry(); // sizeHint() depends on it with a guard and 3 positions (#44)
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setGuardOpen(bool open)
{
    if (d_ptr->m_isGuardOpen == open) return;
    const bool readOnlyBefore = d_ptr->accessibleReadOnly();
    d_ptr->m_isGuardOpen = open;
    if (d_ptr->accessibleReadOnly() != readOnlyBefore) {
        d_ptr->notifyReadOnly(this); // #183
    }

    if (d_ptr->m_animated) {
        d_ptr->m_guardAnim->stop();
        d_ptr->m_guardAnim->setStartValue(d_ptr->m_guardOpenFactor);
        d_ptr->m_guardAnim->setEndValue(open ? 1.0 : 0.0);
        d_ptr->m_guardAnim->start();
    } else {
        d_ptr->m_guardOpenFactor = open ? 1.0 : 0.0;
        update();
    }

    Q_EMIT guardToggled(d_ptr->m_isGuardOpen);
}

void IndustrialSwitch::setAnimated(bool animated)
{
    if (d_ptr->m_animated == animated) return;
    d_ptr->m_animated = animated;
    Q_EMIT appearanceChanged();
}

void IndustrialSwitch::setHasLed(bool hasLed)
{
    if (d_ptr->m_hasLed == hasLed) return;
    d_ptr->m_hasLed = hasLed;
    d_ptr->m_cacheValid = false;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setLabel(const QString &label)
{
    if (d_ptr->m_label == label) return;
    d_ptr->m_label = label;
    if (accessibleName().isEmpty()) { // #183: the title is the accessible name
        QAccessibleEvent event(this, QAccessible::NameChanged);
        d_ptr->sendAccessible(&event);
    }
    d_ptr->m_cacheValid = false;
    updateGeometry(); // sizeHint() depends on it with a guard and 3 positions (#44)
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setLabelOff(const QString &label)
{
    if (d_ptr->m_labelOff == label) return;
    d_ptr->m_labelOff = label;
    d_ptr->m_cacheValid = false;
    updateGeometry(); // sizeHint() depends on it with a guard and 3 positions (#44)
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setLabelOn(const QString &label)
{
    if (d_ptr->m_labelOn == label) return;
    d_ptr->m_labelOn = label;
    d_ptr->m_cacheValid = false;
    updateGeometry(); // sizeHint() depends on it with a guard and 3 positions (#44)
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setLabelCenter(const QString &label)
{
    if (d_ptr->m_labelCenter == label) return;
    d_ptr->m_labelCenter = label;
    d_ptr->m_cacheValid = false;
    updateGeometry(); // sizeHint() depends on it with a guard and 3 positions (#44)
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setPlateColor(const QColor &color)
{
    if (d_ptr->m_plateColor == color) return;
    d_ptr->m_plateColor = color;
    d_ptr->m_cacheValid = false;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setLeverColor(const QColor &color)
{
    if (d_ptr->m_leverColor == color) return;
    d_ptr->m_leverColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setLedColor(const QColor &color)
{
    if (d_ptr->m_ledColor == color) return;
    d_ptr->m_ledColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setTextColor(const QColor &color)
{
    if (d_ptr->m_textColor == color) return;
    d_ptr->m_textColor = color;
    d_ptr->m_cacheValid = false;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::setGuardColor(const QColor &color)
{
    if (d_ptr->m_guardColor == color) return;
    d_ptr->m_guardColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialSwitch::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    d_ptr->m_cacheValid = false;
}

void IndustrialSwitch::changeEvent(QEvent *event)
{
    // #243: disabled (the switch or a parent): a drag stops there; the positions it took stay, each one already signalled
    if (event->type() == QEvent::EnabledChange) {
        if (!isEnabled()) {
            d_ptr->m_isDragging = false;
        }
        update(); // The ⊘
    }
    // #51: the cached background draws text with the widget font, and the size hints depend on it
    if (event->type() == QEvent::FontChange) {
        d_ptr->m_cacheValid = false;
        updateGeometry();
        update();
    }
    QWidget::changeEvent(event);
}

QRectF IndustrialSwitch::calculateSwitchRect() const
{
    return layoutOf(*this, d_ptr.get()).switchRect;
}

QRectF IndustrialSwitch::calculateGuardRect() const
{
    return layoutOf(*this, d_ptr.get()).guard;
}

void IndustrialSwitch::drawScrew(QPainter &painter, const QPointF &center, double radius)
{
    painter.save();
    painter.setPen(Qt::NoPen);

    // Screw body with bevel
    QRadialGradient grad(center - QPointF(radius * 0.3, radius * 0.3), radius);
    grad.setColorAt(0.0, QColor(220, 222, 225));
    grad.setColorAt(0.7, QColor(130, 135, 140));
    grad.setColorAt(1.0, QColor(60, 65, 70));
    painter.setBrush(grad);
    painter.drawEllipse(center, radius, radius);

    // Rim shadow
    painter.setPen(QPen(QColor(30, 32, 35, 180), 0.7));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(center, radius, radius);

    // Slot (Phillips or flat)
    painter.setPen(QPen(QColor(40, 42, 45, 230), radius * 0.35, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(center.x() - radius * 0.6, center.y()),
                     QPointF(center.x() + radius * 0.6, center.y()));
    painter.drawLine(QPointF(center.x(), center.y() - radius * 0.6),
                     QPointF(center.x(), center.y() + radius * 0.6));

    painter.restore();
}

void IndustrialSwitch::drawLed(QPainter &painter, const QPointF &center, double radius, bool active)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);

    // Outer bezel ring
    QRadialGradient bezelGrad(center - QPointF(radius * 0.3, radius * 0.3), radius * 1.5);
    bezelGrad.setColorAt(0.0, QColor(200, 205, 210));
    bezelGrad.setColorAt(0.6, QColor(100, 105, 110));
    bezelGrad.setColorAt(1.0, QColor(50, 52, 55));
    painter.setPen(Qt::NoPen);
    painter.setBrush(bezelGrad);
    painter.drawEllipse(center, radius * 1.35, radius * 1.35);

    // Lens
    QRadialGradient lensGrad(center - QPointF(radius * 0.25, radius * 0.25), radius);
    if (active) {
        // Halo glow
        QRadialGradient halo(center, radius * 2.5);
        QColor glow = d_ptr->m_ledColor;
        glow.setAlpha(120);
        halo.setColorAt(0.0, glow);
        glow.setAlpha(0);
        halo.setColorAt(1.0, glow);
        painter.setBrush(halo);
        painter.drawEllipse(center, radius * 2.5, radius * 2.5);

        lensGrad.setColorAt(0.0, QColor(255, 255, 255, 240));
        lensGrad.setColorAt(0.3, d_ptr->m_ledColor.lighter(130));
        lensGrad.setColorAt(0.8, d_ptr->m_ledColor);
        lensGrad.setColorAt(1.0, d_ptr->m_ledColor.darker(160));
    } else {
        lensGrad.setColorAt(0.0, d_ptr->m_ledColor.darker(280));
        lensGrad.setColorAt(0.7, d_ptr->m_ledColor.darker(350));
        lensGrad.setColorAt(1.0, QColor(25, 25, 25));
    }

    painter.setBrush(lensGrad);
    painter.drawEllipse(center, radius, radius);

    // Specular highlight
    QPainterPath highlight;
    highlight.addEllipse(center.x() - radius * 0.5, center.y() - radius * 0.6, radius * 0.6, radius * 0.35);
    painter.setBrush(QColor(255, 255, 255, active ? 160 : 70));
    painter.drawPath(highlight);

    painter.restore();
}

void IndustrialSwitch::renderStaticBackground()
{
    qreal dpr = devicePixelRatioF();
    QSize pixSize = size() * dpr;
    if (pixSize.isEmpty()) return;

    d_ptr->m_cachedBackground = QPixmap(pixSize);
    d_ptr->m_cachedBackground.setDevicePixelRatio(dpr);
    d_ptr->m_cachedBackground.fill(Qt::transparent);

    QPainter painter(&d_ptr->m_cachedBackground);
    painter.setRenderHint(QPainter::Antialiasing);

    QRectF plateRect = rect().adjusted(3, 3, -3, -3);
    double radius = 6.0;

    // Plate Outer Drop Shadow
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(15, 15, 18, 160));
    painter.drawRoundedRect(plateRect.translated(1.5, 2.0), radius, radius);

    // Plate Body (Brushed dark industrial metal)
    QLinearGradient plateGrad(plateRect.topLeft(), plateRect.bottomRight());
    plateGrad.setColorAt(0.0, d_ptr->m_plateColor.lighter(120));
    plateGrad.setColorAt(0.5, d_ptr->m_plateColor);
    plateGrad.setColorAt(1.0, d_ptr->m_plateColor.darker(130));
    painter.setBrush(plateGrad);

    // Plate Chamfer / Bevel Border
    QLinearGradient borderGrad(plateRect.topLeft(), plateRect.bottomLeft());
    borderGrad.setColorAt(0.0, QColor(180, 185, 195, 180));
    borderGrad.setColorAt(0.5, QColor(90, 95, 105, 150));
    borderGrad.setColorAt(1.0, QColor(40, 42, 48, 200));
    painter.setPen(QPen(borderGrad, 1.5));
    painter.drawRoundedRect(plateRect, radius, radius);

    // 4 Corner Screws
    double screwRadius = internal::switchScrewRadius(size());
    double screwMargin = screwRadius * 2.2;
    drawScrew(painter, QPointF(plateRect.left() + screwMargin, plateRect.top() + screwMargin), screwRadius);
    drawScrew(painter, QPointF(plateRect.right() - screwMargin, plateRect.top() + screwMargin), screwRadius);
    drawScrew(painter, QPointF(plateRect.left() + screwMargin, plateRect.bottom() - screwMargin), screwRadius);
    drawScrew(painter, QPointF(plateRect.right() - screwMargin, plateRect.bottom() - screwMargin), screwRadius);

    // Title Label. #282: the texts are measured (layoutOf()) and drawn at the logical DPI of the widget: the widget
    // font at that DPI, and on the pixmap, which has the DPI of the primary screen, through fontForTarget()
    const QFont widgetFont(font(), this);
    d_ptr->m_cacheDpi = logicalDpiY();
    painter.setPen(d_ptr->m_textColor);

    const internal::SwitchLayout layout = layoutOf(*this, d_ptr.get());
    if (!d_ptr->m_label.isEmpty()) {
        painter.setFont(internal::fontForTarget(internal::switchTitleFont(widgetFont), this, &d_ptr->m_cachedBackground));
        painter.drawText(layout.titleRect, Qt::AlignCenter | Qt::TextDontClip, d_ptr->m_label);
    }

    // Position Labels ("ON", "OFF", "AUTO", etc.), placed around the guard so that it never covers
    // them, in rectangles wide enough for the text (#44). TextDontClip: the glyphs can exceed the
    // font advance by a pixel (as in #31 / #35); the rectangle only positions the label.
    const QRectF switchRect = layout.switchRect;
    painter.setFont(internal::fontForTarget(internal::switchLabelFont(widgetFont), this, &d_ptr->m_cachedBackground));
    painter.setPen(d_ptr->m_textColor.lighter(110));
    painter.drawText(layout.onRect, layout.onAlign | Qt::TextDontClip, d_ptr->m_labelOn);
    painter.setPen(d_ptr->m_textColor.darker(110));
    painter.drawText(layout.offRect, layout.offAlign | Qt::TextDontClip, d_ptr->m_labelOff);
    if (d_ptr->m_positionCount == 3) {
        painter.setPen(d_ptr->m_textColor);
        painter.drawText(layout.centerRect, layout.centerAlign | Qt::TextDontClip, d_ptr->m_labelCenter);
    }

    // Switch Socket Base
    if (d_ptr->m_switchType == SwitchType::ToggleLever) {
        // Circular threaded bezel collar nut
        QPointF socketCenter = switchRect.center();
        double socketRadius = std::min(switchRect.width(), switchRect.height()) * 0.44;

        // Dark cavity
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(18, 20, 22));
        painter.drawEllipse(socketCenter, socketRadius, socketRadius);

        // Metallic collar ring
        QRadialGradient collarGrad(socketCenter - QPointF(socketRadius * 0.3, socketRadius * 0.3), socketRadius * 1.1);
        collarGrad.setColorAt(0.0, QColor(240, 245, 250));
        collarGrad.setColorAt(0.4, QColor(160, 165, 172));
        collarGrad.setColorAt(0.7, QColor(80, 85, 92));
        collarGrad.setColorAt(1.0, QColor(40, 42, 45));
        painter.setPen(QPen(QColor(30, 32, 35), 1.2));
        painter.setBrush(collarGrad);
        painter.drawEllipse(socketCenter, socketRadius * 0.9, socketRadius * 0.9);

        // Inner pivot well
        QRadialGradient wellGrad(socketCenter, socketRadius * 0.6);
        wellGrad.setColorAt(0.0, QColor(25, 25, 28));
        wellGrad.setColorAt(0.8, QColor(45, 48, 52));
        wellGrad.setColorAt(1.0, QColor(15, 15, 18));
        painter.setPen(Qt::NoPen);
        painter.setBrush(wellGrad);
        painter.drawEllipse(socketCenter, socketRadius * 0.55, socketRadius * 0.55);
    } else {
        // Rocker switch recessed rectangular bezel
        painter.setPen(QPen(QColor(25, 26, 30), 1.5));
        painter.setBrush(QColor(22, 23, 26));
        painter.drawRoundedRect(switchRect, 4.0, 4.0);

        // Bevel highlight around switch opening
        painter.setPen(QPen(QColor(100, 105, 115, 140), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(switchRect.adjusted(1, 1, -1, -1), 3.0, 3.0);
    }

    d_ptr->m_cacheValid = true;
}

void IndustrialSwitch::drawToggleLever(QPainter &painter, const QRectF &switchArea, double currentPos)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);

    QPointF pivot = switchArea.center();
    double length = std::min(switchArea.width(), switchArea.height()) * 0.72;
    double thickness = length * 0.28;

    // Calculate lever tilt angle and travel
    // pos 0 = off/down (-32 degrees or offset down), pos 1/2 = on/up (+32 degrees or offset up)
    double normPos = 0.0;
    if (d_ptr->m_positionCount == 2) {
        normPos = currentPos; // 0.0 to 1.0
    } else {
        normPos = currentPos * 0.5; // 0.0 to 1.0
    }

    // Map 0.0 -> -32 deg, 1.0 -> +32 deg
    double angleDeg = -32.0 + normPos * 64.0;
    if (d_ptr->m_orientation == Qt::Horizontal) {
        angleDeg = -32.0 + normPos * 64.0;
    }

    painter.translate(pivot);

    if (d_ptr->m_orientation == Qt::Vertical) {
        // In vertical mode: 0 is DOWN (positive Y in Qt), 1 is UP (negative Y in Qt)
        // Let's rotate so that angleDeg tilts lever
        painter.rotate(angleDeg);

        // Cast shadow of lever
        painter.save();
        QPointF shadowOffset(3.0, 4.0);
        painter.translate(shadowOffset);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(10, 12, 15, 130));
        QRectF shadowBat(-thickness * 0.45, -length, thickness * 0.9, length);
        painter.drawRoundedRect(shadowBat, thickness * 0.45, thickness * 0.45);
        painter.drawEllipse(QPointF(0, -length), thickness * 0.65, thickness * 0.65);
        painter.restore();

        // Bat lever shaft (Cylindrical brushed metal)
        QRectF batRect(-thickness * 0.4, -length, thickness * 0.8, length);

        QLinearGradient shaftGrad(batRect.left(), 0, batRect.right(), 0);
        shaftGrad.setColorAt(0.0, d_ptr->m_leverColor.darker(170));
        shaftGrad.setColorAt(0.3, d_ptr->m_leverColor.lighter(130));
        shaftGrad.setColorAt(0.55, QColor(255, 255, 255, 240));
        shaftGrad.setColorAt(0.75, d_ptr->m_leverColor);
        shaftGrad.setColorAt(1.0, d_ptr->m_leverColor.darker(200));

        painter.setPen(QPen(QColor(60, 65, 70), 0.8));
        painter.setBrush(shaftGrad);
        painter.drawRoundedRect(batRect, thickness * 0.3, thickness * 0.3);

        // Spherical / teardrop knob tip
        QPointF tipCenter(0, -length);
        double tipRadius = thickness * 0.62;

        QRadialGradient tipGrad(tipCenter - QPointF(tipRadius * 0.3, tipRadius * 0.3), tipRadius * 1.3);
        tipGrad.setColorAt(0.0, QColor(255, 255, 255, 250));
        tipGrad.setColorAt(0.25, d_ptr->m_leverColor.lighter(120));
        tipGrad.setColorAt(0.65, d_ptr->m_leverColor);
        tipGrad.setColorAt(0.9, d_ptr->m_leverColor.darker(160));
        tipGrad.setColorAt(1.0, d_ptr->m_leverColor.darker(220));

        painter.setPen(QPen(QColor(50, 55, 60), 0.8));
        painter.setBrush(tipGrad);
        painter.drawEllipse(tipCenter, tipRadius, tipRadius);

        // Pivot chrome hemisphere hub
        QRadialGradient hubGrad(QPointF(-thickness * 0.2, -thickness * 0.2), thickness * 0.8);
        hubGrad.setColorAt(0.0, QColor(250, 252, 255));
        hubGrad.setColorAt(0.4, d_ptr->m_leverColor);
        hubGrad.setColorAt(0.85, d_ptr->m_leverColor.darker(180));
        hubGrad.setColorAt(1.0, QColor(35, 38, 42));
        painter.setBrush(hubGrad);
        painter.drawEllipse(QPointF(0, 0), thickness * 0.55, thickness * 0.55);

    } else {
        // Horizontal orientation
        painter.rotate(angleDeg + 90.0);

        QRectF batRect(-thickness * 0.4, -length, thickness * 0.8, length);
        QLinearGradient shaftGrad(batRect.left(), 0, batRect.right(), 0);
        shaftGrad.setColorAt(0.0, d_ptr->m_leverColor.darker(170));
        shaftGrad.setColorAt(0.3, d_ptr->m_leverColor.lighter(130));
        shaftGrad.setColorAt(0.55, QColor(255, 255, 255, 240));
        shaftGrad.setColorAt(0.75, d_ptr->m_leverColor);
        shaftGrad.setColorAt(1.0, d_ptr->m_leverColor.darker(200));

        painter.setPen(QPen(QColor(60, 65, 70), 0.8));
        painter.setBrush(shaftGrad);
        painter.drawRoundedRect(batRect, thickness * 0.3, thickness * 0.3);

        QPointF tipCenter(0, -length);
        double tipRadius = thickness * 0.62;
        QRadialGradient tipGrad(tipCenter - QPointF(tipRadius * 0.3, tipRadius * 0.3), tipRadius * 1.3);
        tipGrad.setColorAt(0.0, QColor(255, 255, 255, 250));
        tipGrad.setColorAt(0.25, d_ptr->m_leverColor.lighter(120));
        tipGrad.setColorAt(0.65, d_ptr->m_leverColor);
        tipGrad.setColorAt(0.9, d_ptr->m_leverColor.darker(160));
        tipGrad.setColorAt(1.0, d_ptr->m_leverColor.darker(220));

        painter.setBrush(tipGrad);
        painter.drawEllipse(tipCenter, tipRadius, tipRadius);
    }

    painter.restore();
}

void IndustrialSwitch::drawRocker(QPainter &painter, const QRectF &switchArea, double currentPos)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);

    QRectF paddleRect = switchArea.adjusted(2, 2, -2, -2);
    double w = paddleRect.width();
    double h = paddleRect.height();

    double normPos = 0.0;
    if (d_ptr->m_positionCount == 2) {
        normPos = currentPos; // 0.0 to 1.0
    } else {
        normPos = currentPos * 0.5; // 0.0 to 1.0
    }

    // Displacement offset for 3D slope illusion
    // In vertical mode: pos 1 (ON) presses top side down, lifts bottom side up
    // pos 0 (OFF) presses bottom side down, lifts top side up
    double tilt = (normPos - 0.5) * 2.0; // -1.0 (OFF) to +1.0 (ON)

    if (d_ptr->m_orientation == Qt::Vertical) {
        QRectF topHalf(paddleRect.left(), paddleRect.top(), w, h * 0.5);
        QRectF botHalf(paddleRect.left(), paddleRect.top() + h * 0.5, w, h * 0.5);

        // Top half paddle
        QLinearGradient topGrad(topHalf.topLeft(), topHalf.bottomLeft());
        if (tilt > 0) {
            // ON: top half is pressed in / recessed (darker)
            topGrad.setColorAt(0.0, QColor(35, 37, 42));
            topGrad.setColorAt(1.0, QColor(50, 53, 60));
        } else {
            // OFF: top half is raised up (brighter highlight)
            topGrad.setColorAt(0.0, QColor(80, 85, 95));
            topGrad.setColorAt(0.8, QColor(60, 64, 72));
            topGrad.setColorAt(1.0, QColor(48, 51, 58));
        }

        // Bottom half paddle
        QLinearGradient botGrad(botHalf.topLeft(), botHalf.bottomLeft());
        if (tilt < 0) {
            // OFF: bottom half is pressed in
            botGrad.setColorAt(0.0, QColor(50, 53, 60));
            botGrad.setColorAt(1.0, QColor(35, 37, 42));
        } else {
            // ON: bottom half is raised up
            botGrad.setColorAt(0.0, QColor(52, 56, 64));
            botGrad.setColorAt(0.3, QColor(75, 80, 90));
            botGrad.setColorAt(1.0, QColor(45, 48, 55));
        }

        painter.setPen(Qt::NoPen);
        painter.setBrush(topGrad);
        painter.drawRoundedRect(topHalf, 3.0, 3.0);

        painter.setBrush(botGrad);
        painter.drawRoundedRect(botHalf, 3.0, 3.0);

        // Center seam line
        painter.setPen(QPen(QColor(25, 27, 30), 1.5));
        painter.drawLine(QPointF(paddleRect.left() + 3, paddleRect.center().y()),
                         QPointF(paddleRect.right() - 3, paddleRect.center().y()));

        // Traction ribs (3 horizontal grooves on each side)
        painter.setPen(QPen(QColor(30, 32, 36, 160), 1.0));
        for (int i = 1; i <= 2; ++i) {
            double yTop = topHalf.top() + (topHalf.height() / 3.0) * i;
            painter.drawLine(QPointF(topHalf.left() + 6, yTop), QPointF(topHalf.right() - 6, yTop));

            double yBot = botHalf.top() + (botHalf.height() / 3.0) * i;
            painter.drawLine(QPointF(botHalf.left() + 6, yBot), QPointF(botHalf.right() - 6, yBot));
        }

        // Illuminated status indicator line on ON half
        QRectF ledBar(paddleRect.center().x() - 5, topHalf.top() + 6, 10, 4);
        bool active = (d_ptr->m_position > 0);
        if (active) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(d_ptr->m_ledColor);
            painter.drawRoundedRect(ledBar, 1.5, 1.5);
            // Glow
            painter.setBrush(QColor(d_ptr->m_ledColor.red(), d_ptr->m_ledColor.green(), d_ptr->m_ledColor.blue(), 100));
            painter.drawRoundedRect(ledBar.adjusted(-2, -2, 2, 2), 2.5, 2.5);
        } else {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(40, 42, 46));
            painter.drawRoundedRect(ledBar, 1.5, 1.5);
        }

    } else {
        // Horizontal rocker
        QRectF leftHalf(paddleRect.left(), paddleRect.top(), w * 0.5, h);
        QRectF rightHalf(paddleRect.left() + w * 0.5, paddleRect.top(), w * 0.5, h);

        QLinearGradient leftGrad(leftHalf.topLeft(), leftHalf.topRight());
        QLinearGradient rightGrad(rightHalf.topLeft(), rightHalf.topRight());

        if (tilt < 0) {
            leftGrad.setColorAt(0.0, QColor(35, 37, 42));
            leftGrad.setColorAt(1.0, QColor(50, 53, 60));
            rightGrad.setColorAt(0.0, QColor(52, 56, 64));
            rightGrad.setColorAt(1.0, QColor(75, 80, 90));
        } else {
            leftGrad.setColorAt(0.0, QColor(80, 85, 95));
            leftGrad.setColorAt(1.0, QColor(48, 51, 58));
            rightGrad.setColorAt(0.0, QColor(50, 53, 60));
            rightGrad.setColorAt(1.0, QColor(35, 37, 42));
        }

        painter.setPen(Qt::NoPen);
        painter.setBrush(leftGrad);
        painter.drawRoundedRect(leftHalf, 3.0, 3.0);
        painter.setBrush(rightGrad);
        painter.drawRoundedRect(rightHalf, 3.0, 3.0);

        painter.setPen(QPen(QColor(25, 27, 30), 1.5));
        painter.drawLine(QPointF(paddleRect.center().x(), paddleRect.top() + 3),
                         QPointF(paddleRect.center().x(), paddleRect.bottom() - 3));
    }

    painter.restore();
}

void IndustrialSwitch::drawSafetyGuard(QPainter &painter, const QRectF & /*switchArea*/)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);

    const internal::SwitchLayout layout = layoutOf(*this, d_ptr.get());
    QRectF guardBase = layout.guard;
    const double openFactor = d_ptr->m_guardOpenFactor; // 0.0 = closed, 1.0 = fully open

    // #44: the open guard is the cover seen edge-on, in free plate space next to the switch (never
    // over a label, never outside the widget). While opening, it fades in as the cover fades out.
    if (openFactor > 0.0) {
        const QRectF strip = layout.openGuard;
        painter.save();
        painter.setOpacity(openFactor);
        QLinearGradient stripGrad(strip.topLeft(), d_ptr->m_orientation == Qt::Vertical ? strip.topRight() : strip.bottomLeft());
        stripGrad.setColorAt(0.0, d_ptr->m_guardColor.darker(150));
        stripGrad.setColorAt(0.5, d_ptr->m_guardColor.lighter(120));
        stripGrad.setColorAt(1.0, d_ptr->m_guardColor);
        painter.setPen(QPen(QColor(40, 10, 15), 1.0));
        painter.setBrush(stripGrad);
        painter.drawRoundedRect(strip, 2.0, 2.0);
        painter.restore();
    }
    if (openFactor >= 1.0) {
        painter.restore();
        return;
    }
    // The closed cover, nearly opaque; the labels are around it, not under it
    painter.setOpacity(internal::kClosedGuardOpacity * (1.0 - openFactor));

    // Guard Cover Polygon
    QRectF coverRect = guardBase.adjusted(0, 0, 0, 0);

    // Drop shadow under guard cover
    if (openFactor < 0.95) {
        painter.save();
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(10, 10, 12, static_cast<int>(120 * (1.0 - openFactor * 0.6))));
        painter.drawRoundedRect(coverRect.translated(2, 3), 6.0, 6.0);
        painter.restore();
    }

    // Safety Cover outer shell
    QLinearGradient guardGrad(coverRect.topLeft(), coverRect.bottomRight());
    guardGrad.setColorAt(0.0, d_ptr->m_guardColor.lighter(130));
    guardGrad.setColorAt(0.4, d_ptr->m_guardColor);
    guardGrad.setColorAt(1.0, d_ptr->m_guardColor.darker(150));

    painter.setPen(QPen(QColor(40, 10, 15), 1.2));
    painter.setBrush(guardGrad);
    painter.drawRoundedRect(coverRect, 6.0, 6.0);

    // Warning Chevron / Hazard Stripes across the lower cover
    painter.save();
    QPainterPath clipPath;
    clipPath.addRoundedRect(coverRect, 6.0, 6.0);
    painter.setClipPath(clipPath);

    painter.setPen(QPen(QColor(245, 195, 35, 180), 3.0));
    for (double x = coverRect.left() - 20; x < coverRect.right() + 20; x += 12.0) {
        painter.drawLine(QPointF(x, coverRect.bottom()), QPointF(x + 16, coverRect.bottom() - 16));
    }

    // Inspection window (tinted transparent viewing window)
    QRectF winRect = coverRect.adjusted(8, 12, -8, -18);
    painter.setPen(QPen(QColor(20, 20, 20, 190), 1.0));
    painter.setBrush(QColor(30, 30, 35, 110));
    painter.drawRoundedRect(winRect, 3.0, 3.0);

    // Window glass specular streak
    painter.setPen(QPen(QColor(255, 255, 255, 70), 1.5));
    painter.drawLine(QPointF(winRect.left() + 3, winRect.top() + 3),
                     QPointF(winRect.right() - 3, winRect.bottom() - 3));

    painter.restore(); // restore clip

    // Metallic Side Hinge Brackets
    painter.setPen(QPen(QColor(40, 42, 45), 0.8));
    QLinearGradient hingeGrad(coverRect.left(), 0, coverRect.left() + 6, 0);
    hingeGrad.setColorAt(0.0, QColor(220, 225, 230));
    hingeGrad.setColorAt(1.0, QColor(90, 95, 100));
    painter.setBrush(hingeGrad);
    painter.drawRect(QRectF(coverRect.left() - 2, coverRect.top() + 2, 4, 10));
    painter.drawRect(QRectF(coverRect.right() - 2, coverRect.top() + 2, 4, 10));

    // Lift tab at the bottom of the guard
    QRectF liftTab(coverRect.center().x() - 12, coverRect.bottom() - 3, 24, 7);
    painter.setBrush(d_ptr->m_guardColor.darker(120));
    painter.drawRoundedRect(liftTab, 2.0, 2.0);

    painter.restore();
}

void IndustrialSwitch::paintEvent(QPaintEvent * /*event*/)
{
    // #282: on a screen of another logical DPI the texts and the size hints change. From Qt 6.6 a move that changes
    // only the logical DPI sends no FontChange, so the change is found here: the cache is drawn again and the layout
    // told, once
    if (d_ptr->m_cacheDpi != 0 && d_ptr->m_cacheDpi != logicalDpiY()) {
        d_ptr->m_cacheValid = false;
        updateGeometry();
    }
    if (!d_ptr->m_cacheValid || d_ptr->m_cachedBackground.size() != size() * devicePixelRatioF()) {
        renderStaticBackground();
    }

    QPainter painter(this);
    painter.drawPixmap(0, 0, d_ptr->m_cachedBackground);

    QRectF switchRect = calculateSwitchRect();

    // Draw active switch mechanism
    if (d_ptr->m_switchType == SwitchType::ToggleLever) {
        drawToggleLever(painter, switchRect, d_ptr->m_currentPos);
    } else {
        drawRocker(painter, switchRect, d_ptr->m_currentPos);
    }

    // Draw Status LED if enabled
    if (d_ptr->m_hasLed) {
        // Next to the ON label, its glow clear of every text (#44)
        drawLed(painter, layoutOf(*this, d_ptr.get()).led, internal::kSwitchLedRadius, isChecked());
    }

    // Draw Safety Guard over the switch if enabled
    if (d_ptr->m_hasSafetyGuard) {
        drawSafetyGuard(painter, switchRect);
    }

    // #243: disabled. A ⊘ in textColor at the centre of the body, over the lever, the rocker or the guard, on a disc of
    // the plate colour, so that its contrast does not depend on what is under it
    if (!isEnabled()) {
        const double disc = IndustrialSwitchPrivate::disabledDiscRadius(switchRect);
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(d_ptr->m_plateColor);
        painter.drawEllipse(switchRect.center(), disc, disc);
        painter.restore();
        internal::drawDisabledMark(painter, IndustrialSwitchPrivate::disabledMarkRect(switchRect), d_ptr->m_textColor);
    }

    // Focus ring (#183): solid, 2 px, in textColor (the colour of the labels on the plate), along the inside of the
    // plate from 2.25 to 4.25 px in from its edge, between the bevel and the corner screws. It keeps 1.5 px clear of
    // the bevel, so that at a fractional device pixel ratio no pixel holds both the bevel and the edge of the ring.
    // The layout lets a label, the LED or the open guard come into that band, so the ring leaves out their boxes,
    // 1 px around them: it never covers them. Its shape comes from the layout only, not from the state of the guard
    // or from an animation
    if (hasFocus()) {
        const QRectF plate = QRectF(rect()).adjusted(3, 3, -3, -3);
        painter.setClipPath(focusRingClip(layoutOf(*this, d_ptr.get()), QRectF(rect()), d_ptr->m_hasLed, d_ptr->m_hasSafetyGuard));
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(d_ptr->m_textColor, 2.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(plate.adjusted(3.25, 3.25, -3.25, -3.25), 2.75, 2.75);
    }
}

void IndustrialSwitch::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }

    // Safety guard logic
    if (d_ptr->m_hasSafetyGuard) {
        if (!d_ptr->m_isGuardOpen) {
            // Guard is closed: click flips the guard open!
            setGuardOpen(true);
            return;
        } else {
            // Guard is open: a click on the open guard (with a 4 px margin) closes it
            const QRectF openGuard = layoutOf(*this, d_ptr.get()).openGuard;
            if (openGuard.adjusted(-4, -4, 4, 4).contains(event->position())) {
                setGuardOpen(false);
                return;
            }
        }
    }

    // Switch actuation
    QRectF switchRect = calculateSwitchRect();
    if (d_ptr->m_positionCount == 2) {
        // Toggle state
        toggle();
    } else {
        // 3-position: check whether clicked top, middle, or bottom
        if (d_ptr->m_orientation == Qt::Vertical) {
            double relY = (event->position().y() - switchRect.top()) / switchRect.height();
            if (relY < 0.35) {
                setPosition(2); // Top (ON / POS 2)
            } else if (relY > 0.65) {
                setPosition(0); // Bottom (OFF / POS 0)
            } else {
                setPosition(1); // Center (POS 1)
            }
        } else {
            double relX = (event->position().x() - switchRect.left()) / switchRect.width();
            if (relX < 0.35) {
                setPosition(0);
            } else if (relX > 0.65) {
                setPosition(2);
            } else {
                setPosition(1);
            }
        }
    }

    d_ptr->m_isDragging = true;
}

void IndustrialSwitch::mouseMoveEvent(QMouseEvent *event)
{
    if (!d_ptr->m_isDragging || (d_ptr->m_hasSafetyGuard && !d_ptr->m_isGuardOpen)) {
        QWidget::mouseMoveEvent(event);
        return;
    }

    QRectF switchRect = calculateSwitchRect();
    if (d_ptr->m_orientation == Qt::Vertical) {
        double relY = (event->position().y() - switchRect.top()) / switchRect.height();
        relY = std::clamp(relY, 0.0, 1.0);
        if (d_ptr->m_positionCount == 2) {
            setPosition(relY < 0.5 ? 1 : 0);
        } else {
            if (relY < 0.33) setPosition(2);
            else if (relY > 0.66) setPosition(0);
            else setPosition(1);
        }
    } else {
        double relX = (event->position().x() - switchRect.left()) / switchRect.width();
        relX = std::clamp(relX, 0.0, 1.0);
        if (d_ptr->m_positionCount == 2) {
            setPosition(relX > 0.5 ? 1 : 0);
        } else {
            if (relX < 0.33) setPosition(0);
            else if (relX > 0.66) setPosition(2);
            else setPosition(1);
        }
    }
}

void IndustrialSwitch::mouseReleaseEvent(QMouseEvent *event)
{
    d_ptr->m_isDragging = false;
    QWidget::mouseReleaseEvent(event);
}

void IndustrialSwitch::keyPressEvent(QKeyEvent *event)
{
    // A closed guard blocks every key (#142): Space and Return open it, the others are not handled
    if (d_ptr->m_hasSafetyGuard && !d_ptr->m_isGuardOpen) {
        if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return) {
            setGuardOpen(true);
        } else {
            QWidget::keyPressEvent(event);
        }
        return;
    }

    switch (event->key()) {
    case Qt::Key_Space:
    case Qt::Key_Return:
        toggle();
        break;
    case Qt::Key_Up:
    case Qt::Key_Right:
        setPosition(std::min(d_ptr->m_position + 1, d_ptr->m_positionCount - 1));
        break;
    case Qt::Key_Down:
    case Qt::Key_Left:
        setPosition(std::max(d_ptr->m_position - 1, 0));
        break;
    default:
        QWidget::keyPressEvent(event);
    }
}

void IndustrialSwitch::wheelEvent(QWheelEvent *event)
{
    if (d_ptr->m_hasSafetyGuard && !d_ptr->m_isGuardOpen) {
        QWidget::wheelEvent(event);
        return;
    }

    int delta = event->angleDelta().y();
    if (delta > 0) {
        setPosition(std::min(d_ptr->m_position + 1, d_ptr->m_positionCount - 1));
    } else if (delta < 0) {
        setPosition(std::max(d_ptr->m_position - 1, 0));
    }
    event->accept();
}

} // namespace QtIndustrialWidgets
