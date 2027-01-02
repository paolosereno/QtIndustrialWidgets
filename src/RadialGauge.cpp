// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include <QtIndustrialWidgets/RadialGauge.h>

#include "internal/FontScale.h"
#include "internal/LinearGaugeScale.h"
#include "internal/RadialGauge_p.h"
#include "internal/NumberFormat.h"
#include "internal/RadialGaugeLayout.h"
#include "internal/RangeOrder.h"
#include "internal/ValueClassification.h"
#include "internal/ValueStateDrawing.h"

#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPaintEvent>
#include <QtGui/QResizeEvent>
#include <QtGui/QFontMetricsF>
#include <QtWidgets/QApplication>
#include <QtCore/QtMath>
#include <algorithm>
#include <cmath>

namespace QtIndustrialWidgets {

namespace {
constexpr int kMinimumSide = 90; // floor of minimumSizeHint()

// #64: rule (b) of #51: the ratio of the widget font to the application font, at the logical DPI of the widget (#227)
double fontScaleOf(const QWidget &widget)
{
    return internal::fontScale(widget.font(), QApplication::font(), &widget);
}
} // namespace

RadialGaugePrivate::Changes RadialGaugePrivate::applyInput()
{
    const double newValue = internal::shownValue(m_rawValue, m_minimum, m_maximum);
    const ValueState newState = internal::publicValueState(internal::classifyInput(m_rawValue, m_minimum, m_maximum));
    Changes changes;
    changes.value = !internal::sameShownValue(newValue, m_value);
    changes.state = (newState != m_valueState);
    m_value = newValue;
    m_valueState = newState;
    return changes;
}



RadialGauge::RadialGauge(QWidget *parent)
    : QWidget(parent)
    , d_ptr(std::make_unique<RadialGaugePrivate>())
{
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

RadialGauge::~RadialGauge() = default;

double RadialGauge::minimum() const { Q_D(const RadialGauge); return d->m_minimum; }
double RadialGauge::maximum() const { Q_D(const RadialGauge); return d->m_maximum; }
double RadialGauge::value() const { Q_D(const RadialGauge); return d->m_value; }
double RadialGauge::rawValue() const { Q_D(const RadialGauge); return d->m_rawValue; }
ValueState RadialGauge::valueState() const { Q_D(const RadialGauge); return d->m_valueState; }
int RadialGauge::precision() const { Q_D(const RadialGauge); return d->m_precision; }
QString RadialGauge::unit() const { Q_D(const RadialGauge); return d->m_unit; }
double RadialGauge::startAngle() const { Q_D(const RadialGauge); return d->m_startAngle; }
double RadialGauge::spanAngle() const { Q_D(const RadialGauge); return d->m_spanAngle; }
int RadialGauge::majorTicks() const { Q_D(const RadialGauge); return d->m_majorTicks; }
int RadialGauge::minorTicks() const { Q_D(const RadialGauge); return d->m_minorTicks; }
double RadialGauge::warningThreshold() const { Q_D(const RadialGauge); return d->m_warningThreshold; }
double RadialGauge::errorThreshold() const { Q_D(const RadialGauge); return d->m_errorThreshold; }
bool RadialGauge::thresholdBandsVisible() const { Q_D(const RadialGauge); return d->m_thresholdBandsVisible; }
bool RadialGauge::digitalDisplayVisible() const { Q_D(const RadialGauge); return d->m_digitalDisplayVisible; }

QColor RadialGauge::needleColor() const { Q_D(const RadialGauge); return d->m_needleColor; }
QColor RadialGauge::normalColor() const { Q_D(const RadialGauge); return d->m_normalColor; }
QColor RadialGauge::warningColor() const { Q_D(const RadialGauge); return d->m_warningColor; }
QColor RadialGauge::errorColor() const { Q_D(const RadialGauge); return d->m_errorColor; }
QColor RadialGauge::dialColor() const { Q_D(const RadialGauge); return d->m_dialColor; }
QColor RadialGauge::scaleColor() const { Q_D(const RadialGauge); return d->m_scaleColor; }
QColor RadialGauge::textColor() const { Q_D(const RadialGauge); return d->m_textColor; }
QColor RadialGauge::readoutColor() const { Q_D(const RadialGauge); return d->m_readoutColor; }
QColor RadialGauge::bezelColor() const { Q_D(const RadialGauge); return d->m_bezelColor; }



QSize RadialGauge::sizeHint() const
{
    return QSize(220, 220);
}

QSize RadialGauge::minimumSizeHint() const
{
    const double dpi = logicalDpiY();
    const double scale = fontScaleOf(*this);
    if (d_ptr->m_minimumSide == 0 || d_ptr->m_minimumSideDpi != dpi || d_ptr->m_minimumSideFontScale != scale) {
        d_ptr->m_minimumSide = d_ptr->computeMinimumSide(sizeHint().width(), font(), dpi, scale);
        d_ptr->m_minimumSideDpi = dpi;
        d_ptr->m_minimumSideFontScale = scale;
    }
    return QSize(d_ptr->m_minimumSide, d_ptr->m_minimumSide);
}

void RadialGauge::setValue(double val)
{
    // #151: the input is kept as it is; a NaN is shown as invalid, never as the last value
    const bool sameInput = (std::isnan(val) && std::isnan(d_ptr->m_rawValue)) || val == d_ptr->m_rawValue;
    d_ptr->m_rawValue = val;
    d_ptr->m_hasInput = true;
    const RadialGaugePrivate::Changes changes = d_ptr->applyInput();

    if (changes.value) {
        Q_EMIT valueChanged(d_ptr->m_value);

        // The zones of an invalid input are unknown: the last zone state is kept
        if (d_ptr->m_valueState != ValueState::Invalid) {
            bool isWarning = (d_ptr->m_value >= d_ptr->m_warningThreshold && d_ptr->m_value < d_ptr->m_errorThreshold);
            bool isError = (d_ptr->m_value >= d_ptr->m_errorThreshold);

            if (isWarning != d_ptr->m_wasWarning) {
                d_ptr->m_wasWarning = isWarning;
                Q_EMIT warningExceeded(isWarning);
            }
            if (isError != d_ptr->m_wasError) {
                d_ptr->m_wasError = isError;
                Q_EMIT errorExceeded(isError);
            }
        }
    }
    if (changes.state) {
        Q_EMIT valueStateChanged(d_ptr->m_valueState);
    }

    // An out-of-range input can change the readout without changing value()
    if (!sameInput) {
        update();
    }
}

void RadialGauge::setMinimum(double min)
{
    // #204: at or above the maximum, the maximum follows, keeping the span
    const internal::Range range = internal::rangeWithMinimum(min, d_ptr->m_minimum, d_ptr->m_maximum);
    setRange(range.minimum, range.maximum);
}

void RadialGauge::setMaximum(double max)
{
    // #204: at or below the minimum, the minimum follows, keeping the span
    const internal::Range range = internal::rangeWithMaximum(max, d_ptr->m_minimum, d_ptr->m_maximum);
    setRange(range.minimum, range.maximum);
}

void RadialGauge::setRange(double min, double max)
{
    if (!std::isfinite(min) || !std::isfinite(max) || min >= max) {
        return;
    }
    if (qFuzzyCompare(min, d_ptr->m_minimum) && qFuzzyCompare(max, d_ptr->m_maximum)) {
        return;
    }

    d_ptr->m_minimum = min;
    d_ptr->m_maximum = max;
    // #151: before the first setValue() there is no input: the initial value follows the range
    if (!d_ptr->m_hasInput) {
        d_ptr->m_rawValue = std::clamp(d_ptr->m_rawValue, min, max);
    }
    // #151: the last input is classified again against the new range
    const RadialGaugePrivate::Changes changes = d_ptr->applyInput();

    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT rangeChanged(d_ptr->m_minimum, d_ptr->m_maximum);
    Q_EMIT valueChanged(d_ptr->m_value);
    if (changes.state) {
        Q_EMIT valueStateChanged(d_ptr->m_valueState);
    }
    update();
}

void RadialGauge::setPrecision(int precision)
{
    precision = std::max(0, precision); // #204: clamped first, so a call that leaves it as it is changes nothing
    if (d_ptr->m_precision == precision) return;
    d_ptr->m_precision = precision;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setUnit(const QString &unit)
{
    if (d_ptr->m_unit == unit) return;
    d_ptr->m_unit = unit;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setStartAngle(double angle)
{
    if (!std::isfinite(angle) || qFuzzyCompare(d_ptr->m_startAngle, angle)) return;
    d_ptr->m_startAngle = angle;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setSpanAngle(double span)
{
    if (!std::isfinite(span) || span <= 0.0 || qFuzzyCompare(d_ptr->m_spanAngle, span)) return;
    d_ptr->m_spanAngle = span;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setMajorTicks(int count)
{
    if (d_ptr->m_majorTicks == count || count < 1) return;
    d_ptr->m_majorTicks = count;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setMinorTicks(int count)
{
    if (d_ptr->m_minorTicks == count || count < 0) return;
    d_ptr->m_minorTicks = count;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setWarningThreshold(double threshold)
{
    if (!std::isfinite(threshold) || qFuzzyCompare(d_ptr->m_warningThreshold, threshold)) return;
    d_ptr->m_warningThreshold = threshold;
    invalidateCache();
    Q_EMIT thresholdChanged(d_ptr->m_warningThreshold, d_ptr->m_errorThreshold);
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setErrorThreshold(double threshold)
{
    if (!std::isfinite(threshold) || qFuzzyCompare(d_ptr->m_errorThreshold, threshold)) return;
    d_ptr->m_errorThreshold = threshold;
    invalidateCache();
    Q_EMIT thresholdChanged(d_ptr->m_warningThreshold, d_ptr->m_errorThreshold);
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setThresholdBandsVisible(bool visible)
{
    if (d_ptr->m_thresholdBandsVisible == visible) return;
    d_ptr->m_thresholdBandsVisible = visible;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setDigitalDisplayVisible(bool visible)
{
    if (d_ptr->m_digitalDisplayVisible == visible) return;
    d_ptr->m_digitalDisplayVisible = visible;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setNeedleColor(const QColor &color)
{
    if (d_ptr->m_needleColor == color) return;
    d_ptr->m_needleColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setNormalColor(const QColor &color)
{
    if (d_ptr->m_normalColor == color) return;
    d_ptr->m_normalColor = color;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setWarningColor(const QColor &color)
{
    if (d_ptr->m_warningColor == color) return;
    d_ptr->m_warningColor = color;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setErrorColor(const QColor &color)
{
    if (d_ptr->m_errorColor == color) return;
    d_ptr->m_errorColor = color;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setDialColor(const QColor &color)
{
    if (d_ptr->m_dialColor == color) return;
    d_ptr->m_dialColor = color;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setScaleColor(const QColor &color)
{
    if (d_ptr->m_scaleColor == color) return;
    d_ptr->m_scaleColor = color;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setTextColor(const QColor &color)
{
    if (d_ptr->m_textColor == color) return;
    d_ptr->m_textColor = color;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setReadoutColor(const QColor &color)
{
    if (d_ptr->m_readoutColor == color) return;
    d_ptr->m_readoutColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::setBezelColor(const QColor &color)
{
    if (d_ptr->m_bezelColor == color) return;
    d_ptr->m_bezelColor = color;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void RadialGauge::invalidateCache()
{
    d_ptr->m_cacheDirty = true;
}

void RadialGauge::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    invalidateCache();
}

void RadialGauge::changeEvent(QEvent *event)
{
    // #51: the cached text uses the widget font, so a font change invalidates it too
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange) {
        invalidateCache();
        if (event->type() == QEvent::FontChange) {
            d_ptr->minimumSizeChanged(this);
        }
        update();
    }
    QWidget::changeEvent(event);
}

double RadialGaugePrivate::angleOf(double value) const
{
    if (m_maximum <= m_minimum) {
        return m_startAngle;
    }
    double factor = (value - m_minimum) / (m_maximum - m_minimum);
    factor = std::clamp(factor, 0.0, 1.0);
    return m_startAngle + factor * m_spanAngle;
}

RadialGaugePrivate::MinimumMetrics RadialGaugePrivate::minimumMetrics(const QFont &widgetFont) const
{
    QFont bold = widgetFont;
    bold.setBold(true);
    QFont plain = widgetFont;
    plain.setBold(false);
    MinimumMetrics metrics{internal::TextMetricsTable(bold), internal::TextMetricsTable(plain), {},
                           internal::formatFixed(m_minimum, m_precision), internal::formatFixed(m_maximum, m_precision)};
    for (const QString &text : majorLabelTexts()) metrics.labelTexts.push_back(text);
    return metrics;
}

QStringList RadialGaugePrivate::majorLabelTexts() const
{
    // The same values as the loop of scaleLayout(); the decimals are those of the whole scale (#208)
    std::vector<double> values;
    const double valueRange = m_maximum - m_minimum;
    for (int i = 0; i <= m_majorTicks; ++i) {
        values.push_back(m_minimum + static_cast<double>(i) / m_majorTicks * valueRange);
    }
    return internal::scaleLabelTexts(values, m_precision);
}

RadialGaugePrivate::LayoutKeeps RadialGaugePrivate::layoutKeeps(const ScaleLayout &layout, double width,
                                                                double height) const
{
    LayoutKeeps keeps;
    const std::vector<int> &hidden = layout.pod.hiddenLabels;
    auto shown = [&](int label) {
        const auto drawn = std::find(layout.labels.drawn.begin(), layout.labels.drawn.end(), label);
        const int slot = static_cast<int>(drawn - layout.labels.drawn.begin());
        return drawn != layout.labels.drawn.end() && std::find(hidden.begin(), hidden.end(), slot) == hidden.end();
    };
    keeps.first = shown(0);
    keeps.last = shown(m_majorTicks);
    // #290: the labels pulled inward to keep off the ticks could reach the pivot. A label off the pivot is also off the
    // ticks: radialLabelRadius() puts every label with a radius above 0 with its farthest corner within
    // radialLabelClearRadius(), and only a label too large for that circle is left at radius 0, on the centre, where it
    // always reaches the pivot
    const internal::RadialScaleGeometry geo = internal::radialScaleGeometry(std::min(width, height));
    for (size_t slot = 0; slot < layout.labelRects.size() && keeps.offPivot; ++slot) {
        keeps.offPivot = std::find(hidden.begin(), hidden.end(), static_cast<int>(slot)) != hidden.end()
                         || internal::radialLabelClearOfPivot(geo, width * 0.5, height * 0.5, layout.labelRects[slot]);
    }
    if (m_digitalDisplayVisible) {
        keeps.offScale = layout.pod.clearOfScale;
        keeps.value = layout.pod.showValue;
        keeps.unit = layout.pod.showUnit;
    }
    return keeps;
}

RadialGaugePrivate::ScaleLayout RadialGaugePrivate::scaleLayout(double width, double height, const QFont &widgetFont,
                                                                double logicalDpi, double fontScale,
                                                                MinimumMetrics *metrics) const
{
    const double side = std::min(width, height);
    const double radius = internal::radialScaleGeometry(side).radius;
    if (!(fontScale > 1.0)) {
        // The application font, or a smaller one: every text at its size times the font scale
        return scaleLayoutWithTexts(width, height, widgetFont, logicalDpi, fontScale,
                                    internal::radialLabelPixelSize(radius, fontScale), fontScale, metrics);
    }
    // #64: a larger font never makes a text smaller. The layout of the application font is the reference: the labels
    // grow by the largest factor up to the font scale whose layout keeps all that the reference keeps (both ends of the
    // scale, the display off the scale, the labels off the pivot, the value and the unit shown) with the value at least
    // as large; the unit grows with the font if its line fits its band and the layout keeps all that, else it stays at
    // its size of the application font; the reference itself when nothing larger does
    const int smallest = internal::radialLabelPixelSize(radius, 1.0);
    const int largest = internal::radialLabelPixelSize(radius, fontScale);
    const ScaleLayout reference = scaleLayoutWithTexts(width, height, widgetFont, logicalDpi, 1.0, smallest, 1.0, metrics);
    const LayoutKeeps required = layoutKeeps(reference, width, height);
    const auto keepsAll = [&](const ScaleLayout &layout) {
        const LayoutKeeps keeps = layoutKeeps(layout, width, height);
        return (keeps.first || !required.first) && (keeps.last || !required.last) && (keeps.offScale || !required.offScale)
               && (keeps.offPivot || !required.offPivot) && (keeps.value || !required.value)
               && (keeps.unit || !required.unit)
               && (!m_digitalDisplayVisible || !required.value || layout.pod.valueFontPx >= reference.pod.valueFontPx);
    };
    const int referenceUnitPx = reference.unitFont.pixelSize();
    bool unitAtReference = !m_digitalDisplayVisible || m_unit.isEmpty();
    for (const double unitScale : {fontScale, 1.0}) {
        if (unitScale == 1.0 && unitAtReference) {
            break; // the same layouts again
        }
        for (int px = largest; px >= smallest; --px) {
            ScaleLayout layout = scaleLayoutWithTexts(width, height, widgetFont, logicalDpi, fontScale, px, unitScale, metrics);
            unitAtReference = unitAtReference || layout.unitFont.pixelSize() == referenceUnitPx;
            if (keepsAll(layout)) {
                return layout;
            }
        }
    }
    return reference;
}

RadialGaugePrivate::ScaleLayout RadialGaugePrivate::scaleLayoutWithTexts(double width, double height,
                                                                         const QFont &widgetFont, double logicalDpi,
                                                                         double fontScale, int labelPx, double unitScale,
                                                                         MinimumMetrics *metrics) const
{
    const QPointF center(width * 0.5, height * 0.5);
    const internal::RadialScaleGeometry geo = internal::radialScaleGeometry(std::min(width, height));
    const double radius = geo.radius;

    ScaleLayout out;
    out.labelFont = widgetFont; // #51: the widget font, not the application font of the pixmap painter
    out.labelFont.setPixelSize(labelPx);
    out.labelFont.setBold(true);

    const QFontMetricsF fm(out.labelFont);
    const double valueRange = m_maximum - m_minimum;
    const QStringList texts = metrics ? QStringList() : majorLabelTexts();
    std::vector<internal::LayoutRect> allLabelRects;
    for (int i = 0; i <= m_majorTicks; ++i) {
        const double frac = static_cast<double>(i) / m_majorTicks;
        const double val = m_minimum + frac * valueRange;

        // Label box
        QString labelStr = metrics ? metrics->labelTexts[static_cast<size_t>(i)] : texts.at(i);
        const QRectF textRect = metrics ? metrics->bold.boundingRect(labelStr, labelPx) : fm.boundingRect(labelStr);
        out.labelTexts.push_back(labelStr);
        // #64: at the label radius, or nearer the centre where the box would reach the ticks
        allLabelRects.push_back(internal::radialLabelBox(geo, center.x(), center.y(), angleOf(val), textRect.width(),
                                                         textRect.height()));
    }

    // Labels: every k-th one, so that the drawn labels keep the LinearGauge minimum gap (#50);
    // all ticks are drawn by renderStaticScale()
    const double labelHeight = metrics ? metrics->bold.height(labelPx) : fm.height();
    out.labels = internal::layoutRadialScaleLabels(allLabelRects, internal::scaleLabelMinGap(labelHeight));
    for (int i : out.labels.drawn) {
        out.labelRects.push_back(allLabelRects[static_cast<size_t>(i)]);
    }

    // Digital display (recessed pod below pivot), sized and placed clear of the scale labels and of
    // the scale itself: at its preferred place or below the labels, whichever gives the larger value
    // font, or as a compact pod. The value has precedence over the labels (#43): those the pod would
    // cut are not drawn. The font is never below 7 pt: without room the unit goes first, then the
    // number, never the state indicator (#60). #64: the preferred value font follows the widget font, within the pod;
    // the floor does not (the label size of the application font)
    if (m_digitalDisplayVisible) {
        const double pad = std::max(3.0, radius * 0.04);
        const int minimumValuePx = std::max(internal::minimumReadoutPixelSize(logicalDpi), geo.labelFontPx);
        const int preferredValuePx = std::max(minimumValuePx, static_cast<int>(radius * 0.15 * fontScale));
        const QString minText = metrics ? metrics->minText : internal::formatFixed(m_minimum, m_precision);
        const QString maxText = metrics ? metrics->maxText : internal::formatFixed(m_maximum, m_precision);
        QFont valFont = widgetFont;
        valFont.setBold(true);
        auto valueWidth = [&](int px) {
            if (metrics) {
                return std::max(metrics->bold.horizontalAdvance(minText, px), metrics->bold.horizontalAdvance(maxText, px));
            }
            valFont.setPixelSize(px);
            const QFontMetricsF vfm(valFont);
            return std::max(vfm.horizontalAdvance(minText), vfm.horizontalAdvance(maxText));
        };
        auto valueHeight = [&](int px) {
            if (metrics) {
                return metrics->bold.height(px);
            }
            valFont.setPixelSize(px);
            return QFontMetricsF(valFont).height();
        };

        // #64: the unit follows the widget font too; a larger unit whose line does not fit the 0.14 r band above the
        // pod stays at its size of the application font
        out.unitFont = out.labelFont;
        out.unitFont.setBold(false);
        int unitPx = std::max(7, static_cast<int>(radius * 0.07 * unitScale));
        if (unitScale > 1.0) {
            const double line = metrics ? metrics->plain.height(unitPx) : [&]() {
                QFont f = out.unitFont;
                f.setPixelSize(unitPx);
                return QFontMetricsF(f).height();
            }();
            if (line > radius * 0.14) {
                unitPx = std::max(7, static_cast<int>(radius * 0.07));
            }
        }
        out.unitFont.setPixelSize(unitPx);

        internal::PodLayoutInput in;
        in.centerX = center.x();
        in.centerY = center.y();
        in.radius = radius;
        in.labelRects = out.labelRects;
        if (m_unit.isEmpty()) {
            in.unitWidth = 0.0;
        } else {
            in.unitWidth = metrics ? metrics->plain.horizontalAdvance(m_unit, out.unitFont.pixelSize())
                                   : QFontMetricsF(out.unitFont).horizontalAdvance(m_unit);
        }
        in.padding = pad;
        in.preferredFontPx = preferredValuePx;
        in.minimumFontPx = minimumValuePx;
        in.valueWidth = valueWidth;
        in.valueHeight = valueHeight;
        if (metrics) {
            in.indicatorWidth = std::max(metrics->bold.horizontalAdvance(QStringLiteral("---"), minimumValuePx),
                                         metrics->bold.capHeight(minimumValuePx));
        } else {
            valFont.setPixelSize(minimumValuePx);
            const QFontMetricsF indicatorMetrics(valFont);
            in.indicatorWidth = std::max(indicatorMetrics.horizontalAdvance(QStringLiteral("---")), indicatorMetrics.capHeight());
        }
        in.scaleInnerRadius = geo.majorTickInner - internal::podLabelMargin(radius);
        in.scaleStartAngle = m_startAngle;
        in.scaleSpanAngle = m_spanAngle;
        out.pod = internal::layoutDigitalPod(in);
    }
    return out;
}

bool RadialGaugePrivate::sideKeepsScaleEnds(int side, bool lastLabelRequired, const QFont &widgetFont,
                                            double logicalDpi, double fontScale, MinimumMetrics *metrics) const
{
    // #290: every label drawn also keeps off the pivot (and so off the ticks: layoutKeeps())
    const LayoutKeeps keeps = layoutKeeps(scaleLayout(side, side, widgetFont, logicalDpi, fontScale, metrics), side, side);
    return keeps.offScale && keeps.offPivot && keeps.first && (!lastLabelRequired || keeps.last);
}

int RadialGaugePrivate::computeMinimumSide(int ceiling, const QFont &widgetFont, double logicalDpi, double fontScale) const
{
    // #184: each text measured once in the whole search, not at every side tried. The table is dropped at the end
    // of the computation, so it never holds metrics of an earlier font or configuration
    MinimumMetrics table = minimumMetrics(widgetFont);
    MinimumMetrics *metrics = m_minimumWithoutTable ? nullptr : &table;
    auto search = [&]() {
        // Ends that lie on each other at the preferred size never both fit (#60, part b): the first one is drawn
        const std::vector<int> &drawn = scaleLayout(ceiling, ceiling, widgetFont, logicalDpi, fontScale, metrics).labels.drawn;
        const bool lastLabelRequired = std::find(drawn.begin(), drawn.end(), m_majorTicks) != drawn.end();

        // From the top, since a larger side is not always better: the labels grow in steps. The whole
        // range from the result up keeps the ends, and the ceiling is returned even if it does not
        if (!sideKeepsScaleEnds(ceiling, lastLabelRequired, widgetFont, logicalDpi, fontScale, metrics)) {
            return ceiling;
        }
        int side = ceiling;
        while (side > kMinimumSide && sideKeepsScaleEnds(side - 1, lastLabelRequired, widgetFont, logicalDpi, fontScale, metrics)) {
            --side;
        }
        return side;
    };
    const int side = search();
    m_lastMinimumMeasures = {table.bold.measures(), table.plain.measures()};
    return side;
}

double RadialGauge::valueToAngle(double val) const
{
    return d_ptr->angleOf(val);
}

void RadialGauge::renderStaticScale(const QSize &targetSize)
{
    qreal dpr = devicePixelRatioF();
    QSize pixmapSize = (targetSize * dpr);
    if (pixmapSize.isEmpty()) {
        return;
    }

    d_ptr->m_cachePixmap = QPixmap(pixmapSize);
    d_ptr->m_cacheDpi = logicalDpiY();
    const double fontScale = fontScaleOf(*this);
    d_ptr->m_cacheFontScale = fontScale;
    d_ptr->m_cachePixmap.setDevicePixelRatio(dpr);
    d_ptr->m_cachePixmap.fill(Qt::transparent);

    QPainter painter(&d_ptr->m_cachePixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const double w = targetSize.width();
    const double h = targetSize.height();
    const double side = std::min(w, h);
    const QPointF center(w * 0.5, h * 0.5);
    const internal::RadialScaleGeometry geo = internal::radialScaleGeometry(side);
    const double radius = geo.radius;
    d_ptr->m_podRect = QRectF();

    if (radius <= 5.0) {
        d_ptr->m_cacheDirty = false;
        return;
    }

    // 1. Outer Bezel Ring (Machined metal / industrial casing effect)
    QRadialGradient bezelGrad(center, radius);
    bezelGrad.setColorAt(0.0, d_ptr->m_dialColor.lighter(110));
    bezelGrad.setColorAt(0.85, d_ptr->m_dialColor);
    bezelGrad.setColorAt(0.96, d_ptr->m_bezelColor.lighter(130));
    bezelGrad.setColorAt(1.0, d_ptr->m_bezelColor.darker(140));

    painter.setPen(QPen(d_ptr->m_bezelColor.darker(160), 1.5));
    painter.setBrush(bezelGrad);
    painter.drawEllipse(center, radius, radius);

    // Subtle inner shadow ring
    const double innerRadius = radius * 0.95;
    QRadialGradient dialGrad(center, innerRadius);
    dialGrad.setColorAt(0.0, d_ptr->m_dialColor.lighter(105));
    dialGrad.setColorAt(0.7, d_ptr->m_dialColor);
    dialGrad.setColorAt(1.0, d_ptr->m_dialColor.darker(125));

    painter.setPen(QPen(d_ptr->m_dialColor.darker(150), 1.0));
    painter.setBrush(dialGrad);
    painter.drawEllipse(center, innerRadius, innerRadius);

    const double arcRadius = geo.arcRadius;
    const double arcWidth = geo.arcWidth;

    // Helper lambda to draw smooth arc path between two values
    auto drawArcSegment = [&](double vStart, double vEnd, const QColor &color) {
        if (vStart >= vEnd) return;
        double a1 = valueToAngle(vStart);
        double a2 = valueToAngle(vEnd);
        int steps = std::max(6, static_cast<int>(std::abs(a2 - a1) * 0.5));

        QPainterPath path;
        for (int i = 0; i <= steps; ++i) {
            double angle = a1 + (a2 - a1) * (static_cast<double>(i) / steps);
            double rad = (angle - 90.0) * M_PI / 180.0;
            double px = center.x() + arcRadius * std::cos(rad);
            double py = center.y() + arcRadius * std::sin(rad);
            if (i == 0) {
                path.moveTo(px, py);
            } else {
                path.lineTo(px, py);
            }
        }
        QPen arcPen(color, arcWidth, Qt::SolidLine, Qt::FlatCap);
        painter.strokePath(path, arcPen);
    };

    // 2. Colored Threshold Bands
    if (d_ptr->m_thresholdBandsVisible) {
        double vNormEnd = std::min(d_ptr->m_warningThreshold, d_ptr->m_maximum);
        double vWarnEnd = std::min(d_ptr->m_errorThreshold, d_ptr->m_maximum);

        if (d_ptr->m_warningThreshold > d_ptr->m_minimum) {
            drawArcSegment(d_ptr->m_minimum, vNormEnd, d_ptr->m_normalColor);
        }
        if (d_ptr->m_errorThreshold > d_ptr->m_warningThreshold && d_ptr->m_warningThreshold < d_ptr->m_maximum) {
            drawArcSegment(d_ptr->m_warningThreshold, vWarnEnd, d_ptr->m_warningColor);
        }
        if (d_ptr->m_errorThreshold < d_ptr->m_maximum) {
            drawArcSegment(d_ptr->m_errorThreshold, d_ptr->m_maximum, d_ptr->m_errorColor);
        }
    }

    // 3. Ticks and Labels
    const double tickOuter = geo.tickOuter;
    const double majorTickInner = geo.majorTickInner;
    const double minorTickInner = geo.minorTickInner;

    int totalMinorDivisions = d_ptr->m_majorTicks * (d_ptr->m_minorTicks + 1);
    double valueRange = d_ptr->m_maximum - d_ptr->m_minimum;

    // Minor ticks
    if (d_ptr->m_minorTicks > 0) {
        QPen minorPen(d_ptr->m_scaleColor.darker(120), std::max(1.0, radius * 0.012), Qt::SolidLine, Qt::RoundCap);
        painter.setPen(minorPen);

        for (int i = 0; i <= totalMinorDivisions; ++i) {
            if (i % (d_ptr->m_minorTicks + 1) == 0) continue; // Skip major ticks
            double frac = static_cast<double>(i) / totalMinorDivisions;
            double val = d_ptr->m_minimum + frac * valueRange;
            double angle = valueToAngle(val);
            double rad = (angle - 90.0) * M_PI / 180.0;
            double cosR = std::cos(rad);
            double sinR = std::sin(rad);

            QPointF p1(center.x() + minorTickInner * cosR, center.y() + minorTickInner * sinR);
            QPointF p2(center.x() + tickOuter * cosR, center.y() + tickOuter * sinR);
            painter.drawLine(p1, p2);
        }
    }

    // Major ticks; labels and digital display as laid out by scaleLayout()
    const RadialGaugePrivate::ScaleLayout scale = d_ptr->scaleLayout(w, h, this->font(), logicalDpiY(), fontScale);
    const internal::PodLayout &layout = scale.pod;
    d_ptr->m_lastLayout = scale;

    QPen majorPen(d_ptr->m_scaleColor, geo.majorTickWidth, Qt::SolidLine, Qt::RoundCap);
    painter.setPen(majorPen);
    for (int i = 0; i <= d_ptr->m_majorTicks; ++i) {
        double frac = static_cast<double>(i) / d_ptr->m_majorTicks;
        double val = d_ptr->m_minimum + frac * valueRange;
        double angle = valueToAngle(val);
        double rad = (angle - 90.0) * M_PI / 180.0;
        double cosR = std::cos(rad);
        double sinR = std::sin(rad);

        QPointF p1(center.x() + majorTickInner * cosR, center.y() + majorTickInner * sinR);
        QPointF p2(center.x() + tickOuter * cosR, center.y() + tickOuter * sinR);
        painter.drawLine(p1, p2);
    }

    painter.setFont(scale.labelFont);
    painter.setPen(d_ptr->m_textColor);
    for (size_t i = 0; i < scale.labels.drawn.size(); ++i) {
        if (std::find(layout.hiddenLabels.begin(), layout.hiddenLabels.end(), static_cast<int>(i)) != layout.hiddenLabels.end()) {
            continue;
        }
        const internal::LayoutRect &r = scale.labelRects[i];
        // TextDontClip: the glyphs can exceed boundingRect() (CoreText on macOS, see #31 / #35);
        // the rectangle only positions the label
        painter.drawText(QRectF(r.x, r.y, r.w, r.h), Qt::AlignCenter | Qt::TextDontClip,
                         scale.labelTexts[static_cast<size_t>(scale.labels.drawn[i])]);
    }

    if (d_ptr->m_digitalDisplayVisible) {
        const QRectF podRect(layout.pod.x, layout.pod.y, layout.pod.w, layout.pod.h);
        d_ptr->m_podRect = podRect;
        d_ptr->m_valueFontPx = layout.valueFontPx;
        d_ptr->m_valueShown = layout.showValue;

        if (!podRect.isEmpty()) {
            // Recessed LCD box, opaque so that the readout contrast does not depend on the dial (#159): the
            // default errorColor() reaches 4.5:1 down to the bottom of the gradient
            QLinearGradient podGrad(podRect.topLeft(), podRect.bottomLeft());
            podGrad.setColorAt(0.0, QColor(10, 12, 16));
            podGrad.setColorAt(1.0, QColor(18, 21, 28));

            painter.setPen(QPen(d_ptr->m_bezelColor.darker(120), 1.2));
            painter.setBrush(podGrad);
            painter.drawRoundedRect(podRect, 4.0, 4.0);

            // Static unit text on the dial
            if (!d_ptr->m_unit.isEmpty() && layout.showUnit) {
                painter.setFont(scale.unitFont);
                const QRectF unitRect(layout.unit.x, layout.unit.y, layout.unit.w, layout.unit.h);
                painter.setPen(d_ptr->m_scaleColor.darker(110));
                painter.drawText(unitRect, Qt::AlignCenter, d_ptr->m_unit);
            }
        }
    }

    d_ptr->m_cacheDirty = false;
}

void RadialGauge::paintEvent(QPaintEvent *)
{
    // #177: a window moved to a screen of another logical DPI is repainted. The minimum depends on that DPI (the
    // state indicator at 7 pt), so from this repaint the layout gets the new one, once
    // #64: so does the font scale, which compares the widget font with the application font at that DPI
    if (d_ptr->m_minimumSide != 0
        && (d_ptr->m_minimumSideDpi != logicalDpiY() || d_ptr->m_minimumSideFontScale != fontScaleOf(*this))) {
        d_ptr->minimumSizeChanged(this);
    }

    if (d_ptr->m_cacheDirty || d_ptr->m_cachePixmap.size() != (size() * devicePixelRatioF())
        || d_ptr->m_cacheDpi != logicalDpiY() || d_ptr->m_cacheFontScale != fontScaleOf(*this)) {
        renderStaticScale(size());
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    // 1. Fast blit of cached static dial face
    painter.drawPixmap(0, 0, d_ptr->m_cachePixmap);

    const double w = width();
    const double h = height();
    const double side = std::min(w, h);
    const QPointF center(w * 0.5, h * 0.5);
    const double radius = (side * 0.5) - 4.0;

    if (radius <= 5.0) return;

    const ValueState state = d_ptr->m_valueState;

    // 2. Dynamic Digital Readout (pod geometry and font from renderStaticScale())
    if (d_ptr->m_digitalDisplayVisible && !d_ptr->m_podRect.isEmpty()) {
        const QRectF podRect = d_ptr->m_podRect;

        const QString valStr = internal::gaugeReadoutText(internal::inputStateOf(state), d_ptr->m_rawValue,
                                                          d_ptr->m_minimum, d_ptr->m_maximum, d_ptr->m_precision);
        QFont valFont = font();
        valFont.setPixelSize(d_ptr->m_valueFontPx);
        valFont.setBold(true);
        // Greyscale antialiasing, as before the pod was opaque (#159): no coloured glyph edges
        valFont.setStyleStrategy(QFont::StyleStrategy(valFont.styleStrategy() | QFont::NoSubpixelAntialias));

        QColor displayColor = d_ptr->m_readoutColor;
        if (state != ValueState::Invalid) {
            if (d_ptr->m_value >= d_ptr->m_errorThreshold) {
                displayColor = d_ptr->m_errorColor;
            } else if (d_ptr->m_value >= d_ptr->m_warningThreshold) {
                displayColor = d_ptr->m_warningColor;
            }
        }

        if (state == ValueState::Valid) {
            if (d_ptr->m_valueShown) {
                painter.setFont(valFont);
                painter.setPen(displayColor);
                painter.drawText(podRect, Qt::AlignCenter, valStr);
            }
        } else {
            // #151: triangle for an out-of-range input, text made smaller if needed to fit the pod;
            // #60: not below 7 pt, and without the number if it still does not fit
            internal::drawStateReadout(painter, podRect, valFont, valStr, internal::inputStateOf(state), displayColor,
                                       internal::minimumReadoutPixelSize(logicalDpiY()));
        }
    }

    // 3. Dynamic Vector Needle (#151: none for an invalid input)
    if (state != ValueState::Invalid) {
        double needleAngle = valueToAngle(d_ptr->m_value);
        const double needleLen = radius * 0.76;
        const double needleTail = radius * 0.18;
        const double needleBaseW = std::max(2.5, radius * 0.042);

        painter.save();
        painter.translate(center);
        painter.rotate(needleAngle);

        // Left half (light metallic facet)
        QPolygonF leftPolygon;
        leftPolygon << QPointF(0.0, -needleLen)
                    << QPointF(-needleBaseW, 0.0)
                    << QPointF(-needleBaseW * 0.5, needleTail)
                    << QPointF(0.0, needleTail)
                    << QPointF(0.0, -needleLen);

        painter.setPen(Qt::NoPen);
        painter.setBrush(d_ptr->m_needleColor.lighter(125));
        painter.drawPolygon(leftPolygon);

        // Right half (shaded metallic facet)
        QPolygonF rightPolygon;
        rightPolygon << QPointF(0.0, -needleLen)
                     << QPointF(0.0, needleTail)
                     << QPointF(needleBaseW * 0.5, needleTail)
                     << QPointF(needleBaseW, 0.0)
                     << QPointF(0.0, -needleLen);

        painter.setBrush(d_ptr->m_needleColor.darker(120));
        painter.drawPolygon(rightPolygon);

        // Sharp central ridge line for 3D needle look
        painter.setPen(QPen(QColor(255, 255, 255, 160), 1.0));
        painter.drawLine(QPointF(0.0, -needleLen + 4.0), QPointF(0.0, needleTail - 2.0));

        painter.restore();
    }

    // 4. Center Pivot Cap (multi-stage chrome / industrial hub)
    const double pivotRadius = internal::radialScaleGeometry(side).pivotRadius;

    // Outer rim
    QRadialGradient pivotGrad(center, pivotRadius);
    pivotGrad.setColorAt(0.0, d_ptr->m_bezelColor.lighter(150));
    pivotGrad.setColorAt(0.7, d_ptr->m_bezelColor.darker(110));
    pivotGrad.setColorAt(1.0, d_ptr->m_bezelColor.darker(180));

    painter.setPen(QPen(d_ptr->m_dialColor.darker(180), internal::kPivotPenWidth));
    painter.setBrush(pivotGrad);
    painter.drawEllipse(center, pivotRadius, pivotRadius);

    // Inner cap
    const double innerPivot = pivotRadius * 0.65;
    QRadialGradient capGrad(center, innerPivot);
    capGrad.setColorAt(0.0, QColor(220, 225, 230));
    capGrad.setColorAt(0.5, d_ptr->m_dialColor.lighter(130));
    capGrad.setColorAt(1.0, d_ptr->m_dialColor);

    painter.setPen(Qt::NoPen);
    painter.setBrush(capGrad);
    painter.drawEllipse(center, innerPivot, innerPivot);

    // Subtle specular reflection dot on cap
    painter.setBrush(QColor(255, 255, 255, 180));
    painter.drawEllipse(QPointF(center.x() - innerPivot * 0.3, center.y() - innerPivot * 0.3),
                       innerPivot * 0.25, innerPivot * 0.25);
}

} // namespace QtIndustrialWidgets
