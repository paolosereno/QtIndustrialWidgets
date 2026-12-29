// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include <QtIndustrialWidgets/IndustrialKnob.h>
#include "internal/IndustrialKnob_p.h"
#include "internal/RasterMargin.h"

#include "internal/FontScale.h"
#include "internal/IndustrialKnobAccessible.h"
#include "internal/LinearGaugeScale.h"
#include "internal/NumberFormat.h"
#include "internal/RadialGaugeLayout.h"
#include "internal/ValueStateDrawing.h"
#include "internal/WheelNotches.h"

#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QPaintEvent>
#include <QtGui/QResizeEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QWheelEvent>
#include <QtGui/QKeyEvent>
#include <QtGui/QFontMetricsF>
#include <QtCore/QtMath>
#include <QtWidgets/QApplication>
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

namespace QtIndustrialWidgets {

double IndustrialKnobPrivate::angleOf(double value) const
{
    if (m_maximum <= m_minimum) return m_startAngle;
    double factor = (value - m_minimum) / (m_maximum - m_minimum);
    factor = std::clamp(factor, 0.0, 1.0);
    return m_startAngle + factor * m_spanAngle;
}

double IndustrialKnobPrivate::valueAtScaleAngle(double angle) const
{
    const double factor = std::clamp(angle / m_spanAngle, 0.0, 1.0);
    return m_minimum + factor * (m_maximum - m_minimum);
}

int IndustrialKnobPrivate::tickCount() const
{
    return std::max(1, m_mode == IndustrialKnob::KnobMode::Discrete ? m_discreteSteps - 1 : m_majorTicks);
}

std::vector<QString> IndustrialKnobPrivate::labelTexts() const
{
    const int ticks = tickCount();
    std::vector<QString> texts;
    texts.reserve(static_cast<size_t>(ticks) + 1);
    m_labelFormats += static_cast<quint64>(ticks) + 1;
    if (m_mode == IndustrialKnob::KnobMode::Discrete) {
        for (int i = 0; i <= ticks; ++i) texts.push_back(QString::number(i + 1));
        return texts;
    }
    // The decimals are those of the whole scale (#208)
    std::vector<double> values;
    values.reserve(static_cast<size_t>(ticks) + 1);
    for (int i = 0; i <= ticks; ++i) {
        const double frac = static_cast<double>(i) / ticks;
        values.push_back(m_minimum + frac * (m_maximum - m_minimum));
    }
    for (const QString &text : internal::scaleLabelTexts(values, m_precision)) texts.push_back(text);
    return texts;
}

IndustrialKnobPrivate::MinimumMetrics IndustrialKnobPrivate::minimumMetrics(const QFont &widgetFont) const
{
    QFont labelFont = widgetFont;
    labelFont.setBold(true); // as labelsAt() draws the labels
    MinimumMetrics metrics(labelFont);
    metrics.labelTexts = labelTexts();
    const int ticks = tickCount();
    for (int i = 0; i <= ticks; ++i) {
        const double frac = static_cast<double>(i) / ticks;
        metrics.angles.push_back(internal::knobLabelAngle(angleOf(m_minimum + frac * (m_maximum - m_minimum))));
    }
    return metrics;
}

IndustrialKnobPrivate::MinimumMetrics::LabelSizes &
IndustrialKnobPrivate::minimumLabelSizes(int pixelSize, const QFont &widgetFont, double dpr, MinimumMetrics &metrics) const
{
    auto found = metrics.sizes.find(pixelSize);
    if (found != metrics.sizes.end()) return found->second;
    if (m_labelInkDpr != dpr || m_labelInk.size() > kMaximumLabelInks) {
        m_labelInk.clear();
        m_labelBoxWidths.clear();
        m_labelInkDpr = dpr;
    }
    MinimumMetrics::LabelSizes sizes;
    sizes.font = widgetFont;
    sizes.font.setPixelSize(pixelSize);
    sizes.font.setBold(true);
    sizes.pixelSize = pixelSize;
    for (const QString &text : metrics.labelTexts) {
        const QRectF textRect = metrics.table.boundingRect(text, pixelSize);
        sizes.labels.push_back({labelBoxWidth(textRect, text, sizes.font), textRect.height(), false, {}});
    }
    sizes.minGap = internal::scaleLabelMinGap(metrics.table.height(pixelSize));
    return metrics.sizes.emplace(pixelSize, std::move(sizes)).first->second;
}

const internal::TextInkBox &IndustrialKnobPrivate::minimumLabelInk(MinimumMetrics::LabelSizes &sizes, size_t label,
                                                                   double dpr, const MinimumMetrics &metrics) const
{
    MinimumMetrics::LabelSize &size = sizes.labels[label];
    if (!size.inkMeasured) {
        // Measured when a decision first reads it, once per computation (and kept in m_labelInk for the paint)
        const QString &text = metrics.labelTexts[label];
        const std::pair<QString, int> key(text, sizes.pixelSize);
        auto ink = m_labelInk.find(key);
        if (ink == m_labelInk.end()) {
            ink = m_labelInk.emplace(key, measureLabelInk(text, sizes.font, size.w, size.h, dpr)).first;
            ++m_labelInkMeasures;
        }
        size.ink = ink->second.ink;
        size.inkMeasured = true;
    }
    return size.ink;
}

namespace {

// #64: rule (b) of #51: the ratio of the widget font to the application font, at the logical DPI of the widget (#227)
double fontScaleOf(const QWidget &widget)
{
    return internal::fontScale(widget.font(), QApplication::font(), &widget);
}

internal::LayoutRect inkOfBox(const internal::LayoutRect &box, const internal::TextInkBox &ink)
{
    const double centerX = box.x + box.w * 0.5;
    const double centerY = box.y + box.h * 0.5;
    return {centerX + ink.left, centerY + ink.top, ink.right - ink.left, ink.bottom - ink.top};
}

} // namespace

void IndustrialKnobPrivate::minimumLabelsAt(const internal::KnobScaleGeometry &geometry, const QFont &widgetFont,
                                            double dpr, MinimumMetrics &metrics) const
{
    MinimumMetrics::LabelSizes &sizes = minimumLabelSizes(geometry.labelFontPx, widgetFont, dpr, metrics);
    metrics.boxes.clear();
    for (size_t i = 0; i < sizes.labels.size(); ++i) {
        const MinimumMetrics::LabelSize &label = sizes.labels[i];
        metrics.boxes.push_back(internal::knobLabelBoxOnDevicePixel(geometry, metrics.angles[i], label.w, label.h, dpr));
    }
    metrics.labels = internal::layoutRadialScaleLabels(metrics.boxes, sizes.minGap);
    // The ink of the drawn labels only: the others are never read
    metrics.ink.assign(sizes.labels.size(), internal::LayoutRect());
    for (int i : metrics.labels.drawn) {
        const size_t label = static_cast<size_t>(i);
        metrics.ink[label] = inkOfBox(metrics.boxes[label], minimumLabelInk(sizes, label, dpr, metrics));
    }
}

bool IndustrialKnobPrivate::minimumLabelsInside(const internal::KnobScaleGeometry &geometry, double width, double height,
                                                const internal::LayoutRect *keepOut, const QFont &widgetFont,
                                                double dpr, MinimumMetrics &metrics) const
{
    MinimumMetrics::LabelSizes &sizes = minimumLabelSizes(geometry.labelFontPx, widgetFont, dpr, metrics);
    if (sizes.labels.empty()) return true;
    metrics.boxes.clear();
    for (size_t i = 0; i < sizes.labels.size(); ++i) {
        const MinimumMetrics::LabelSize &label = sizes.labels[i];
        metrics.boxes.push_back(internal::knobLabelBoxOnDevicePixel(geometry, metrics.angles[i], label.w, label.h, dpr));
    }
    // Whether the ink of a label lies inside, worked out (and its ink measured) when first needed
    std::vector<signed char> &state = metrics.labelInside;
    state.assign(sizes.labels.size(), -1);
    const auto inside = [&](int i) {
        const size_t label = static_cast<size_t>(i);
        if (state[label] < 0) {
            const internal::LayoutRect ink = inkOfBox(metrics.boxes[label], minimumLabelInk(sizes, label, dpr, metrics));
            state[label] = internal::knobLabelInside(ink, width, height, keepOut) ? 1 : 0;
        }
        return state[label] != 0;
    };
    // The first label is drawn at every selection (layoutRadialScaleLabels()): outside, nothing else matters
    if (!inside(0)) return false;
    const int n = static_cast<int>(sizes.labels.size()) - 1;
    // Every label inside: so are the drawn ones, whatever the selection
    bool allInside = true;
    for (int i = 1; i <= n && allInside; ++i) allInside = inside(i);
    if (allInside) return true;
    // The selection draws every d-th label for the smallest divisor d of n whose labels keep the gap, or d = n; the
    // last label unless it clashes with the first. Walking the divisors up, the answer is known as soon as the
    // selection stops there, or every divisor left draws a label outside, or none does
    const double gap = internal::radialScaleLabelGap(sizes.minGap);
    const bool endsClash = internal::radialScaleEndsClash(metrics.boxes, gap);
    std::vector<int> &divisors = metrics.divisors;
    std::vector<char> &clear = metrics.divisorInside;
    divisors.clear();
    clear.clear();
    for (int d = 1; d <= n; ++d) {
        if (n % d != 0) continue;
        bool labelsClear = true;
        for (int i = d; i <= n && labelsClear; i += d) {
            if (i == n && endsClash) continue;
            labelsClear = inside(i);
        }
        divisors.push_back(d);
        clear.push_back(labelsClear ? 1 : 0);
    }
    for (size_t k = 0; k < divisors.size(); ++k) {
        if (std::all_of(clear.begin() + static_cast<std::ptrdiff_t>(k), clear.end(), [&](char c) { return c == clear[k]; })) {
            return clear[k] != 0;
        }
        if (internal::radialScaleStepFits(metrics.boxes, gap, endsClash, divisors[k], metrics.labels.drawn)) {
            return clear[k] != 0;
        }
    }
    return clear.back() != 0; // Not reached: the last divisor is n, where every divisor left agrees
}

IndustrialKnobPrivate::ScaleLayout IndustrialKnobPrivate::labelsAt(const internal::KnobScaleGeometry &geometry,
                                                                   const QFont &widgetFont, double dpr,
                                                                   MinimumMetrics *metrics) const
{
    if (m_labelInkDpr != dpr || m_labelInk.size() > kMaximumLabelInks) {
        m_labelInk.clear();
        m_labelBoxWidths.clear();
        m_labelInkDpr = dpr;
    }

    ScaleLayout out;
    out.geometry = geometry;
    out.font = widgetFont; // #51: the widget font, not the application font of the pixmap painter
    out.font.setPixelSize(geometry.labelFontPx);
    out.font.setBold(true);

    // #60: every tick is drawn, but only the labels that keep the minimum gap (selection of #50)
    const QFontMetricsF fm(out.font);
    const int ticks = tickCount();
    const std::vector<QString> texts = metrics ? std::vector<QString>() : labelTexts();
    for (int i = 0; i <= ticks; ++i) {
        const double frac = static_cast<double>(i) / ticks;
        const double val = m_minimum + frac * (m_maximum - m_minimum);
        out.texts.push_back(metrics ? metrics->labelTexts[static_cast<size_t>(i)] : texts[static_cast<size_t>(i)]);
        const QString &text = out.texts.back();
        const QRectF textRect = metrics ? metrics->table.boundingRect(text, geometry.labelFontPx) : fm.boundingRect(text);
        out.angles.push_back(angleOf(val));
        // #226: each label at its own radius, kKnobTickGap beyond the end of the ticks
        double boxWidth = textRect.width();
        if (letterSpaced(out.font)) {
            const std::pair<QString, int> key(text, geometry.labelFontPx);
            auto width = m_labelBoxWidths.find(key);
            if (width == m_labelBoxWidths.end()) {
                width = m_labelBoxWidths.emplace(key, labelBoxWidth(textRect, text, out.font)).first;
            }
            boxWidth = width->second;
        }
        const internal::LayoutRect box =
            internal::knobLabelBoxOnDevicePixel(geometry, out.angles.back(), boxWidth, textRect.height(), dpr);
        out.boxes.push_back(box);

        // The glyphs can leave the rectangle of the metrics (CoreText on macOS, see #31 / #35): the edge of the
        // widget is checked against the pixels. From the box to the ink, only the box moves with the radius
        const std::pair<QString, int> key(text, geometry.labelFontPx);
        auto ink = m_labelInk.find(key);
        if (ink == m_labelInk.end()) {
            ink = m_labelInk.emplace(key, measureLabelInk(text, out.font, box.w, box.h, dpr)).first;
                ++m_labelInkMeasures;
        }
        out.ink.push_back(inkOfBox(box, ink->second.ink));
        out.shifts.push_back(ink->second.shift);
    }
    const double labelHeight = metrics ? metrics->table.height(geometry.labelFontPx) : fm.height();
    out.labels = internal::layoutRadialScaleLabels(out.boxes, internal::scaleLabelMinGap(labelHeight));
    return out;
}

bool IndustrialKnobPrivate::letterSpaced(const QFont &font)
{
    const double spacing = font.letterSpacing();
    return font.letterSpacingType() == QFont::AbsoluteSpacing ? spacing != 0.0 : spacing != 0.0 && spacing != 100.0;
}

double IndustrialKnobPrivate::trailingLetterSpacing(const QString &text, const QFont &font)
{
    if (!letterSpaced(font) || text.isEmpty()) return 0.0;
    QFont plain = font;
    plain.setLetterSpacing(QFont::PercentageSpacing, 100.0);
    // The last character, with its surrogate pair
    const QString last = text.right(text.size() > 1 && text.back().isLowSurrogate() ? 2 : 1);
    return QFontMetricsF(font).horizontalAdvance(last) - QFontMetricsF(plain).horizontalAdvance(last);
}

double IndustrialKnobPrivate::labelBoxWidth(const QRectF &boundingRect, const QString &text, const QFont &font)
{
    const double trailing = trailingLetterSpacing(text, font);
    if (trailing == 0.0) return boundingRect.width();
    // The width only: without any font installed boundingRect() starts at x = 100000
    return std::min(boundingRect.width(), QFontMetricsF(font).horizontalAdvance(text) - trailing);
}

double IndustrialKnobPrivate::labelShift(const QString &text, const QFont &font, double dpr)
{
    return std::round(trailingLetterSpacing(text, font) * 0.5 * dpr) / dpr;
}

IndustrialKnobPrivate::LabelInk IndustrialKnobPrivate::measureLabelInk(const QString &text, const QFont &font, double w,
                                                                       double h, double dpr)
{
    LabelInk out;
    out.shift = labelShift(text, font, dpr);
    out.ink = internal::measureCenteredTextInk(text, font, w, h, dpr);
    out.ink.left += out.shift;
    out.ink.right += out.shift;
    return out;
}

std::vector<internal::LayoutRect> IndustrialKnobPrivate::drawnInk(const ScaleLayout &layout)
{
    std::vector<internal::LayoutRect> drawn;
    for (int i : layout.labels.drawn) {
        drawn.push_back(layout.ink[static_cast<size_t>(i)]);
    }
    return drawn;
}

internal::KnobScaleGeometry IndustrialKnobPrivate::fittedGeometry(const QSize &size, const QFont &widgetFont, double dpr,
                                                                  const QRectF *pod, double fontScale,
                                                                  MinimumMetrics *metrics) const
{
    const internal::LayoutRect keepOut = pod ? podKeepOut(*pod) : internal::LayoutRect();
    if (metrics) {
        const internal::KnobScaleGeometry geometry =
            internal::knobScaleGeometryWhere(size.width(), size.height(), [&](const internal::KnobScaleGeometry &g) {
                return minimumLabelsInside(g, size.width(), size.height(), pod ? &keepOut : nullptr, widgetFont, dpr,
                                           *metrics);
            }, fontScale);
        metrics->fitted.push_back({size.width(), size.height(), geometry.radius});
        return geometry;
    }
    return internal::knobScaleGeometry(
        size.width(), size.height(),
        [&](const internal::KnobScaleGeometry &g) { return drawnInk(labelsAt(g, widgetFont, dpr, metrics)); },
        pod ? &keepOut : nullptr, fontScale);
}

QFont IndustrialKnobPrivate::readoutFont(const QFont &widgetFont, int pixelSize)
{
    QFont font = widgetFont;
    font.setPixelSize(pixelSize);
    font.setBold(true);
    // Greyscale antialiasing, as before the pod was opaque (#159): no coloured glyph edges
    font.setStyleStrategy(QFont::StyleStrategy(font.styleStrategy() | QFont::NoSubpixelAntialias));
    return font;
}

std::vector<QString> IndustrialKnobPrivate::readoutCandidates() const
{
    if (m_mode == IndustrialKnob::KnobMode::Discrete) {
        return {QStringLiteral("POS %1").arg(m_discreteSteps)};
    }
    std::vector<QString> texts;
    for (const double end : {m_minimum, m_maximum}) {
        texts.push_back(QStringLiteral("%1 %2").arg(internal::formatFixed(end, m_precision), m_unit).trimmed());
    }
    return texts;
}

QSizeF IndustrialKnobPrivate::widestReadoutInk(const QFont &widgetFont, int pixelSize) const
{
    const QFontMetricsF fm(readoutFont(widgetFont, pixelSize));
    QSizeF size;
    for (const QString &text : readoutCandidates()) {
        size = size.expandedTo(fm.tightBoundingRect(text).size());
    }
    return size;
}

double IndustrialKnobPrivate::podCap(const QSizeF &ink7pt)
{
    return std::max(110.0, ink7pt.width() + 2.0 * internal::kRasterMargin + kPodPen);
}

bool IndustrialKnobPrivate::readoutFitsPod(const QSizeF &ink, double podWidth, double podHeight)
{
    return ink.width() + 2.0 * internal::kRasterMargin <= podWidth - kPodPen
           && ink.height() + 2.0 * internal::kRasterMargin <= podHeight - kPodPen;
}

int IndustrialKnobPrivate::largestReadoutPixelSize(double fontScale, int dpi)
{
    return std::max(internal::scalePixelSize(kReadoutPixelSize, fontScale), internal::minimumReadoutPixelSize(dpi));
}

double IndustrialKnobPrivate::podHeightFor(const QFont &widgetFont, int pixelSize, int dpi)
{
    const int base = std::max(kReadoutPixelSize, internal::minimumReadoutPixelSize(dpi));
    if (pixelSize <= base) return kPodHeight;
    const double ratio = QFontMetricsF(readoutFont(widgetFont, pixelSize)).height()
                         / QFontMetricsF(readoutFont(widgetFont, base)).height();
    return std::max(kPodHeight, std::ceil(kPodHeight * ratio));
}

bool IndustrialKnobPrivate::labelsClearOfPod(const QSize &size, const QFont &widgetFont, double dpr, const QRectF &pod,
                                             double fontScale, MinimumMetrics *metrics) const
{
    const internal::LayoutRect keepOut = podKeepOut(pod);
    const int width = size.width();
    const int height = size.height();
    if (metrics) {
        const auto inside = [&](const internal::KnobScaleGeometry &g) {
            return minimumLabelsInside(g, width, height, &keepOut, widgetFont, dpr, *metrics);
        };
        return inside(internal::knobScaleGeometryWhere(width, height, inside, fontScale));
    }
    const auto drawn = [&](const internal::KnobScaleGeometry &g) { return drawnInk(labelsAt(g, widgetFont, dpr)); };
    return internal::knobLabelsInside(drawn(internal::knobScaleGeometry(width, height, drawn, &keepOut, fontScale)), width,
                                      height, &keepOut);
}

QRectF IndustrialKnobPrivate::podAtSize(const QSize &size, const QFont &widgetFont, double dpr,
                                        const MinimumReadout &readout, MinimumMetrics *metrics) const
{
    const double podWidth = podRect(size.width(), size.height(), readout.podCap, kPodHeight).width();
    for (const MinimumReadout::Size &candidate : readout.sizes) {
        if (!readoutFitsPod(candidate.ink, podWidth, candidate.podHeight)) continue;
        const QRectF pod = podRect(size.width(), size.height(), readout.podCap, candidate.podHeight);
        if (candidate.podHeight <= kPodHeight
            || labelsClearOfPod(size, widgetFont, dpr, pod, readout.fontScale, metrics)) {
            return pod;
        }
    }
    return podRect(size.width(), size.height(), readout.podCap, readout.podHeight7pt);
}

internal::LayoutRect IndustrialKnobPrivate::podKeepOut(const QRectF &pod)
{
    const double out = kPodPen * 0.5 + internal::kRasterMargin;
    return {pod.x() - out, pod.y() - out, pod.width() + 2.0 * out, pod.height() + 2.0 * out};
}

void IndustrialKnobPrivate::podAndReadoutAt(ScaleLayout &layout, const QSize &size, const QFont &widgetFont, double dpr,
                                            int dpi, double fontScale) const
{
    // #226: the largest pixel size from 11 px (#64: times the font scale) down to 7 pt at which the widest readout fits
    // the pod; 7 pt below the minimum. #64: the pod as high as that readout needs, higher than kPodHeight only where the
    // labels keep out of it (option (a))
    const int smallest = internal::minimumReadoutPixelSize(dpi);
    const int largest = largestReadoutPixelSize(fontScale, dpi);
    const double cap = podCap(widestReadoutInk(widgetFont, smallest));
    const double podWidth = podRect(size.width(), size.height(), cap, kPodHeight).width();
    layout.readoutPixelSize = smallest;
    for (int pixelSize = largest; pixelSize > smallest; --pixelSize) {
        const double podHeight = podHeightFor(widgetFont, pixelSize, dpi);
        if (!readoutFitsPod(widestReadoutInk(widgetFont, pixelSize), podWidth, podHeight)) continue;
        if (podHeight <= kPodHeight || !m_valueDisplayVisible
            || labelsClearOfPod(size, widgetFont, dpr, podRect(size.width(), size.height(), cap, podHeight), fontScale,
                                nullptr)) {
            layout.readoutPixelSize = pixelSize;
            break;
        }
    }
    layout.pod = podRect(size.width(), size.height(), cap, podHeightFor(widgetFont, layout.readoutPixelSize, dpi));
}

double IndustrialKnobPrivate::readoutInkCentre(const QString &text, const QFont &font, double dpr) const
{
    if (m_readoutInkFont != font || m_readoutInkDpr != dpr || m_readoutInkCentres.size() > kMaximumLabelInks) {
        m_readoutInkCentres.clear();
        m_readoutInkFont = font;
        m_readoutInkDpr = dpr;
    }
    const auto cached = m_readoutInkCentres.find(text);
    if (cached != m_readoutInkCentres.end()) return cached->second;
    ++m_readoutInkMeasures;
    const QFontMetricsF fm(font);
    // The origin at (margin, margin + ascent), margin on a whole device pixel, in an image large enough for any
    // glyph overhang
    const int margin = static_cast<int>(std::ceil(fm.height() * dpr));
    const QSize imageSize(static_cast<int>(std::ceil(fm.horizontalAdvance(text) * dpr)) + 2 * margin,
                          static_cast<int>(std::ceil(fm.height() * dpr)) + 2 * margin);
    QImage image(imageSize, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(dpr);
    image.fill(Qt::transparent);
    {
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.setFont(font);
        p.setPen(Qt::black);
        p.drawText(QPointF(margin / dpr, margin / dpr + fm.ascent()), text);
    }
    int left = image.width();
    int right = -1;
    for (int y = 0; y < image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(line[x]) != 0) {
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }
    }
    // Nothing drawn: the centre of the advance
    const double centre = right < left ? fm.horizontalAdvance(text) * 0.5 : ((left + right + 1) * 0.5 - margin) / dpr;
    return m_readoutInkCentres.emplace(text, centre).first->second;
}

const IndustrialKnobPrivate::ScaleLayout &IndustrialKnobPrivate::scaleFor(const QSize &size, const QFont &widgetFont,
                                                                          double dpr, int dpi, double fontScale)
{
    if (!m_scaleValid || m_scaleSize != size || m_scaleDpr != dpr || m_scaleDpi != dpi
        || m_scaleFontScale != fontScale) {
        ScaleLayout pod;
        podAndReadoutAt(pod, size, widgetFont, dpr, dpi, fontScale);
        m_scale = labelsAt(fittedGeometry(size, widgetFont, dpr, m_valueDisplayVisible ? &pod.pod : nullptr, fontScale),
                           widgetFont, dpr);
        m_scale.pod = pod.pod;
        m_scale.readoutPixelSize = pod.readoutPixelSize;
        m_scaleSize = size;
        m_scaleDpr = dpr;
        m_scaleDpi = dpi;
        m_scaleFontScale = fontScale;
        m_scaleValid = true;
    }
    return m_scale;
}

bool IndustrialKnobPrivate::readoutFitsAtWidth(int width, const MinimumReadout &readout) const
{
    return !m_valueDisplayVisible
           || readoutFitsPod(readout.ink7pt, podRect(width, minimumHeightOf(width), readout.podCap, kPodHeight).width(),
                             readout.podHeight7pt);
}

bool IndustrialKnobPrivate::widthKeepsScaleEnds(int width, bool lastLabelRequired, const QFont &widgetFont, double dpr,
                                                const MinimumReadout &readout, MinimumMetrics *metrics) const
{
    if (!readoutFitsAtWidth(width, readout)) return false;
    // #226: at the height of the minimum, and at the height from which the dial no longer grows (its side is the
    // width). In between, a taller widget gives a larger dial or the same one: if the labels do not fit at any radius
    // down to half of the full one, they reach the sides first at the tallest height, the top first at the lowest
    const int lowest = minimumHeightOf(width);
    const int tallest = std::max(lowest, static_cast<int>(std::ceil(width / internal::kKnobSideOfHeight)));
    for (const int height : {lowest, tallest}) {
        // #64: the pod of this size, as high as its readout needs where the labels keep out of it
        const QRectF pod = podAtSize(QSize(width, height), widgetFont, dpr, readout, metrics);
        const QRectF *keepOut = m_valueDisplayVisible ? &pod : nullptr;
        const internal::KnobScaleGeometry geometry =
            fittedGeometry(QSize(width, height), widgetFont, dpr, keepOut, readout.fontScale, metrics);
        // #226, #243: the pointer stays visible beyond the disc of the state mark
        if (!pointerVisibleBeyondStateMark(geometry)) return false;
        const internal::LayoutRect podOut = podKeepOut(pod);
        std::vector<int> drawn;
        bool inside = false;
        if (metrics) {
            minimumLabelsAt(geometry, widgetFont, dpr, *metrics);
            drawn = metrics->labels.drawn;
            inside = true;
            for (int i : drawn) {
                inside = inside && internal::knobLabelInside(metrics->ink[static_cast<size_t>(i)], width, height,
                                                              keepOut ? &podOut : nullptr);
            }
        } else {
            const ScaleLayout layout = labelsAt(geometry, widgetFont, dpr);
            drawn = layout.labels.drawn;
            inside = internal::knobLabelsInside(drawnInk(layout), width, height, keepOut ? &podOut : nullptr);
        }
        auto shown = [&](int label) { return std::find(drawn.begin(), drawn.end(), label) != drawn.end(); };
        if (!(shown(0) && (!lastLabelRequired || shown(tickCount())) && inside)) {
            return false;
        }
    }
    return true;
}

int IndustrialKnobPrivate::computeMinimumWidth(const QFont &widgetFont, double dpr, int dpi, double fontScale) const
{
    const int ceiling = kPreferredWidth;
    MinimumReadout readout;
    const int smallest = internal::minimumReadoutPixelSize(dpi);
    readout.ink7pt = widestReadoutInk(widgetFont, smallest);
    readout.podCap = podCap(readout.ink7pt);
    readout.podHeight7pt = podHeightFor(widgetFont, smallest, dpi);
    readout.fontScale = fontScale;
    // #64: each readout size above 7 pt measured once for the whole search
    for (int pixelSize = largestReadoutPixelSize(fontScale, dpi); pixelSize > smallest; --pixelSize) {
        readout.sizes.push_back({pixelSize, widestReadoutInk(widgetFont, pixelSize), podHeightFor(widgetFont, pixelSize, dpi)});
    }
    // #184: each label formatted once and measured once in the whole search (widths and radii tried), not at every
    // step. The texts and the table are dropped at the end of the computation, so they never hold an earlier font
    // or configuration
    const quint64 formatsBefore = m_labelFormats;
    MinimumMetrics minimum = minimumMetrics(widgetFont);
    MinimumMetrics *metrics = m_minimumWithoutTable ? nullptr : &minimum;
    auto search = [&]() {
        // Ends that lie on each other at the preferred size never both fit (#60, part b): the first one is drawn
        const QSize preferredSize(ceiling, minimumHeightOf(ceiling));
        const QRectF preferredPod = podAtSize(preferredSize, widgetFont, dpr, readout, metrics);
        const internal::KnobScaleGeometry preferredGeometry = fittedGeometry(
            preferredSize, widgetFont, dpr, m_valueDisplayVisible ? &preferredPod : nullptr, fontScale, metrics);
        std::vector<int> drawn;
        if (metrics) {
            minimumLabelsAt(preferredGeometry, widgetFont, dpr, *metrics);
            drawn = metrics->labels.drawn;
        } else {
            drawn = labelsAt(preferredGeometry, widgetFont, dpr).labels.drawn;
        }
        const bool lastLabelRequired = std::find(drawn.begin(), drawn.end(), tickCount()) != drawn.end();
        // The smallest width from \a start up at which the labels keep the ends, or the search limit with a warning
        const auto labelsUpwardsFrom = [&](int start) {
            int width = start;
            while (width < kSearchLimit && !widthKeepsScaleEnds(width, lastLabelRequired, widgetFont, dpr, readout, metrics)) {
                ++width;
            }
            if (width == kSearchLimit && !widthKeepsScaleEnds(width, lastLabelRequired, widgetFont, dpr, readout, metrics)) {
                qWarning("IndustrialKnob: the scale labels do not fit below %d px; minimumSizeHint() is %d px wide",
                         kSearchLimit, kSearchLimit);
            }
            return width;
        };

        // #226: a readout too wide for the pod at the ceiling: the smallest width above it at which the readout fits
        // (the pod only grows with the width), then the labels, up to the search limit
        if (!readoutFitsAtWidth(ceiling, readout)) {
            if (!readoutFitsAtWidth(kSearchLimit, readout)) {
                qWarning("IndustrialKnob: the readout does not fit the pod below %d px; minimumSizeHint() is %d px wide",
                         kSearchLimit, kSearchLimit);
                return kSearchLimit;
            }
            int low = ceiling;      // does not fit
            int high = kSearchLimit; // fits
            while (high - low > 1) {
                const int mid = low + (high - low) / 2;
                (readoutFitsAtWidth(mid, readout) ? high : low) = mid;
            }
            return labelsUpwardsFrom(high);
        }
        // #226: labels that do not keep the ends at the ceiling take the minimum up, as a wide readout does: to the
        // smallest width above it at which they keep them, up to the search limit
        if (!widthKeepsScaleEnds(ceiling, lastLabelRequired, widgetFont, dpr, readout, metrics)) {
            return labelsUpwardsFrom(ceiling + 1);
        }
        // From the top, since a larger size is not always better: the labels grow in steps. The whole
        // range from the result up to the ceiling keeps them
        int width = ceiling;
        while (width > kMinimumWidth
               && widthKeepsScaleEnds(width - 1, lastLabelRequired, widgetFont, dpr, readout, metrics)) {
            --width;
        }
        return width;
    };
    const int width = search();
    m_lastMinimumReadoutDecided =
        width > kMinimumWidth && width < kSearchLimit && !readoutFitsAtWidth(width - 1, readout);
    m_lastMinimumMeasures = minimum.table.measures();
    m_lastMinimumFitted = std::move(minimum.fitted);
    m_lastMinimumLabelFormats = m_labelFormats - formatsBefore;
    return width;
}

double IndustrialKnobPrivate::scaleAngleAt(const QPointF &pos, const QSize &size, const QFont &widgetFont, double dpr,
                                           int dpi, double fontScale)
{
    const internal::KnobScaleGeometry &scale = scaleFor(size, widgetFont, dpr, dpi, fontScale).geometry;
    double dx = pos.x() - scale.centerX;
    double dy = pos.y() - scale.centerY;

    // Standard polar coordinates where 0° is 12 o'clock, clockwise positive
    double rad = std::atan2(dx, -dy);
    double deg = rad * 180.0 / M_PI;

    double relativeAngle = std::fmod(deg - m_startAngle, 360.0);
    if (relativeAngle < 0.0) relativeAngle += 360.0;
    return relativeAngle;
}

IndustrialKnob::IndustrialKnob(QWidget *parent)
    : QWidget(parent)
    , d_ptr(std::make_unique<IndustrialKnobPrivate>())
{
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    internal::IndustrialKnobAccessible::installFactory(); // #183
}

IndustrialKnob::~IndustrialKnob() = default;

double IndustrialKnob::minimum() const { Q_D(const IndustrialKnob); return d->m_minimum; }
double IndustrialKnob::maximum() const { Q_D(const IndustrialKnob); return d->m_maximum; }
double IndustrialKnob::value() const { Q_D(const IndustrialKnob); return d->m_value; }
double IndustrialKnob::step() const { Q_D(const IndustrialKnob); return d->m_step; }
int IndustrialKnob::precision() const { Q_D(const IndustrialKnob); return d->m_precision; }
QString IndustrialKnob::unit() const { Q_D(const IndustrialKnob); return d->m_unit; }
double IndustrialKnob::startAngle() const { Q_D(const IndustrialKnob); return d->m_startAngle; }
double IndustrialKnob::spanAngle() const { Q_D(const IndustrialKnob); return d->m_spanAngle; }
int IndustrialKnob::majorTicks() const { Q_D(const IndustrialKnob); return d->m_majorTicks; }
int IndustrialKnob::minorTicks() const { Q_D(const IndustrialKnob); return d->m_minorTicks; }
IndustrialKnob::KnobMode IndustrialKnob::mode() const { Q_D(const IndustrialKnob); return d->m_mode; }
int IndustrialKnob::discreteSteps() const { Q_D(const IndustrialKnob); return d->m_discreteSteps; }
bool IndustrialKnob::isTrackVisible() const { Q_D(const IndustrialKnob); return d->m_trackVisible; }
bool IndustrialKnob::isValueDisplayVisible() const { Q_D(const IndustrialKnob); return d->m_valueDisplayVisible; }
QColor IndustrialKnob::knobColor() const { Q_D(const IndustrialKnob); return d->m_knobColor; }
QColor IndustrialKnob::pointerColor() const { Q_D(const IndustrialKnob); return d->m_pointerColor; }
QColor IndustrialKnob::scaleColor() const { Q_D(const IndustrialKnob); return d->m_scaleColor; }
QColor IndustrialKnob::trackColor() const { Q_D(const IndustrialKnob); return d->m_trackColor; }
QColor IndustrialKnob::textColor() const { Q_D(const IndustrialKnob); return d->m_textColor; }


QSize IndustrialKnob::sizeHint() const
{
    // #226: never below minimumSizeHint(), which a wide readout can take past 160 x 180
    return minimumSizeHint().expandedTo(QSize(IndustrialKnobPrivate::kPreferredWidth,
                                              IndustrialKnobPrivate::minimumHeightOf(IndustrialKnobPrivate::kPreferredWidth)));
}

QSize IndustrialKnob::minimumSizeHint() const
{
    const double dpr = devicePixelRatioF();
    const int dpi = logicalDpiY();
    const double scale = fontScaleOf(*this);
    if (d_ptr->m_minimumWidth == 0 || d_ptr->m_minimumWidthDpr != dpr || d_ptr->m_minimumWidthDpi != dpi
        || d_ptr->m_minimumWidthFontScale != scale) {
        d_ptr->m_minimumWidth = d_ptr->computeMinimumWidth(font(), dpr, dpi, scale);
        d_ptr->m_minimumWidthDpr = dpr;
        d_ptr->m_minimumWidthDpi = dpi;
        d_ptr->m_minimumWidthFontScale = scale;
    }
    return QSize(d_ptr->m_minimumWidth, IndustrialKnobPrivate::minimumHeightOf(d_ptr->m_minimumWidth));
}

void IndustrialKnob::setValue(double val)
{
    // #182: a control rejects non-finite input, with a warning, and keeps its value
    if (!std::isfinite(val)) {
        qWarning("IndustrialKnob::setValue: non-finite value %s ignored", qPrintable(QString::number(val)));
        return;
    }

    if (d_ptr->operatorActive()) {
        d_ptr->m_held = val; // #241: held, not applied, so the knob does not move under the operator
        d_ptr->m_heldSet = true;
        return;
    }
    d_ptr->applyValue(this, val);
}

void IndustrialKnobPrivate::applyValue(IndustrialKnob *knob, double val)
{
    double clamped = std::clamp(val, m_minimum, m_maximum);
    if (m_mode == IndustrialKnob::KnobMode::Discrete && m_discreteSteps > 1) {
        double stepSize = (m_maximum - m_minimum) / (m_discreteSteps - 1);
        int nearestIndex = static_cast<int>(std::round((clamped - m_minimum) / stepSize));
        clamped = m_minimum + nearestIndex * stepSize;
    }

    if (qFuzzyCompare(clamped, m_value)) {
        return;
    }

    m_value = clamped;
    Q_EMIT knob->valueChanged(m_value);
    notifyValue(knob); // #183
    knob->update();
}

void IndustrialKnob::setMinimum(double min)
{
    setRange(min, d_ptr->m_maximum);
}

void IndustrialKnob::setMaximum(double max)
{
    setRange(d_ptr->m_minimum, max);
}

void IndustrialKnob::setRange(double min, double max)
{
    if (!std::isfinite(min) || !std::isfinite(max) || min >= max) return;
    if (qFuzzyCompare(min, d_ptr->m_minimum) && qFuzzyCompare(max, d_ptr->m_maximum)) return;

    const double lowBefore = d_ptr->limitLow();
    const double highBefore = d_ptr->limitHigh();
    const double valueBefore = d_ptr->m_value;
    d_ptr->m_minimum = min;
    d_ptr->m_maximum = max;
    d_ptr->m_value = std::clamp(d_ptr->m_value, d_ptr->m_minimum, d_ptr->m_maximum);
    if (d_ptr->m_isDragging) {
        // #241: a drag running goes on from the value, clamped, on the new scale: the angle of the drag is that of the
        // value now, and the next move adds the pointer's turn from its last position
        d_ptr->m_dragAngle = d_ptr->angleOf(d_ptr->m_value) - d_ptr->m_startAngle;
    }

    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT rangeChanged(d_ptr->m_minimum, d_ptr->m_maximum);
    // #182: the limits are read within the range, so a new range can move them
    if (d_ptr->limitLow() != lowBefore || d_ptr->limitHigh() != highBefore) {
        Q_EMIT valueLimitsChanged(d_ptr->limitLow(), d_ptr->limitHigh());
    }
    if (d_ptr->m_value != valueBefore) {
        Q_EMIT valueChanged(d_ptr->m_value); // #204: only when the range clamps the value
    }
    d_ptr->notifyValue(this); // #183: the value, or the range around it, changed
    update();
}

double IndustrialKnob::pageStep() const
{
    Q_D(const IndustrialKnob);
    return d->m_pageStepSet ? d->m_pageStep : d->m_step * 5.0;
}

void IndustrialKnob::setPageStep(double step)
{
    if (!std::isfinite(step) || step <= 0.0) return;
    if (d_ptr->m_pageStepSet && qFuzzyCompare(d_ptr->m_pageStep, step)) return;
    d_ptr->m_pageStep = step;
    d_ptr->m_pageStepSet = true;
    Q_EMIT appearanceChanged();
}

void IndustrialKnob::resetPageStep()
{
    if (!d_ptr->m_pageStepSet) return;
    d_ptr->m_pageStepSet = false;
    Q_EMIT appearanceChanged();
}

void IndustrialKnob::setStep(double step)
{
    if (!std::isfinite(step) || step <= 0.0 || qFuzzyCompare(d_ptr->m_step, step)) return;
    d_ptr->m_step = step;
    Q_EMIT appearanceChanged();
}

void IndustrialKnob::setPrecision(int precision)
{
    precision = std::max(0, precision); // #204: clamped first, so a call that leaves it as it is changes nothing
    if (d_ptr->m_precision == precision) return;
    d_ptr->m_precision = precision;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setUnit(const QString &unit)
{
    if (d_ptr->m_unit == unit) return;
    d_ptr->m_unit = unit;
    invalidateCache();
    d_ptr->minimumSizeChanged(this); // #226: the readout is part of the minimum
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setStartAngle(double angle)
{
    if (!std::isfinite(angle) || qFuzzyCompare(d_ptr->m_startAngle, angle)) return;
    d_ptr->m_startAngle = angle;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setSpanAngle(double span)
{
    if (!std::isfinite(span) || span <= 0.0 || qFuzzyCompare(d_ptr->m_spanAngle, span)) return;
    d_ptr->m_spanAngle = span;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setMajorTicks(int count)
{
    if (d_ptr->m_majorTicks == count || count < 1) return;
    d_ptr->m_majorTicks = count;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setMinorTicks(int count)
{
    if (d_ptr->m_minorTicks == count || count < 0) return;
    d_ptr->m_minorTicks = count;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setMode(KnobMode mode)
{
    if (d_ptr->m_mode == mode) return;
    d_ptr->m_mode = mode;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    d_ptr->applyValue(this, d_ptr->m_value); // Re-clamp if discrete; a configuration change, applied at once (#241)
    Q_EMIT modeChanged(d_ptr->m_mode);
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setDiscreteSteps(int steps)
{
    int s = std::max(2, steps);
    if (d_ptr->m_discreteSteps == s) return;
    d_ptr->m_discreteSteps = s;
    invalidateCache();
    d_ptr->minimumSizeChanged(this);
    if (d_ptr->m_mode == KnobMode::Discrete) {
        d_ptr->applyValue(this, d_ptr->m_value);
    }
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setTrackVisible(bool visible)
{
    if (d_ptr->m_trackVisible == visible) return;
    d_ptr->m_trackVisible = visible;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setValueDisplayVisible(bool visible)
{
    if (d_ptr->m_valueDisplayVisible == visible) return;
    d_ptr->m_valueDisplayVisible = visible;
    invalidateCache();
    d_ptr->minimumSizeChanged(this); // #226: the readout and the pod are part of the minimum
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setKnobColor(const QColor &color)
{
    if (d_ptr->m_knobColor == color) return;
    d_ptr->m_knobColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setPointerColor(const QColor &color)
{
    if (d_ptr->m_pointerColor == color) return;
    d_ptr->m_pointerColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setScaleColor(const QColor &color)
{
    if (d_ptr->m_scaleColor == color) return;
    d_ptr->m_scaleColor = color;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setTrackColor(const QColor &color)
{
    if (d_ptr->m_trackColor == color) return;
    d_ptr->m_trackColor = color;
    Q_EMIT appearanceChanged();
    update();
}

void IndustrialKnob::setTextColor(const QColor &color)
{
    if (d_ptr->m_textColor == color) return;
    d_ptr->m_textColor = color;
    invalidateCache();
    Q_EMIT appearanceChanged();
    update();
}

bool IndustrialKnob::isReadOnly() const { Q_D(const IndustrialKnob); return d->m_readOnly; }
bool IndustrialKnob::isWheelEnabled() const { Q_D(const IndustrialKnob); return d->m_wheelEnabled; }

bool IndustrialKnob::isOperatorActive() const { return d_ptr->operatorActive(); }

double IndustrialKnob::valueLimitLow() const { Q_D(const IndustrialKnob); return d->limitLow(); }
double IndustrialKnob::valueLimitHigh() const { Q_D(const IndustrialKnob); return d->limitHigh(); }

void IndustrialKnob::setReadOnly(bool readOnly)
{
    if (d_ptr->m_readOnly == readOnly) return;
    if (readOnly) {
        d_ptr->cancelAction(this); // #243: a drag or a held key running now ends without a commit
    }
    d_ptr->m_readOnly = readOnly;
    d_ptr->m_wheelRemainder = 0;
    Q_EMIT readOnlyChanged(readOnly);
    d_ptr->notifyReadOnly(this); // #183
    update();
}

void IndustrialKnob::setWheelEnabled(bool enabled)
{
    if (d_ptr->m_wheelEnabled == enabled) return;
    d_ptr->m_wheelEnabled = enabled;
    d_ptr->m_wheelRemainder = 0;
    Q_EMIT appearanceChanged();
}

namespace {

// #246: after a change of the limits that moves them as read
void notifyLimits(IndustrialKnob *q, IndustrialKnobPrivate *d, bool changed)
{
    if (!changed) return;
    d->m_cacheDirty = true; // The hatching and the stop marks are in the static scale
    d->m_scaleValid = false;
    Q_EMIT q->valueLimitsChanged(d->limitLow(), d->limitHigh());
    q->update();
}

} // namespace

void IndustrialKnob::setValueLimits(double low, double high)
{
    if (!std::isfinite(low) || !std::isfinite(high) || low >= high) return;
    notifyLimits(this, d_ptr.get(), d_ptr->changeLimits([&](internal::LimitBounds &l) { l.setBoth(low, high); }));
}

void IndustrialKnob::clearValueLimits()
{
    notifyLimits(this, d_ptr.get(), d_ptr->changeLimits([](internal::LimitBounds &l) { l.clear(); }));
}

void IndustrialKnob::setValueLimitLow(double low)
{
    if (!std::isfinite(low)) return;
    const double minimum = d_ptr->m_minimum;
    const double maximum = d_ptr->m_maximum;
    notifyLimits(this, d_ptr.get(), d_ptr->changeLimits([&](internal::LimitBounds &l) { l.setLow(low, minimum, maximum); }));
}

void IndustrialKnob::setValueLimitHigh(double high)
{
    if (!std::isfinite(high)) return;
    const double minimum = d_ptr->m_minimum;
    const double maximum = d_ptr->m_maximum;
    notifyLimits(this, d_ptr.get(), d_ptr->changeLimits([&](internal::LimitBounds &l) { l.setHigh(high, minimum, maximum); }));
}

void IndustrialKnob::resetValueLimitLow()
{
    notifyLimits(this, d_ptr.get(), d_ptr->changeLimits([](internal::LimitBounds &l) { l.lowSet = false; }));
}

void IndustrialKnob::resetValueLimitHigh()
{
    notifyLimits(this, d_ptr.get(), d_ptr->changeLimits([](internal::LimitBounds &l) { l.highSet = false; }));
}

void IndustrialKnob::invalidateCache()
{
    d_ptr->m_cacheDirty = true;
    d_ptr->m_scaleValid = false;
}

void IndustrialKnob::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    invalidateCache();
}

void IndustrialKnob::changeEvent(QEvent *event)
{
    // #243: disabled (the knob or a parent), a decision of the application: an action running ends without a commit
    if (event->type() == QEvent::EnabledChange) {
        if (!isEnabled()) {
            d_ptr->cancelAction(this); // A drag without focus; with focus, the focus out has ended it already
        }
        update(); // The ⊘
    }
    // #51: the cached text uses the widget font, so a font change invalidates it too
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange) {
        invalidateCache();
        update();
    }
    if (event->type() == QEvent::FontChange) {
        d_ptr->m_labelInk.clear();
        d_ptr->m_labelBoxWidths.clear();
        d_ptr->minimumSizeChanged(this);
    }
    QWidget::changeEvent(event);
}

double IndustrialKnob::valueToAngle(double val) const
{
    return d_ptr->angleOf(val);
}

double IndustrialKnob::angleToValue(double angle) const
{
    if (d_ptr->m_spanAngle <= 0.0) return d_ptr->m_minimum;
    double normAngle = angle - d_ptr->m_startAngle;
    while (normAngle < 0.0) normAngle += 360.0;
    while (normAngle > 360.0) normAngle -= 360.0;

    double factor = normAngle / d_ptr->m_spanAngle;
    factor = std::clamp(factor, 0.0, 1.0);
    return d_ptr->m_minimum + factor * (d_ptr->m_maximum - d_ptr->m_minimum);
}

void IndustrialKnob::updateValueFromPoint(const QPointF &pos)
{
    // #182: relative drag, the value moves by the angle the pointer moves. #175: the shorter way round from the last
    // point, so a jump over the gap between the ends is seen as one. Past an end the value stays there until the
    // pointer comes back on that end, the way it came or after a full turn
    const double span = d_ptr->m_spanAngle;
    const double angle = d_ptr->scaleAngleAt(pos, size(), font(), devicePixelRatioF(), logicalDpiY(), fontScaleOf(*this));
    double dragAngle = d_ptr->m_dragAngle + std::remainder(angle - d_ptr->m_lastPointerAngle, 360.0);
    d_ptr->m_lastPointerAngle = angle;
    if (dragAngle >= span + 360.0) {
        dragAngle -= 360.0;
    } else if (dragAngle <= -360.0) {
        dragAngle += 360.0;
    }
    d_ptr->m_dragAngle = dragAngle;
    // #182: within the value limits; past one, the value stays there until the pointer comes back, as at an end
    d_ptr->applyValue(this, d_ptr->dragTarget(d_ptr->valueAtScaleAngle(dragAngle))); // #244: on the step
}

void IndustrialKnob::mousePressEvent(QMouseEvent *event)
{
    if (d_ptr->m_readOnly) {
        event->ignore(); // #182: read-only, the press goes to the parent
        return;
    }
    if (event->button() == Qt::LeftButton) {
        // #182: a press never changes the value. It starts a relative drag only on the dial as it is drawn, within
        // the radius of its scale geometry; #175: and not in the gap between the ends of the scale
        const internal::KnobScaleGeometry &dial =
            d_ptr->scaleFor(size(), font(), devicePixelRatioF(), logicalDpiY(), fontScaleOf(*this)).geometry;
        const QPointF pos = event->position();
        const bool onDial = std::hypot(pos.x() - dial.centerX, pos.y() - dial.centerY) <= dial.radius;
        const double angle = d_ptr->scaleAngleAt(pos, size(), font(), devicePixelRatioF(), logicalDpiY(), fontScaleOf(*this));
        if (onDial && angle <= d_ptr->m_spanAngle) {
            d_ptr->endAction(this); // A key held while the drag starts ends here
            d_ptr->m_isDragging = true;
            d_ptr->m_lastMousePos = pos;
            d_ptr->m_dragAngle = d_ptr->angleOf(d_ptr->m_value) - d_ptr->m_startAngle;
            d_ptr->m_lastPointerAngle = angle;
            d_ptr->startAction(this);
        }
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void IndustrialKnob::mouseMoveEvent(QMouseEvent *event)
{
    if (d_ptr->m_readOnly) {
        event->ignore();
        return;
    }
    if (d_ptr->m_isDragging && (event->buttons() & Qt::LeftButton)) {
        updateValueFromPoint(event->position());
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void IndustrialKnob::mouseReleaseEvent(QMouseEvent *event)
{
    if (d_ptr->m_readOnly) {
        event->ignore();
        return;
    }
    if (event->button() == Qt::LeftButton) {
        d_ptr->endAction(this);
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void IndustrialKnob::wheelEvent(QWheelEvent *event)
{
    // #182: off by default, and only while the knob has focus; otherwise ignored, so that the parent (a scroll area)
    // gets it. Each notch (120 units, summed over the smaller events of a high-resolution wheel or a touchpad) is one
    // step, committed at once
    if (!d_ptr->m_wheelEnabled || d_ptr->m_readOnly || !hasFocus()) {
        event->ignore();
        return;
    }
    internal::applyWheelNotches(d_ptr->m_wheelRemainder, event->angleDelta().y(), [this] { d_ptr->endAction(this); },
                                [this](int direction) {
                                    const double before = d_ptr->m_value;
                                    d_ptr->applyValue(this, d_ptr->operatorTarget(d_ptr->m_value + direction * d_ptr->m_step));
                                    if (!qFuzzyCompare(d_ptr->m_value, before)) {
                                        Q_EMIT valueCommitted(d_ptr->m_value);
                                    }
                                });
    event->accept();
}

namespace {

bool isStepKey(int key)
{
    switch (key) {
    case Qt::Key_Left:
    case Qt::Key_Down:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_PageDown:
    case Qt::Key_PageUp:
    case Qt::Key_Home:
    case Qt::Key_End:
        return true;
    default:
        return false;
    }
}

} // namespace

void IndustrialKnob::keyPressEvent(QKeyEvent *event)
{
    const int key = event->key();
    if (!isStepKey(key)) {
        QWidget::keyPressEvent(event);
        return;
    }
    if (d_ptr->m_readOnly) {
        event->ignore(); // #182: read-only, the key goes to the parent
        return;
    }
    // #182: a key action starts at the first press of a key (or at an auto-repeat, when the first press was not
    // seen) and ends at the release of that key that is not an auto-repeat
    if (!d_ptr->m_keyAction) {
        d_ptr->endAction(this); // A drag running when the key is pressed ends here
        d_ptr->m_keyAction = true;
        d_ptr->startAction(this);
    }
    d_ptr->m_actionKey = key;
    // #182: within the value limits; Home and End go to them
    double proposed = d_ptr->m_maximum; // Qt::Key_End
    switch (key) {
    case Qt::Key_Left:
    case Qt::Key_Down:
        proposed = d_ptr->m_value - d_ptr->m_step;
        break;
    case Qt::Key_Right:
    case Qt::Key_Up:
        proposed = d_ptr->m_value + d_ptr->m_step;
        break;
    case Qt::Key_PageDown:
        proposed = d_ptr->m_value - pageStep();
        break;
    case Qt::Key_PageUp:
        proposed = d_ptr->m_value + pageStep();
        break;
    case Qt::Key_Home:
        proposed = d_ptr->m_minimum;
        break;
    default:
        break;
    }
    d_ptr->applyValue(this, d_ptr->operatorTarget(proposed));
    event->accept();
}

void IndustrialKnob::keyReleaseEvent(QKeyEvent *event)
{
    if (!isStepKey(event->key())) {
        QWidget::keyReleaseEvent(event);
        return;
    }
    if (d_ptr->m_readOnly) {
        event->ignore();
        return;
    }
    if (!event->isAutoRepeat() && d_ptr->m_keyAction && event->key() == d_ptr->m_actionKey) {
        d_ptr->endAction(this);
    }
    event->accept();
}

void IndustrialKnob::focusOutEvent(QFocusEvent *event)
{
    // #182: the release will not reach the knob. #243: Qt takes the focus away from a knob being disabled before the
    // EnabledChange, when it is already disabled: that focus out is the disable, which does not commit
    if (isEnabled()) {
        d_ptr->endAction(this);
    } else {
        d_ptr->cancelAction(this);
    }
    d_ptr->m_wheelRemainder = 0;
    QWidget::focusOutEvent(event);
}

void IndustrialKnob::hideEvent(QHideEvent *event)
{
    d_ptr->endAction(this);
    QWidget::hideEvent(event);
}

void IndustrialKnob::renderStaticScale(const QSize &targetSize)
{
    qreal dpr = devicePixelRatioF();
    QSize pixmapSize = (QSizeF(targetSize) * dpr).toSize();
    if (pixmapSize.isEmpty()) return;

    d_ptr->m_cachePixmap = QPixmap(pixmapSize);
    d_ptr->m_cachePixmap.setDevicePixelRatio(dpr);
    d_ptr->m_cachePixmap.fill(Qt::transparent);

    QPainter painter(&d_ptr->m_cachePixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    d_ptr->m_cacheDpi = logicalDpiY();
    d_ptr->m_cacheFontScale = fontScaleOf(*this);
    const IndustrialKnobPrivate::ScaleLayout &layout =
        d_ptr->scaleFor(targetSize, font(), dpr, logicalDpiY(), d_ptr->m_cacheFontScale);
    const internal::KnobScaleGeometry &scale = layout.geometry;
    const QPointF center(scale.centerX, scale.centerY);
    const double radius = scale.radius;

    if (radius <= 10.0) {
        d_ptr->m_cacheDirty = false;
        return;
    }

    // Outer Scale Radius and Track Trough
    const double scaleRadius = scale.scaleRadius;
    const double tickLen = radius * 0.12;
    const double minorTickLen = tickLen * 0.55;

    const int totalTicks = d_ptr->tickCount();
    int totalMinor = (d_ptr->m_mode == KnobMode::Discrete) ? 0 : d_ptr->m_minorTicks;
    int totalDivisions = totalTicks * (totalMinor + 1);
    double valRange = d_ptr->m_maximum - d_ptr->m_minimum;

    // Draw Minor Ticks
    if (totalMinor > 0) {
        painter.setPen(QPen(d_ptr->m_scaleColor.darker(130), 1.0));
        for (int i = 0; i <= totalDivisions; ++i) {
            if (i % (totalMinor + 1) == 0) continue;
            double frac = static_cast<double>(i) / totalDivisions;
            double val = d_ptr->m_minimum + frac * valRange;
            double angle = valueToAngle(val);
            double rad = (angle - 90.0) * M_PI / 180.0;
            double cosR = std::cos(rad);
            double sinR = std::sin(rad);

            QPointF p1(center.x() + (scaleRadius - minorTickLen) * cosR, center.y() + (scaleRadius - minorTickLen) * sinR);
            QPointF p2(center.x() + scaleRadius * cosR, center.y() + scaleRadius * sinR);
            painter.drawLine(p1, p2);
        }
    }

    // Draw Major Ticks and Aligned Numeric Labels
    painter.setFont(layout.font);

    QPen majorPen(d_ptr->m_scaleColor, 1.6, Qt::SolidLine, Qt::RoundCap);

    for (int i = 0; i <= totalTicks; ++i) {
        double frac = static_cast<double>(i) / totalTicks;
        double val = d_ptr->m_minimum + frac * valRange;
        double angle = valueToAngle(val);
        double rad = (angle - 90.0) * M_PI / 180.0;
        double cosR = std::cos(rad);
        double sinR = std::sin(rad);

        // Tick mark
        painter.setPen(majorPen);
        QPointF p1(center.x() + (scaleRadius - tickLen) * cosR, center.y() + (scaleRadius - tickLen) * sinR);
        QPointF p2(center.x() + scaleRadius * cosR, center.y() + scaleRadius * sinR);
        painter.drawLine(p1, p2);
    }

    // #182: outside the value limits the band of the ticks is hatched, and each limit inside the range has a radial
    // stop mark that reaches further in than the ticks: the limits do not rely on colour
    const double limitLow = d_ptr->limitLow();
    const double limitHigh = d_ptr->limitHigh();
    if (limitLow > d_ptr->m_minimum || limitHigh < d_ptr->m_maximum) {
        const double inner = scaleRadius - tickLen;
        const auto pointAt = [&](double r, double angle) {
            const double rad = (angle - 90.0) * M_PI / 180.0;
            return QPointF(center.x() + r * std::cos(rad), center.y() + r * std::sin(rad));
        };
        const QRectF outerRect(center.x() - scaleRadius, center.y() - scaleRadius, 2.0 * scaleRadius, 2.0 * scaleRadius);
        const QRectF innerRect(center.x() - inner, center.y() - inner, 2.0 * inner, 2.0 * inner);
        const double spacing = std::max(3.0, radius * 0.05); // Between the hatch lines, at the middle of the band
        const double stepAngle = spacing / ((inner + scaleRadius) * 0.5) * 180.0 / M_PI;
        const auto hatch = [&](double from, double to) {
            const double a0 = valueToAngle(from);
            const double a1 = valueToAngle(to);
            if (a1 <= a0) return;
            // The band between the two angles; QPainterPath angles go counter-clockwise from 3 o'clock
            QPainterPath band;
            band.arcMoveTo(outerRect, 90.0 - a0);
            band.arcTo(outerRect, 90.0 - a0, -(a1 - a0));
            band.arcTo(innerRect, 90.0 - a1, a1 - a0);
            band.closeSubpath();
            painter.save();
            painter.setClipPath(band, Qt::IntersectClip);
            painter.setPen(QPen(d_ptr->m_scaleColor, 1.0));
            for (double a = a0 - stepAngle; a <= a1 + stepAngle; a += stepAngle) {
                painter.drawLine(pointAt(inner, a), pointAt(scaleRadius, a + stepAngle * 1.2));
            }
            painter.restore();
        };
        if (limitLow > d_ptr->m_minimum) hatch(d_ptr->m_minimum, limitLow);
        if (limitHigh < d_ptr->m_maximum) hatch(limitHigh, d_ptr->m_maximum);
        painter.setPen(QPen(d_ptr->m_scaleColor, std::max(2.5, radius * 0.03), Qt::SolidLine, Qt::FlatCap));
        for (const double limit : {limitLow, limitHigh}) {
            if (limit > d_ptr->m_minimum && limit < d_ptr->m_maximum) {
                const double angle = valueToAngle(limit);
                painter.drawLine(pointAt(scaleRadius - tickLen * 1.5, angle), pointAt(scaleRadius, angle));
            }
        }
    }

    // Numeric Labels
    painter.setPen(d_ptr->m_textColor);
    for (int i : layout.labels.drawn) {
        const internal::LayoutRect &box = layout.boxes[static_cast<size_t>(i)];
        // TextDontClip: the glyphs can exceed boundingRect() (CoreText on macOS, see #31 / #35);
        // the rectangle only positions the label
        // #226: shifted so that the letter spacing after the last character stays out of the centring (labelShift())
        painter.drawText(QRectF(box.x + layout.shifts[static_cast<size_t>(i)], box.y, box.w, box.h),
                         Qt::AlignCenter | Qt::TextDontClip, layout.texts[static_cast<size_t>(i)]);
    }

    // Static Digital Pod at bottom (if enabled)
    if (d_ptr->m_valueDisplayVisible) {
        painter.setPen(QPen(d_ptr->m_knobColor.darker(160), IndustrialKnobPrivate::kPodPen));
        painter.setBrush(QColor(16, 20, 26)); // opaque, as the gauge pods (#159)
        painter.drawRoundedRect(layout.pod, 3.0, 3.0);
    }

    d_ptr->m_cacheDirty = false;
}

void IndustrialKnob::paintEvent(QPaintEvent *)
{
    // #170: a window moved to a monitor of another DPR is repainted. The scale and the ink follow by themselves, but a
    // layout keeps the old minimum until it is told. Here, since a DPR can change on the same screen and has no event
    // of its own before Qt 6.6. Once: the minimum is computed again only when asked for
    if (d_ptr->m_minimumWidth != 0
        && (d_ptr->m_minimumWidthDpr != devicePixelRatioF() || d_ptr->m_minimumWidthDpi != logicalDpiY()
            || d_ptr->m_minimumWidthFontScale != fontScaleOf(*this))) {
        d_ptr->minimumSizeChanged(this);
    }

    // #64: the cache follows the logical DPI, which can change alone (the width of the pod comes from the readout at 7 pt,
    // and its height, the labels and the readout from the font scale)
    if (d_ptr->m_cacheDirty || d_ptr->m_cachePixmap.size() != (QSizeF(size()) * devicePixelRatioF()).toSize()
        || d_ptr->m_cacheDpi != logicalDpiY() || d_ptr->m_cacheFontScale != fontScaleOf(*this)) {
        renderStaticScale(size());
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    // 1. Fast Blit of Cached Scale & Frame
    painter.drawPixmap(0, 0, d_ptr->m_cachePixmap);

    const internal::KnobScaleGeometry &scale = d_ptr->scaleFor(size(), font(), devicePixelRatioF(), logicalDpiY(), fontScaleOf(*this)).geometry;
    const QPointF center(scale.centerX, scale.centerY);
    const double radius = scale.radius;
    const double knobRadius = radius * 0.65;

    if (knobRadius <= 5.0) return;

    // 2. Active Illuminated Track Arc
    if (d_ptr->m_trackVisible) {
        double trackRadius = radius * 0.84;
        double aStart = d_ptr->m_startAngle;
        double aEnd = valueToAngle(d_ptr->m_value);
        int steps = std::max(6, static_cast<int>(std::abs(aEnd - aStart) * 0.6));

        QPainterPath trackPath;
        for (int i = 0; i <= steps; ++i) {
            double a = aStart + (aEnd - aStart) * (static_cast<double>(i) / steps);
            double rad = (a - 90.0) * M_PI / 180.0;
            double px = center.x() + trackRadius * std::cos(rad);
            double py = center.y() + trackRadius * std::sin(rad);
            if (i == 0) trackPath.moveTo(px, py);
            else trackPath.lineTo(px, py);
        }

        QPen trackPen(d_ptr->m_trackColor, std::max(2.5, radius * 0.04), Qt::SolidLine, Qt::RoundCap);
        painter.strokePath(trackPath, trackPen);
    }

    // 3. Focus ring (#183): solid, in textColor, which contrasts with the background like the labels in any theme
    if (hasFocus()) {
        painter.setPen(QPen(d_ptr->m_textColor, 2.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(center, knobRadius + 4.0, knobRadius + 4.0);
    }

    // 4. Outer Knurled Grip Texture (CNC Serrations / Knurling effect)
    painter.save();
    painter.translate(center);
    painter.rotate(valueToAngle(d_ptr->m_value));

    // Outer Knurling Base Ring
    QRadialGradient knurlGrad(QPointF(0, 0), knobRadius);
    knurlGrad.setColorAt(0.0, d_ptr->m_knobColor.lighter(130));
    knurlGrad.setColorAt(0.85, d_ptr->m_knobColor);
    knurlGrad.setColorAt(1.0, d_ptr->m_knobColor.darker(150));

    painter.setPen(QPen(d_ptr->m_knobColor.darker(180), 1.2));
    painter.setBrush(knurlGrad);
    painter.drawEllipse(QPointF(0, 0), knobRadius, knobRadius);

    // Serration teeth (32 teeth)
    const int teethCount = 32;
    const double toothLen = knobRadius * 0.09;
    QPen toothPen(d_ptr->m_knobColor.darker(170), 1.2);
    painter.setPen(toothPen);

    for (int i = 0; i < teethCount; ++i) {
        double deg = i * (360.0 / teethCount);
        double rad = deg * M_PI / 180.0;
        double c = std::cos(rad);
        double s = std::sin(rad);
        painter.drawLine(QPointF((knobRadius - toothLen) * c, (knobRadius - toothLen) * s),
                         QPointF(knobRadius * c, knobRadius * s));
    }

    // 5. Beveled Face Rim & Brushed Metallic Face
    const double faceRadius = knobRadius * 0.84;
    QLinearGradient faceGrad(QPointF(-faceRadius, -faceRadius), QPointF(faceRadius, faceRadius));
    faceGrad.setColorAt(0.0, d_ptr->m_knobColor.lighter(140));
    faceGrad.setColorAt(0.5, d_ptr->m_knobColor.lighter(105));
    faceGrad.setColorAt(1.0, d_ptr->m_knobColor.darker(140));

    painter.setPen(QPen(d_ptr->m_knobColor.darker(180), 1.0));
    painter.setBrush(faceGrad);
    painter.drawEllipse(QPointF(0, 0), faceRadius, faceRadius);

    // Inner Specular Glare Ring
    const double innerFace = faceRadius * 0.90;
    QRadialGradient innerGrad(QPointF(-innerFace * 0.3, -innerFace * 0.3), innerFace * 1.2);
    innerGrad.setColorAt(0.0, d_ptr->m_knobColor.lighter(150));
    innerGrad.setColorAt(0.4, d_ptr->m_knobColor);
    innerGrad.setColorAt(1.0, d_ptr->m_knobColor.darker(160));

    painter.setPen(Qt::NoPen);
    painter.setBrush(innerGrad);
    painter.drawEllipse(QPointF(0, 0), innerFace, innerFace);

    // 6. Laser-Etched Pointer Indicator (High contrast pointer)
    const double ptrInner = innerFace * IndustrialKnobPrivate::kPointerInner;
    const double ptrOuter = innerFace * IndustrialKnobPrivate::kPointerOuter;
    const double ptrWidth = std::max(2.5, knobRadius * 0.07);

    // Pointer notch polygon (pointing towards negative Y, which rotates with painter)
    QPolygonF ptrPoly;
    ptrPoly << QPointF(-ptrWidth * 0.5, -ptrInner)
            << QPointF(-ptrWidth * 0.5, -ptrOuter + IndustrialKnobPrivate::kPointerTip)
            << QPointF(0.0, -ptrOuter)
            << QPointF(ptrWidth * 0.5, -ptrOuter + IndustrialKnobPrivate::kPointerTip)
            << QPointF(ptrWidth * 0.5, -ptrInner);

    painter.setPen(QPen(d_ptr->m_pointerColor.darker(150), 0.8));
    painter.setBrush(d_ptr->m_pointerColor);
    painter.drawPolygon(ptrPoly);

    // Specular center dot; in read-only and disabled the mark of the state is there instead
    if (!d_ptr->m_readOnly && isEnabled()) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 255, 255, 140));
        painter.drawEllipse(QPointF(-1.0, -1.0), 2.5, 2.5);
    }

    painter.restore();

    // #182, #243: the mark of the state at the centre of the cap: the ⊘ of disabled, which wins over read-only, or the
    // padlock of read-only. 45 % of the cap, on a disc of knobColor that covers the inner end of the pointer, so the
    // contrast does not depend on the pointer; paths, so they need no font
    if (!isEnabled() || d_ptr->m_readOnly) {
        const double disc = IndustrialKnobPrivate::stateMarkDiscRadius(scale);
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(d_ptr->m_knobColor);
        painter.drawEllipse(QPointF(scale.centerX, scale.centerY), disc, disc);
        painter.restore();
        if (!isEnabled()) {
            internal::drawDisabledMark(painter, IndustrialKnobPrivate::disabledMarkRect(scale), d_ptr->m_textColor);
        } else {
            internal::drawPadlock(painter, IndustrialKnobPrivate::stateMarkPadlockRect(scale), d_ptr->m_textColor);
        }
    }

    // 7. Dynamic Digital Value Readout (Bottom Pod)
    if (d_ptr->m_valueDisplayVisible) {
        const IndustrialKnobPrivate::ScaleLayout &layout = d_ptr->scaleFor(size(), font(), devicePixelRatioF(), logicalDpiY(), fontScaleOf(*this));
        const QRectF podRect = layout.pod;

        const QString valStr = d_ptr->readoutText();
        const QFont valFont = IndustrialKnobPrivate::readoutFont(font(), layout.readoutPixelSize);
        painter.setFont(valFont);
        painter.setPen(d_ptr->m_pointerColor);
        // #226: the ink centred in the pod, not the advance (which holds the letter spacing after the last glyph), from
        // the origin on a whole device pixel; the baseline as Qt::AlignVCenter places it. Not clipped: from
        // minimumSizeHint() up the pod holds the readout
        const double dpr = devicePixelRatioF();
        const QFontMetricsF fm(valFont);
        const double x = podRect.center().x() - d_ptr->readoutInkCentre(valStr, valFont, dpr);
        const double baseline = podRect.top() + (podRect.height() - fm.height()) * 0.5 + fm.ascent();
        painter.drawText(QPointF(std::round(x * dpr) / dpr, std::round(baseline * dpr) / dpr), valStr);
    }
}

} // namespace QtIndustrialWidgets
