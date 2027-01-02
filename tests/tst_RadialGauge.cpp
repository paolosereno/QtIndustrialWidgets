// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include <QtTest/QtTest>
#include <QtIndustrialWidgets/RadialGauge.h>

#include "ScaleLabelCases.h"
#include "FontTestUtils.h"
#include "PrecisionTestUtils.h"
#include "FontDpiTestUtils.h"
#include "ScreenChangeTestUtils.h"
#include "LabelInkTestUtils.h"
#include "ValueStateTestUtils.h"

#include <memory>
#include <QtGui/QFontMetricsF>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <limits>
#include <set>
#include <utility>

#include "ReadoutTestUtils.h"
#include "TextInkTestUtils.h"
#include "TextMetricsTestUtils.h"
#include "internal/LinearGaugeScale.h"
#include "internal/NumberFormat.h"
#include "internal/RadialGaugeLayout.h"
#include "internal/RadialGaugeTestAccess.h"
#include "internal/ValueClassification.h"
#include "RangeOrderTestUtils.h"

using namespace QtIndustrialWidgets;
using namespace ReadoutTest;

namespace {

struct GaugeConfig {
    int side{300};
    double minimum{0.0};
    double maximum{100.0};
    int precision{1};
    double startAngle{-135.0};
    double spanAngle{270.0};
};

// The gauge rendered at the screen device pixel ratio (QT_SCALE_FACTOR in ctest)
QImage renderGauge(RadialGauge &gauge)
{
    return gauge.grab().toImage().convertToFormat(QImage::Format_ARGB32);
}

void configure(RadialGauge &gauge, const GaugeConfig &c)
{
    gauge.setRange(c.minimum, c.maximum);
    gauge.setPrecision(c.precision);
    gauge.setStartAngle(c.startAngle);
    gauge.setSpanAngle(c.spanAngle);
    gauge.resize(c.side, c.side);
}

// Pixels that differ between two renders of the same size
QVector<QPoint> differingPixels(const QImage &a, const QImage &b)
{
    QVector<QPoint> out;
    for (int y = 0; y < a.height(); ++y) {
        const auto *la = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        const auto *lb = reinterpret_cast<const QRgb *>(b.constScanLine(y));
        for (int x = 0; x < a.width(); ++x) {
            if (la[x] != lb[x]) {
                out.push_back(QPoint(x, y));
            }
        }
    }
    return out;
}

QRect boundingBox(const QVector<QPoint> &points)
{
    QRect box;
    for (const QPoint &p : points) {
        box |= QRect(p, QSize(1, 1));
    }
    return box;
}

// Device-pixel ink box of the digital value. The value is drawn in errorColor (value >= error
// threshold, bands hidden so that errorColor colours nothing else): a transparent errorColor
// renders everything but the value.
QRect valueInkBox(RadialGauge &gauge)
{
    gauge.setThresholdBandsVisible(false);
    gauge.setWarningThreshold(gauge.minimum() + (gauge.maximum() - gauge.minimum()) * 0.5);
    gauge.setErrorThreshold(gauge.minimum() + (gauge.maximum() - gauge.minimum()) * 0.6);
    gauge.setValue(gauge.maximum());
    gauge.setErrorColor(QColor(0, 0, 0, 0));
    const QImage withoutValue = renderGauge(gauge);
    gauge.setErrorColor(Qt::red);
    return boundingBox(differingPixels(withoutValue, renderGauge(gauge)));
}

// #151: a gauge whose needle and readout can be told apart in a render. The needle is pure blue
// (its facets are lighter and darker shades of it), a hue nothing else uses with the bands hidden;
// the readout stays in the near-white textColor (thresholds above the range), without a unit.
void prepareForReadout(RadialGauge &gauge)
{
    configure(gauge, GaugeConfig{300, 0.0, 100.0, 1, -135.0, 270.0});
    gauge.setUnit(QString());
    gauge.setThresholdBandsVisible(false);
    gauge.setWarningThreshold(1000.0);
    gauge.setErrorThreshold(2000.0);
    gauge.setNeedleColor(QColor(0, 0, 255));
}

bool isNeedlePixel(QRgb p)
{
    return qBlue(p) > 150 && qBlue(p) - qRed(p) > 80 && qBlue(p) - qGreen(p) > 80;
}

QVector<QPoint> needlePixels(const QImage &image)
{
    QVector<QPoint> out;
    for (int y = 0; y < image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (isNeedlePixel(line[x])) {
                out.push_back(QPoint(x, y));
            }
        }
    }
    return out;
}

// Needle pixels outside \a box. The antialiased edges of the needle blend with what lies under them, so where
// the needle crosses the digital display they change with the readout
QVector<QPoint> needlePixelsOutside(const QImage &image, const QRect &box)
{
    QVector<QPoint> out;
    for (const QPoint &p : needlePixels(image)) {
        if (!box.contains(p)) {
            out.push_back(p);
        }
    }
    return out;
}

// Device-pixel box of the digital display: the pixels that change when it is shown
QRect displayBox(RadialGauge &gauge)
{
    gauge.setDigitalDisplayVisible(false);
    const QImage without = renderGauge(gauge);
    gauge.setDigitalDisplayVisible(true);
    return boundingBox(differingPixels(without, renderGauge(gauge)));
}

// Number of scale pixels (those that change with the scale and zone colours while the display is hidden)
// that the display covers
int scalePixelsCovered(RadialGauge &gauge)
{
    auto colours = [](RadialGauge &g, const std::array<QColor, 4> &c) {
        g.setScaleColor(c[0]);
        g.setNormalColor(c[1]);
        g.setWarningColor(c[2]);
        g.setErrorColor(c[3]);
    };
    const std::array<QColor, 4> first{QColor(1, 200, 255), QColor(200, 1, 255), QColor(255, 200, 1), QColor(1, 255, 200)};
    const std::array<QColor, 4> second{QColor(255, 120, 0), QColor(0, 255, 120), QColor(120, 0, 255), QColor(255, 0, 120)};

    gauge.setDigitalDisplayVisible(false);
    colours(gauge, first);
    const QImage hiddenFirst = renderGauge(gauge);
    colours(gauge, second);
    const QVector<QPoint> scale = differingPixels(hiddenFirst, renderGauge(gauge));
    if (scale.size() <= 100) {
        return -1; // no scale found: the check would prove nothing
    }

    gauge.setDigitalDisplayVisible(true);
    colours(gauge, first);
    const QImage shownFirst = renderGauge(gauge);
    colours(gauge, second);
    const QImage shownSecond = renderGauge(gauge);
    int covered = 0;
    for (const QPoint &p : scale) {
        covered += shownFirst.pixel(p) == shownSecond.pixel(p) ? 1 : 0;
    }
    return covered;
}

// The readout alone, in readoutColor: thresholds above the range, no bands, and a needle that hides nothing
void isolateReadout(RadialGauge &gauge)
{
    const double top = gauge.maximum() + 2.0 * (gauge.maximum() - gauge.minimum());
    gauge.setThresholdBandsVisible(false);
    gauge.setWarningThreshold(top);
    gauge.setErrorThreshold(top * 2.0 + 1.0);
    gauge.setNeedleColor(QColor(0, 0, 0, 0));
}

// Device-pixel ink of the readout of \a input (isolateReadout() first)
QVector<QPoint> readoutInkOf(RadialGauge &gauge, double input)
{
    gauge.setValue(input);
    gauge.setReadoutColor(QColor(255, 0, 255));
    const QImage first = renderGauge(gauge);
    gauge.setReadoutColor(QColor(255, 255, 0));
    return differingPixels(first, renderGauge(gauge));
}

// Device-pixel box of the pod alone, its rim included: display box without the unit above it
QRect podBox(RadialGauge &gauge)
{
    const QRect display = displayBox(gauge);
    gauge.setBezelColor(QColor(200, 30, 30));
    const QImage first = renderGauge(gauge);
    gauge.setBezelColor(QColor(30, 200, 30));
    return boundingBox(differingPixels(first, renderGauge(gauge))).intersected(display);
}

// Device-pixel ink of the scale labels, with the render it comes from. Same state and same text colour for
// all the renders to compare: what differs on these pixels has been covered
struct LabelInkRender {
    QImage image;
    QVector<QPoint> ink;
};

LabelInkRender labelInk(RadialGauge &gauge)
{
    gauge.setTextColor(QColor(255, 255, 0));
    const QImage other = renderGauge(gauge);
    gauge.setTextColor(QColor(255, 0, 255));
    LabelInkRender out;
    out.image = renderGauge(gauge);
    out.ink = differingPixels(out.image, other);
    return out;
}

// #208: the texts of the major labels, as the gauge writes them (the decimals of the whole scale)
QStringList majorLabelTexts(const RadialGauge &gauge)
{
    std::vector<double> values;
    for (int i = 0; i <= gauge.majorTicks(); ++i) {
        const double frac = static_cast<double>(i) / gauge.majorTicks();
        values.push_back(gauge.minimum() + frac * (gauge.maximum() - gauge.minimum()));
    }
    return internal::scaleLabelTexts(values, gauge.precision());
}

// The text of the major label nearest to \a value
QString majorLabelText(const RadialGauge &gauge, double value)
{
    const double frac = (value - gauge.minimum()) / (gauge.maximum() - gauge.minimum());
    const int index = static_cast<int>(std::lround(frac * gauge.majorTicks()));
    return majorLabelTexts(gauge).at(std::clamp(index, 0, gauge.majorTicks()));
}

// Device-pixel box of the scale label of \a value on the gauge at its size
QRect labelBox(const RadialGauge &gauge, double value)
{
    const internal::RadialScaleGeometry geo = internal::radialScaleGeometry(std::min(gauge.width(), gauge.height()));
    QFont font = gauge.font();
    font.setPixelSize(geo.labelFontPx);
    font.setBold(true);
    const QRectF text = QFontMetricsF(font).boundingRect(majorLabelText(gauge, value));
    const double frac = (value - gauge.minimum()) / (gauge.maximum() - gauge.minimum());
    // #64: at the label radius, or nearer the centre where the box would reach the ticks
    const internal::LayoutRect box = internal::radialLabelBox(geo, gauge.width() * 0.5, gauge.height() * 0.5,
                                                              gauge.startAngle() + frac * gauge.spanAngle(), text.width(),
                                                              text.height());
    const double x = box.x;
    const double y = box.y;
    const double dpr = gauge.devicePixelRatioF();
    return QRectF((x - 1.0) * dpr, (y - 1.0) * dpr, (text.width() + 2.0) * dpr, (text.height() + 2.0) * dpr).toAlignedRect();
}

struct KeptInk {
    int total{0};
    int kept{0};
};

// How much of the ink of a label, rendered with the display hidden, is unchanged with the display shown
KeptInk keptInk(const LabelInkRender &hidden, const LabelInkRender &shown, const QRect &box)
{
    KeptInk out;
    for (const QPoint &p : hidden.ink) {
        if (box.contains(p)) {
            ++out.total;
            out.kept += hidden.image.pixel(p) == shown.image.pixel(p) ? 1 : 0;
        }
    }
    return out;
}

// The readout of an out-of-range input holds one more ink group than the same text read as a valid value:
// a triangle with one flat side and the other narrowing to the apex. With \a font set on both gauges
// when given
void checkOutOfRangeMark(const QFont *font)
{
    struct Case {
        double minimum;
        double maximum;
        double input;
        bool up;
    };
    const Case cases[] = {{0.0, 100.0, 150.0, true}, {0.0, 100.0, -50.0, false}};
    for (const Case &c : cases) {
        RadialGauge outOfRange;
        prepareForReadout(outOfRange);
        if (font) {
            outOfRange.setFont(*font);
        }
        outOfRange.setValue(50.0);
        const QRect box = displayBox(outOfRange);
        outOfRange.setValue(c.input);

        // The same text read as a valid value, on a range that holds it
        RadialGauge valid;
        prepareForReadout(valid);
        if (font) {
            valid.setFont(*font);
        }
        valid.setRange(std::min(c.minimum, c.input), std::max(c.maximum, c.input));
        valid.setValue(c.input);
        const QRect validBox = displayBox(valid);

        const QVector<InkGroup> marked = readoutInkGroups(renderGauge(outOfRange), box);
        const QVector<InkGroup> plain = readoutInkGroups(renderGauge(valid), validBox);
        const QString where = QStringLiteral("input %1").arg(c.input);
        // One more ink group, the triangle: one flat side, and the other narrowing to the apex
        const QString triangle = triangleError(marked, plain, 1, c.up);
        QVERIFY2(triangle.isEmpty(), qPrintable(where + QStringLiteral(": ") + triangle));
    }
}

// Whether the layout of a gauge keeps both ends of its scale drawn: the first label, and the last one unless it lies on
// the first (\a lastRequired), neither of them cut by the display; and the display clear of the scale (#60)
bool layoutKeepsTheEnds(const RadialGaugePrivate::ScaleLayout &layout, int majorTicks, bool lastRequired, bool display)
{
    if (display && !layout.pod.clearOfScale) return false;
    const auto shown = [&](int label) {
        const auto drawn = std::find(layout.labels.drawn.begin(), layout.labels.drawn.end(), label);
        const int slot = static_cast<int>(drawn - layout.labels.drawn.begin());
        const std::vector<int> &hidden = layout.pod.hiddenLabels;
        return drawn != layout.labels.drawn.end() && std::find(hidden.begin(), hidden.end(), slot) == hidden.end();
    };
    return shown(0) && (!lastRequired || shown(majorTicks));
}

// #290, #64: whether every label of the layout of a gauge of that side, drawn and not hidden by the display, keeps
// podLabelMargin() from the pivot cap (max(4 px, 0.11 r) and half of its 1.2 px pen), as minimumSizeHint() requires
bool layoutKeepsOffThePivot(const RadialGaugePrivate::ScaleLayout &layout, int side)
{
    const double radius = side * 0.5 - 4.0;
    const double keepOut = std::max(4.0, radius * 0.11) + 0.6 + std::max(2.0, radius * 0.02);
    const double centre = side * 0.5;
    const std::vector<int> &hidden = layout.pod.hiddenLabels;
    for (size_t slot = 0; slot < layout.labelRects.size(); ++slot) {
        if (std::find(hidden.begin(), hidden.end(), static_cast<int>(slot)) != hidden.end()) continue;
        const internal::LayoutRect &box = layout.labelRects[slot];
        const double dx = std::max({box.x - centre, 0.0, centre - box.right()});
        const double dy = std::max({box.y - centre, 0.0, centre - box.bottom()});
        if (std::hypot(dx, dy) < keepOut - 1e-9) return false;
    }
    return true;
}

// #60, #290: a span angle that decides the minimum of the default gauge. At the side of the default minimum (270
// degrees), the layout drawn with that span (test hook) does not keep both ends of the scale, so the minimum with that
// span is larger: from its minimum up every side keeps them. The first of 30, 40, ..., 350 degrees that does, since
// which one does depends on the font (without installed fonts, the boxes drawn for the glyphs are wider than digits);
// 0 when none does
double spanThatDecidesTheMinimum()
{
    RadialGauge reference;
    const int side = reference.minimumSizeHint().width();
    for (double span = 30.0; span <= 350.0; span += 10.0) {
        RadialGauge gauge;
        gauge.setSpanAngle(span);
        gauge.resize(gauge.sizeHint());
        const RadialGaugePrivate::ScaleLayout preferred = internal::RadialGaugeTestAccess::layout(gauge);
        const bool lastRequired = std::find(preferred.labels.drawn.begin(), preferred.labels.drawn.end(), gauge.majorTicks())
                                  != preferred.labels.drawn.end();
        gauge.resize(side, side);
        if (!layoutKeepsTheEnds(internal::RadialGaugeTestAccess::layout(gauge), gauge.majorTicks(), lastRequired, true)) {
            return span;
        }
    }
    return 0.0;
}

// #290: calls \a check(side, minimum, layout, slot) for every label drawn and not hidden by the display (test hook)
// of the gauge of the current row of addScaleColumns() (300 px, display shown), at every side from minimumSizeHint()
// to sizeHint(), then every 10 px up to 400 px; it stops at the first failure. #64: with the widget font of the
// fontFactor column (the application font that many times larger)
template <typename Check>
void checkShownLabelsFromTheMinimumUp(Check check)
{
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, startAngle);
    QFETCH(double, spanAngle);
    QFETCH(QString, unit);
    QFETCH(double, fontFactor);
    RadialGauge gauge;
    configure(gauge, GaugeConfig{300, minimum, maximum, precision, startAngle, spanAngle});
    gauge.setUnit(unit);
    if (fontFactor != 1.0) gauge.setFont(FontTest::scaledFont(fontFactor));
    const int hint = gauge.minimumSizeHint().width();
    const int ceiling = gauge.sizeHint().width();
    std::vector<int> sides;
    for (int side = hint; side <= ceiling; ++side) sides.push_back(side);
    for (int side = ceiling + 10; side <= 400; side += 10) sides.push_back(side);
    for (const int side : sides) {
        gauge.resize(side, side);
        const RadialGaugePrivate::ScaleLayout layout = internal::RadialGaugeTestAccess::layout(gauge);
        const std::vector<int> &hidden = layout.pod.hiddenLabels;
        for (size_t slot = 0; slot < layout.labelRects.size(); ++slot) {
            if (std::find(hidden.begin(), hidden.end(), static_cast<int>(slot)) != hidden.end()) continue;
            check(side, hint, layout, slot);
            if (QTest::currentTestFailed()) return;
        }
    }
}

// The text of the label in \a slot of layout.labelRects
QString shownLabelText(const RadialGaugePrivate::ScaleLayout &layout, size_t slot)
{
    return layout.labelTexts[static_cast<size_t>(layout.labels.drawn[slot])];
}

} // namespace

class tst_RadialGauge : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void screenChangeOfAVisibleRadialGauge_data();
    void screenChangeOfAVisibleRadialGauge();
    void textSizeFollowsTheWidgetFont_data();
    void textSizeFollowsTheWidgetFont();
    void valueFollowsTheWidgetFont();
    void labelsGrowWhereTheLargerUnitHasNoRoom_data();
    void labelsGrowWhereTheLargerUnitHasNoRoom();
    void textsNeverSmallerWithALargerFont_data();
    void textsNeverSmallerWithALargerFont();
    void minimumIsWhereThePaintedEndsStartOnEveryScale_data();
    void minimumIsWhereThePaintedEndsStartOnEveryScale();
    void applicationFontAtAnotherDpi_data();
    void applicationFontAtAnotherDpi();
    void widgetFontAcrossADpiChange_data();
    void widgetFontAcrossADpiChange();
    void scaleLabelsKeepOffTheScale_data();
    void scaleLabelsKeepOffTheScale();
    void textsKeepClearFromTheMinimumUp_data();
    void textsKeepClearFromTheMinimumUp();
    void scaleLabelsKeepOffTheTicks_data();
    void scaleLabelsKeepOffTheTicks();
    void scaleLabelsKeepOffThePivot_data();
    void scaleLabelsKeepOffThePivot();
    void minimumIsWhereThePaintedEndsStart_data();
    void minimumIsWhereThePaintedEndsStart();
    void scaleLabelsFollowThePrecision_data();
    void scaleLabelsFollowThePrecision();
    void fontChangeRefreshesCache();
    void labelsFollowWidgetFont();
    void initTestCase();
    void defaultValues();
    void rangeAndClamping();
    void invalidRangeIgnored();
    void signalEmission();
    void negativePrecisionAtZeroChangesNothing();
    void noDuplicateSignal();
    void thresholdZones();
    void renderOffscreen();
    void extremeResizeNoCrash();
    void nanAndInfinityResilience();
    void scaleLabelsNotHiddenByDigitalDisplay_data();
    void scaleLabelsNotHiddenByDigitalDisplay();
    void valueTextInsideDigitalDisplay_data();
    void valueTextInsideDigitalDisplay();
    void valueFontNotReducedWhenLoweringAvoidsIt();
    void valueReadoutHasNoNegativeZero_data();
    void valueReadoutHasNoNegativeZero();
    void scaleLabelsHaveNoNegativeZero();
    void scaleLabelsKeepMinimumGap_data();
    void scaleLabelsKeepMinimumGap();
    void digitalDisplayIgnoresUndrawnLabels();
    void digitalDisplayNeverCoversScale_data();
    void digitalDisplayNeverCoversScale();
    void minimumSizeKeepsIndicatorAndEnds_data();
    void minimumSizeKeepsIndicatorAndEnds();
    void minimumSizeHintLimits();
    void minimumSizeHintFollowsConfiguration_data();
    void minimumSizeHintFollowsConfiguration();
    void minimumWithTableEqualsReference_data();
    void minimumWithTableEqualsReference();
    void minimumMeasuresEachTextOnce_data();
    void minimumMeasuresEachTextOnce();
    void minimumMeasuresTheLabelTexts_data();
    void minimumMeasuresTheLabelTexts();
    void minimumTableNotKeptAcrossComputations_data();
    void minimumTableNotKeptAcrossComputations();
    void displayNeverCutsALabel_data();
    void displayNeverCutsALabel();
    void valueFontNeverBelow7pt();
    void outOfRangeReadoutNeverBelow7pt();
    void minimumSizeHintMakesRoomForAWideFont();
    void nanHidesNeedleAndShowsDashes();
    void nanEmitsValueChangedOnce();
    void outOfRangeReadoutShowsTheTrueValue();
    void infiniteReadoutDiffersFromTheBound();
    void rangeChangeReclassifiesTheLastInput();
    void valueStateAndRawValue();
    void valueStateSignalOrder();
    void invalidInputKeepsZoneSignals();
    void readoutTextOfEveryState();
    void outOfRangeMarkIsAShape();
    void outOfRangeMarkWithoutTheGlyphInTheFont();
    void longOutOfRangeReadoutStaysInThePod();
    void unitShownForAnInvalidInput();
    void initialValueFollowsTheRange();
    void rangeOrder_data();
    void rangeOrder();
};

void tst_RadialGauge::initTestCase()
{
}

void tst_RadialGauge::defaultValues()
{
    RadialGauge gauge;
    QCOMPARE(gauge.minimum(), 0.0);
    QCOMPARE(gauge.maximum(), 100.0);
    QCOMPARE(gauge.value(), 0.0);
    QCOMPARE(gauge.spanAngle(), 270.0);
    QCOMPARE(gauge.precision(), 1);
}

void tst_RadialGauge::rangeAndClamping()
{
    RadialGauge gauge;
    gauge.setRange(0.0, 200.0);
    QCOMPARE(gauge.minimum(), 0.0);
    QCOMPARE(gauge.maximum(), 200.0);

    // Value above maximum should be clamped to maximum
    gauge.setValue(250.0);
    QCOMPARE(gauge.value(), 200.0);

    // Value below minimum should be clamped to minimum
    gauge.setValue(-50.0);
    QCOMPARE(gauge.value(), 0.0);

    // Valid value inside range
    gauge.setValue(125.0);
    QCOMPARE(gauge.value(), 125.0);
}

void tst_RadialGauge::invalidRangeIgnored()
{
    RadialGauge gauge;
    gauge.setRange(0.0, 100.0);
    // Setting min >= max should be safely rejected
    gauge.setRange(150.0, 50.0);
    QCOMPARE(gauge.minimum(), 0.0);
    QCOMPARE(gauge.maximum(), 100.0);
}

void tst_RadialGauge::signalEmission()
{
    RadialGauge gauge;
    gauge.setRange(0.0, 100.0);

    QSignalSpy valueSpy(&gauge, &RadialGauge::valueChanged);
    gauge.setValue(45.0);

    QCOMPARE(valueSpy.count(), 1);
    QCOMPARE(valueSpy.takeFirst().at(0).toDouble(), 45.0);
}

// #204 item 1: the precision is clamped to 0 before the comparison, so setPrecision(-1) at precision 0 is no change
void tst_RadialGauge::negativePrecisionAtZeroChangesNothing()
{
    PrecisionTest::checkNegativePrecisionAtZero<RadialGauge>(true);
}

void tst_RadialGauge::noDuplicateSignal()
{
    RadialGauge gauge;
    gauge.setRange(0.0, 100.0);
    gauge.setValue(45.0);

    QSignalSpy valueSpy(&gauge, &RadialGauge::valueChanged);
    // Setting identical value should not emit duplicate signal
    gauge.setValue(45.0);
    QCOMPARE(valueSpy.count(), 0);
}

void tst_RadialGauge::thresholdZones()
{
    RadialGauge gauge;
    gauge.setRange(0.0, 100.0);
    gauge.setWarningThreshold(75.0);
    gauge.setErrorThreshold(90.0);

    QCOMPARE(gauge.warningThreshold(), 75.0);
    QCOMPARE(gauge.errorThreshold(), 90.0);
}

void tst_RadialGauge::renderOffscreen()
{
    RadialGauge gauge;
    gauge.setRange(0.0, 100.0);
    gauge.setValue(60.0);
    gauge.resize(250, 250);

    QPixmap pix(gauge.size());
    pix.fill(Qt::transparent);
    gauge.render(&pix);
    QVERIFY(!pix.isNull());
}

void tst_RadialGauge::extremeResizeNoCrash()
{
    RadialGauge gauge;
    // Tiny size
    gauge.resize(2, 2);
    QPixmap pixSmall(gauge.size());
    gauge.render(&pixSmall);

    // 4K Ultra HD size
    gauge.resize(3840, 2160);
    QPixmap pix4k(gauge.size());
    gauge.render(&pix4k);
    QVERIFY(!pix4k.isNull());
}

void tst_RadialGauge::nanAndInfinityResilience()
{
    RadialGauge gauge;
    gauge.setRange(0.0, 100.0);
    gauge.setValue(50.0);
    QCOMPARE(gauge.value(), 50.0);

    // NaN input is shown as invalid, never as the last value (#151; it was held before)
    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QVERIFY(std::isnan(gauge.value()));

    // +Infinity must clamp to maximum
    gauge.setValue(std::numeric_limits<double>::infinity());
    QCOMPARE(gauge.value(), 100.0);

    // -Infinity must clamp to minimum
    gauge.setValue(-std::numeric_limits<double>::infinity());
    QCOMPARE(gauge.value(), 0.0);

    // Invalid range setters with NaN or Inf must be ignored
    gauge.setRange(std::numeric_limits<double>::quiet_NaN(), 100.0);
    QCOMPARE(gauge.minimum(), 0.0);
    gauge.setRange(0.0, std::numeric_limits<double>::infinity());
    QCOMPARE(gauge.maximum(), 100.0);

    // Render offscreen to ensure no NaN warnings or painter faults occur
    gauge.resize(200, 200);
    QPixmap pix(gauge.size());
    gauge.render(&pix);
    QVERIFY(!pix.isNull());
}

void tst_RadialGauge::scaleLabelsNotHiddenByDigitalDisplay_data()
{
    QTest::addColumn<int>("side");
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("precision");
    QTest::addColumn<double>("startAngle");
    QTest::addColumn<double>("spanAngle");

    struct Range { const char *name; double min; double max; int precision; };
    const Range ranges[] = {{"0-100", 0.0, 100.0, 1}, {"0-8000", 0.0, 8000.0, 0}, {"-1000-1000", -1000.0, 1000.0, 0}};
    struct Arc { const char *name; double start; double span; };
    const Arc arcs[] = {{"270", -135.0, 270.0}, {"240", -120.0, 240.0}};
    for (int side : {200, 260, 300, 400}) {
        for (const Range &r : ranges) {
            for (const Arc &a : arcs) {
                QTest::addRow("%d px, %s, arc %s", side, r.name, a.name)
                    << side << r.min << r.max << r.precision << a.start << a.span;
            }
        }
    }
}

// #43: the digital display pod (and its unit text) must not paint over any scale label.
// Scale-label pixels are those that change with textColor while the display is hidden (textColor
// then colours only the labels); none of them may change when the display is shown.
void tst_RadialGauge::scaleLabelsNotHiddenByDigitalDisplay()
{
    QFETCH(int, side);
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, startAngle);
    QFETCH(double, spanAngle);
    const GaugeConfig config{side, minimum, maximum, precision, startAngle, spanAngle};

    RadialGauge gauge;
    configure(gauge, config);
    gauge.setUnit(QStringLiteral("RPM"));
    gauge.setValue(minimum);

    gauge.setDigitalDisplayVisible(false);
    gauge.setTextColor(Qt::white);
    const QImage hiddenWhite = renderGauge(gauge);
    gauge.setTextColor(Qt::red);
    const QImage hiddenRed = renderGauge(gauge);
    gauge.setTextColor(Qt::white);
    gauge.setDigitalDisplayVisible(true);
    const QImage shown = renderGauge(gauge);

    const QVector<QPoint> labelPixels = differingPixels(hiddenWhite, hiddenRed);
    QVERIFY2(labelPixels.size() > 100, qPrintable(QStringLiteral("only %1 label pixels").arg(labelPixels.size())));

    int hidden = 0;
    QRect hiddenBox;
    for (const QPoint &p : labelPixels) {
        if (shown.pixel(p) != hiddenWhite.pixel(p)) {
            ++hidden;
            hiddenBox |= QRect(p, QSize(1, 1));
        }
    }
    QVERIFY2(hidden == 0, qPrintable(QStringLiteral("%1 of %2 scale-label pixels painted over by the digital display, "
                                                    "device box %3,%4 %5x%6 (DPR %7)")
                                         .arg(hidden).arg(labelPixels.size())
                                         .arg(hiddenBox.x()).arg(hiddenBox.y()).arg(hiddenBox.width()).arg(hiddenBox.height())
                                         .arg(shown.devicePixelRatio())));
}

void tst_RadialGauge::valueTextInsideDigitalDisplay_data()
{
    QTest::addColumn<int>("side");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("precision");

    QTest::addRow("200 px, 100000") << 200 << 100000.0 << 0;
    QTest::addRow("200 px, 100000.0") << 200 << 100000.0 << 1;
    QTest::addRow("200 px, 1000000.00") << 200 << 1000000.0 << 2;
    QTest::addRow("200 px, 10000000.000") << 200 << 10000000.0 << 3; // no room even below the labels
    QTest::addRow("300 px, 8000") << 300 << 8000.0 << 0;
}

// #43: the value text is never cut or abbreviated: the pod contains the whole value, even when a
// value too wide for the space between the labels makes the pod grow over them (on main a value
// wider than the pod is clipped at its edges).
// The value is drawn in errorColor (value >= error threshold, bands hidden so that errorColor
// colours nothing else): a transparent errorColor renders the pod alone.
void tst_RadialGauge::valueTextInsideDigitalDisplay()
{
    QFETCH(int, side);
    QFETCH(double, maximum);
    QFETCH(int, precision);

    RadialGauge gauge;
    configure(gauge, GaugeConfig{side, 0.0, maximum, precision, -135.0, 270.0});
    gauge.setUnit(QString());
    gauge.setThresholdBandsVisible(false);
    gauge.setWarningThreshold(maximum * 0.5);
    gauge.setErrorThreshold(maximum * 0.6);
    gauge.setValue(maximum);
    QVERIFY(gauge.value() >= gauge.errorThreshold());

    gauge.setDigitalDisplayVisible(false);
    const QImage noDisplay = renderGauge(gauge);
    gauge.setDigitalDisplayVisible(true);
    gauge.setErrorColor(QColor(0, 0, 0, 0));
    const QImage podOnly = renderGauge(gauge);
    gauge.setErrorColor(Qt::red);
    const QImage podAndValue = renderGauge(gauge);

    const QRect pod = boundingBox(differingPixels(noDisplay, podOnly));
    const QVector<QPoint> valuePixels = differingPixels(podOnly, podAndValue);

    // #60: the number needs its width at 7 pt within the chord of the scale at the bottom of a pod as high as
    // the text, at its preferred place. Without that room it is left out and the state indicator stays
    const internal::RadialScaleGeometry geo = internal::radialScaleGeometry(side);
    QFont valueFont = gauge.font();
    valueFont.setBold(true);
    valueFont.setPixelSize(std::max(internal::minimumReadoutPixelSize(gauge.logicalDpiY()), geo.labelFontPx));
    const QFontMetricsF valueMetrics(valueFont);
    const double scaleInner = geo.majorTickInner - internal::podLabelMargin(geo.radius);
    const double podBottom = geo.radius * 0.28 + valueMetrics.height();
    const double room = 2.0 * std::sqrt(std::max(0.0, scaleInner * scaleInner - podBottom * podBottom));
    const double needed = std::max(valueMetrics.horizontalAdvance(internal::formatFixed(0.0, precision)),
                                   valueMetrics.horizontalAdvance(internal::formatFixed(maximum, precision)))
                          + 2.0 * std::max(3.0, geo.radius * 0.04);
    if (needed > room) {
        QVERIFY2(valuePixels.isEmpty(), qPrintable(QStringLiteral("%1 px of a number with no room (%2 px needed, %3 px free)")
                                                       .arg(valuePixels.size()).arg(needed).arg(room)));
        isolateReadout(gauge);
        for (double input : {std::numeric_limits<double>::quiet_NaN(), maximum * 2.0, -maximum}) {
            const QVector<QPoint> ink = readoutInkOf(gauge, input);
            QVERIFY2(ink.size() >= 3, qPrintable(QStringLiteral("no state indicator for input %1").arg(input)));
            QVERIFY2(pod.contains(boundingBox(ink)), qPrintable(QStringLiteral("indicator for input %1 leaves the display").arg(input)));
        }
        return;
    }

    QVERIFY2(valuePixels.size() > 20, qPrintable(QStringLiteral("only %1 value pixels").arg(valuePixels.size())));
    const QRect value = boundingBox(valuePixels);

    // A value wider than the pod is clipped at the pod rectangle, so its ink reaches the pod edge.
    // The pod keeps at least max(3 px, 0.04 r) of padding on each side of the value; 1 px of that is
    // left to antialiasing, so the ink must stay at least 2 logical px inside the pod.
    const qreal dpr = podAndValue.devicePixelRatio();
    const int margin = qCeil(2.0 * dpr);
    const QRect inner = pod.adjusted(margin, 0, -margin, 0);
    QVERIFY2(inner.contains(value), qPrintable(QStringLiteral("value text %1,%2 %3x%4 is not inside the pod %5,%6 %7x%8 "
                                                              "with a %9 px margin (device pixels, DPR %10)")
                                                   .arg(value.x()).arg(value.y()).arg(value.width()).arg(value.height())
                                                   .arg(pod.x()).arg(pod.y()).arg(pod.width()).arg(pod.height())
                                                   .arg(margin).arg(dpr)));
}

// The input of layoutDigitalPod() for a gauge at its size, as the widget builds it
internal::PodLayoutInput podInputOf(const RadialGauge &gauge)
{
    const internal::RadialScaleGeometry geo = internal::radialScaleGeometry(std::min(gauge.width(), gauge.height()));
    QFont labelFont = gauge.font();
    labelFont.setPixelSize(geo.labelFontPx);
    labelFont.setBold(true);
    const QFontMetricsF fm(labelFont);

    std::vector<internal::LayoutRect> boxes;
    const int ticks = gauge.majorTicks();
    const QStringList labelTexts = majorLabelTexts(gauge);
    for (int i = 0; i <= ticks; ++i) {
        const double frac = static_cast<double>(i) / ticks;
        const QRectF text = fm.boundingRect(labelTexts.at(i));
        boxes.push_back(internal::radialLabelBox(geo, gauge.width() * 0.5, gauge.height() * 0.5,
                                                 gauge.startAngle() + frac * gauge.spanAngle(), text.width(), text.height()));
    }

    internal::PodLayoutInput in;
    in.centerX = gauge.width() * 0.5;
    in.centerY = gauge.height() * 0.5;
    in.radius = geo.radius;
    for (int i : internal::layoutRadialScaleLabels(boxes, internal::scaleLabelMinGap(fm.height())).drawn) {
        in.labelRects.push_back(boxes[static_cast<size_t>(i)]);
    }
    in.padding = std::max(3.0, geo.radius * 0.04);
    in.minimumFontPx = std::max(internal::minimumReadoutPixelSize(gauge.logicalDpiY()), geo.labelFontPx);
    in.preferredFontPx = std::max(in.minimumFontPx, static_cast<int>(geo.radius * 0.15));
    const QStringList texts{internal::formatFixed(gauge.minimum(), gauge.precision()),
                            internal::formatFixed(gauge.maximum(), gauge.precision())};
    QFont valueFont = gauge.font();
    valueFont.setBold(true);
    in.valueWidth = [=](int px) mutable {
        valueFont.setPixelSize(px);
        const QFontMetricsF metrics(valueFont);
        return std::max(metrics.horizontalAdvance(texts[0]), metrics.horizontalAdvance(texts[1]));
    };
    in.valueHeight = [=](int px) mutable {
        valueFont.setPixelSize(px);
        return QFontMetricsF(valueFont).height();
    };
    in.scaleInnerRadius = geo.majorTickInner - internal::podLabelMargin(geo.radius);
    in.scaleStartAngle = gauge.startAngle();
    in.scaleSpanAngle = gauge.spanAngle();
    return in;
}

// True if a pod as high as the text, at \a px, has a place (preferred, or below the labels) where it touches
// neither the scale nor a label: the only reason left to draw the value smaller would be a defect
bool podHasRoomAt(const internal::PodLayoutInput &in, int px)
{
    const double m = internal::podLabelMargin(in.radius);
    const double half = in.valueWidth(px) * 0.5 + in.padding;
    const double height = in.valueHeight(px);
    const double preferredTop = in.centerY + in.radius * 0.28;
    double lowest = preferredTop;
    for (const internal::LayoutRect &label : in.labelRects) {
        if (label.bottom() > in.centerY && label.x < in.centerX + in.radius * 0.34 && label.right() > in.centerX - in.radius * 0.34) {
            lowest = std::max(lowest, label.bottom() + m);
        }
    }
    for (double top : {preferredTop, lowest}) {
        const internal::LayoutRect pod{in.centerX - half, top, 2.0 * half, height};
        const bool onLabel = std::any_of(in.labelRects.begin(), in.labelRects.end(), [&](const internal::LayoutRect &label) {
            return internal::LayoutRect{label.x - m, label.y - m, label.w + 2.0 * m, label.h + 2.0 * m}.intersects(pod);
        });
        const double inner = in.radius * 0.95 - m;
        const double farthest = std::hypot(half, std::max(top, pod.bottom()) - in.centerY);
        if (!onLabel && farthest < inner && !internal::podReachesScale(in, half, top, pod.bottom())) {
            return true;
        }
    }
    return false;
}

// #43 (review of PR #48): between the preferred pod place and the place below the labels, the one giving the
// larger value font is used. The reference is the same gauge with a 180-degree arc, whose end labels are level
// with the centre and leave the preferred place free. The value is as large as on the reference wherever the
// pod has room at that font without touching the scale (#60: the scale has precedence): this is computed from
// the geometry, and a gauge without that room says nothing here. The ink box of the same text may differ by
// 1 device px with the sub-pixel position of the text.
void tst_RadialGauge::valueFontNotReducedWhenLoweringAvoidsIt()
{
    int checked = 0;
    for (int side : {160, 180, 200, 220, 240, 260, 300}) {
        for (double maximum : {8000.0, 100000.0, 1000000.0}) {
            RadialGauge gauge;
            configure(gauge, GaugeConfig{side, 0.0, maximum, 0, -135.0, 270.0});
            gauge.setUnit(QString());
            RadialGauge reference;
            configure(reference, GaugeConfig{side, 0.0, maximum, 0, -90.0, 180.0});
            reference.setUnit(QString());

            const int referencePx = internal::layoutDigitalPod(podInputOf(reference)).valueFontPx;
            if (!podHasRoomAt(podInputOf(gauge), referencePx)) {
                qInfo("%d px, 0-%g: no room at %d px, value ink %dx%d device px, reference %dx%d", side, maximum, referencePx,
                      valueInkBox(gauge).width(), valueInkBox(gauge).height(), valueInkBox(reference).width(), valueInkBox(reference).height());
                continue;
            }
            ++checked;
            const QRect ink = valueInkBox(gauge);
            const QRect referenceInk = valueInkBox(reference);
            QVERIFY(!referenceInk.isEmpty());
            QVERIFY2(ink.height() >= referenceInk.height() - 1 && ink.width() >= referenceInk.width() - 1,
                     qPrintable(QStringLiteral("%1 px, 0-%2: value ink %3x%4 device px, reference (full font) %5x%6 (DPR %7)")
                                    .arg(side).arg(maximum).arg(ink.width()).arg(ink.height())
                                    .arg(referenceInk.width()).arg(referenceInk.height()).arg(gauge.grab().devicePixelRatio())));
        }
    }
    qInfo("%d of 21 gauges have room at the font of their reference", checked);
    QVERIFY(checked >= 3);
}

void tst_RadialGauge::valueReadoutHasNoNegativeZero_data()
{
    QTest::addColumn<int>("precision");
    QTest::addColumn<double>("magnitude");
    QTest::addRow("precision 1, 0.04") << 1 << 0.04;
    QTest::addRow("precision 0, 0.3") << 0 << 0.3;
}

// #46: a negative value that rounds to zero is shown without the sign: the readout of -v is drawn
// exactly like the readout of +v. The readout is the only text in textColor that depends on the
// value (thresholds above the range, so its colour stays textColor; the needle is transparent).
void tst_RadialGauge::valueReadoutHasNoNegativeZero()
{
    QFETCH(int, precision);
    QFETCH(double, magnitude);

    RadialGauge gauge;
    configure(gauge, GaugeConfig{300, -10.0, 10.0, precision, -135.0, 270.0});
    gauge.setUnit(QString());
    gauge.setWarningThreshold(9.0);
    gauge.setErrorThreshold(9.5);
    // Near zero the needle points straight up and covers the scale label "0" at 12 o'clock; at -v
    // and +v it covers slightly different label pixels (16 device px at DPR 1), which would make the
    // two text-ink sets differ for a reason unrelated to the readout. A transparent needle leaves
    // only the text to compare.
    gauge.setNeedleColor(QColor(0, 0, 0, 0));

    auto readoutInk = [&](double value) {
        gauge.setValue(value);
        gauge.setTextColor(Qt::white);
        const QImage white = renderGauge(gauge);
        gauge.setTextColor(Qt::red);
        return TextInk::sorted(TextInk::differingPixels(white, renderGauge(gauge)));
    };
    const QVector<QPoint> negative = readoutInk(-magnitude);
    const QVector<QPoint> positive = readoutInk(magnitude);
    QVERIFY(!positive.isEmpty());
    QVERIFY2(negative == positive,
             qPrintable(QStringLiteral("text ink differs between %1 and %2 (%3 vs %4 pixels, precision %5)")
                            .arg(-magnitude).arg(magnitude).arg(negative.size()).arg(positive.size()).arg(precision)));
}

// #46: no scale label that is zero starts with '-'. Range -0.1..0.5 with 6 major ticks at precision 1: tick 1 is
// -1.4e-17, labelled "0.0" with the 1 decimal that writes every tick exactly (#208). The texts are those the gauge
// measures as label boxes in minimumSizeHint(), the texts of its scale labels (as in scaleLabelsFollowThePrecision)
void tst_RadialGauge::scaleLabelsHaveNoNegativeZero()
{
    RadialGauge gauge;
    gauge.setRange(-0.1, 0.5);
    gauge.setMajorTicks(6);
    gauge.setPrecision(1);
    QVERIFY(-0.1 + 1.0 / 6.0 * 0.6 < 0.0); // The tick is a negative zero
    (void)gauge.minimumSizeHint();
    const auto logs = internal::RadialGaugeTestAccess::lastMinimumMeasures(gauge);
    QVERIFY(!logs.empty());
    QStringList labels;
    for (const auto &m : logs.at(0)) {
        if (m.kind == internal::TextMetricsTable::Kind::BoundingRect && !labels.contains(m.text)) labels << m.text;
    }
    int zeros = 0;
    for (const QString &text : labels) {
        bool ok = false;
        const double value = text.toDouble(&ok);
        QVERIFY2(ok, qPrintable(QStringLiteral("label '%1' is not a number").arg(text)));
        if (value != 0.0) continue;
        ++zeros;
        QVERIFY2(!text.startsWith(QLatin1Char('-')),
                 qPrintable(QStringLiteral("label '%1' is a negative zero (labels: %2)").arg(text, labels.join(QLatin1Char(' ')))));
    }
    QVERIFY2(zeros == 1, qPrintable(QStringLiteral("%1 labels are zero, 1 expected (labels: %2)")
                                        .arg(zeros).arg(labels.join(QLatin1Char(' ')))));
}


void tst_RadialGauge::scaleLabelsKeepMinimumGap_data()
{
    QTest::addColumn<int>("side");
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("precision");

    struct Range { const char *name; double min; double max; int precision; };
    // Wide values that overlap on main (#50) and narrow ones where every label fits
    const Range ranges[] = {{"0-100000", 0.0, 100000.0, 0}, {"0-10000000", 0.0, 10000000.0, 0},
                            {"0-100", 0.0, 100.0, 1}, {"-1000-1000", -1000.0, 1000.0, 0}};
    for (int side : {200, 300}) {
        for (const Range &r : ranges) {
            QTest::addRow("%d px, %s", side, r.name) << side << r.min << r.max << r.precision;
        }
    }
}

// #50: drawn scale labels keep the LinearGauge minimum gap (scaleLabelMinGap() on the label font
// height) and the first and last labels are always drawn. Label pixels are those that change with
// textColor while the display is hidden. They are grouped into clusters: two pixels belong to the
// same cluster when fewer than (minGap - 1) x DPR free device pixels separate them along the axis
// that separates them (1 px logical allowed for glyphs that exceed the font bounding rectangle the
// layout uses). The glyphs of one label are closer than that, so each label is one cluster; two
// labels closer than the minimum merge into one cluster, which is then larger than any label
// drawn alone (+1 px logical).
void tst_RadialGauge::scaleLabelsKeepMinimumGap()
{
    QFETCH(int, side);
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    const GaugeConfig config{side, minimum, maximum, precision, -135.0, 270.0};

    RadialGauge gauge;
    configure(gauge, config);
    gauge.setDigitalDisplayVisible(false);
    gauge.setValue(minimum);
    gauge.setTextColor(Qt::white);
    const QImage white = renderGauge(gauge);
    gauge.setTextColor(Qt::red);
    const QImage red = renderGauge(gauge);
    const qreal dpr = white.devicePixelRatio();
    const QVector<QPoint> ink = differingPixels(white, red);
    QVERIFY2(ink.size() > 100, qPrintable(QStringLiteral("only %1 label pixels").arg(ink.size())));

    const internal::RadialScaleGeometry geo = internal::radialScaleGeometry(side);
    QFont labelFont = gauge.font();
    labelFont.setPixelSize(geo.labelFontPx);
    labelFont.setBold(true);
    const double minGap = internal::scaleLabelMinGap(QFontMetricsF(labelFont).height());
    const double threshold = (minGap - 1.0) * dpr;

    // Largest label drawn alone. Every row has integer tick values, which the gauge prints as
    // integers at any precision (scaleLabelTexts(), #208)
    const int majorTicks = gauge.majorTicks();
    QSize largest;
    for (int i = 0; i <= majorTicks; ++i) {
        const double v = minimum + (maximum - minimum) * i / majorTicks;
        QCOMPARE(v, std::round(v));
        largest = largest.expandedTo(LabelInk::inkBoxAlone(QString::number(static_cast<qint64>(v)), labelFont, dpr).size());
    }
    const int tolerance = static_cast<int>(std::ceil(dpr));

    const QVector<QRect> clusters = LabelInk::inkClusters(ink, threshold);

    for (const QRect &c : std::as_const(clusters)) {
        QVERIFY2(c.width() <= largest.width() + tolerance && c.height() <= largest.height() + tolerance,
                 qPrintable(QStringLiteral("label ink %1x%2 at (%3, %4) is larger than the largest label alone %5x%6: "
                                           "labels closer than %7 device px (minimum gap %8 px, DPR %9)")
                                .arg(c.width()).arg(c.height()).arg(c.x()).arg(c.y())
                                .arg(largest.width()).arg(largest.height()).arg(threshold).arg(minGap).arg(dpr)));
    }

    // The first and last labels: the cluster nearest to the label centre is nearer to it than to the
    // centre of any other label, i.e. it is that label (the glyph ink need not contain the centre:
    // with the box glyphs of a platform without fonts it lies above the middle of the line)
    const QPointF centre(side * 0.5 * dpr, side * 0.5 * dpr);
    std::vector<QPointF> labelCentres;
    const QFontMetricsF labelMetrics(labelFont);
    const QStringList texts = majorLabelTexts(gauge);
    for (int i = 0; i <= majorTicks; ++i) {
        // #64: at the label radius, or nearer the centre where the box would reach the ticks
        const QRectF text = labelMetrics.boundingRect(texts.at(i));
        const internal::LayoutRect box = internal::radialLabelBox(geo, side * 0.5, side * 0.5,
                                                                  gauge.startAngle() + gauge.spanAngle() * i / majorTicks,
                                                                  text.width(), text.height());
        labelCentres.push_back(QPointF(box.x + box.w * 0.5, box.y + box.h * 0.5) * dpr);
    }
    auto distance = [](const QRect &r, const QPointF &p) {
        const double dx = std::max({static_cast<double>(r.left()) - p.x(), 0.0, p.x() - (r.right() + 1)});
        const double dy = std::max({static_cast<double>(r.top()) - p.y(), 0.0, p.y() - (r.bottom() + 1)});
        return std::hypot(dx, dy);
    };
    for (int i : {0, majorTicks}) {
        const QPointF p = labelCentres[static_cast<size_t>(i)];
        QRect nearest;
        double best = std::numeric_limits<double>::infinity();
        for (const QRect &c : std::as_const(clusters)) {
            if (distance(c, p) < best) {
                best = distance(c, p);
                nearest = c;
            }
        }
        int owner = i;
        for (int j = 0; j <= majorTicks; ++j) {
            if (distance(nearest, labelCentres[static_cast<size_t>(j)]) < distance(nearest, labelCentres[static_cast<size_t>(owner)])) {
                owner = j;
            }
        }
        QVERIFY2(owner == i,
                 qPrintable(QStringLiteral("label %1 is not drawn: the nearest ink %2x%3 at (%4, %5), %6 device px from its "
                                           "centre (%7, %8), is nearer to label %9")
                                .arg(i).arg(nearest.width()).arg(nearest.height()).arg(nearest.x()).arg(nearest.y())
                                .arg(best).arg(p.x()).arg(p.y()).arg(owner)));
    }
}

void tst_RadialGauge::digitalDisplayNeverCoversScale_data()
{
    QTest::addColumn<int>("side");
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<double>("startAngle");
    QTest::addColumn<double>("spanAngle");
    QTest::addColumn<QString>("unit");

    struct Range { const char *name; double min; double max; };
    const Range ranges[] = {{"-100000-100000", -100000.0, 100000.0}, {"0-10000000", 0.0, 10000000.0},
                            {"0-100", 0.0, 100.0}, {"-1000-1000", -1000.0, 1000.0}, {"0-100000", 0.0, 100000.0}};
    struct Arc { double start; double span; };
    for (const Arc arc : {Arc{0.0, 360.0}, Arc{-180.0, 360.0}, Arc{-150.0, 300.0}, Arc{-135.0, 270.0}, Arc{-120.0, 240.0}}) {
        for (int side : {90, 100, 120, 160, 200, 300}) {
            for (const Range &r : ranges) {
                for (const char *unit : {"", "RPM"}) {
                    QTest::addRow("%g+%g, %d px, %s %s", arc.start, arc.span, side, r.name, unit)
                        << side << r.min << r.max << arc.start << arc.span << QString::fromLatin1(unit);
                }
            }
        }
    }
}

// #60(a): the pod and the unit never cover the threshold band or a tick. The scale pixels are those
// that change with the scale and zone colours while the display is hidden; with the display
// shown they must all still change.
void tst_RadialGauge::digitalDisplayNeverCoversScale()
{
    QFETCH(int, side);
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(double, startAngle);
    QFETCH(double, spanAngle);
    QFETCH(QString, unit);

    RadialGauge gauge;
    configure(gauge, GaugeConfig{side, minimum, maximum, 0, startAngle, spanAngle});
    gauge.setUnit(unit);
    gauge.setValue(minimum);
    gauge.setWarningThreshold(minimum + 0.6 * (maximum - minimum));
    gauge.setErrorThreshold(minimum + 0.8 * (maximum - minimum));

    const int covered = scalePixelsCovered(gauge);
    QVERIFY2(covered == 0, qPrintable(QStringLiteral("%1 scale pixels covered").arg(covered)));
}

namespace {

struct ScaleRange {
    const char *name;
    double minimum;
    double maximum;
    int precision;
};
const ScaleRange kScaleRanges[] = {{"0-100.0", 0.0, 100.0, 1},          {"0-100", 0.0, 100.0, 0},
                                   {"0-250.0", 0.0, 250.0, 1},          {"0-8000", 0.0, 8000.0, 0},
                                   {"-1000-1000", -1000.0, 1000.0, 0},  {"0-100000", 0.0, 100000.0, 0},
                                   {"-100000-100000", -100000.0, 100000.0, 0}, {"0-10000000", 0.0, 10000000.0, 0}};
struct ScaleArc {
    double start;
    double span;
};
const ScaleArc kScaleArcs[] = {{-135.0, 270.0}, {-120.0, 240.0}, {0.0, 360.0}};

void addScaleColumns()
{
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("precision");
    QTest::addColumn<double>("startAngle");
    QTest::addColumn<double>("spanAngle");
    QTest::addColumn<QString>("unit");
}

void addScaleRows()
{
    for (const ScaleArc arc : kScaleArcs) {
        for (const ScaleRange &r : kScaleRanges) {
            for (const char *unit : {"", "RPM"}) {
                QTest::addRow("%g+%g, %s %s", arc.start, arc.span, r.name, unit)
                    << r.minimum << r.maximum << r.precision << arc.start << arc.span << QString::fromLatin1(unit);
            }
        }
    }
}

// #64: the columns and rows of addScaleColumns() and addScaleRows(), each row with the widget font at every factor of
// \a factors (the application font that many times larger) in the fontFactor column
void addScaleRowsWithFonts(std::initializer_list<double> factors)
{
    addScaleColumns();
    QTest::addColumn<double>("fontFactor");
    for (const double factor : factors) {
        for (const ScaleArc arc : kScaleArcs) {
            for (const ScaleRange &r : kScaleRanges) {
                for (const char *unit : {"", "RPM"}) {
                    QTest::addRow("%g+%g, %s %s, %gx font", arc.start, arc.span, r.name, unit, factor)
                        << r.minimum << r.maximum << r.precision << arc.start << arc.span << QString::fromLatin1(unit)
                        << factor;
                }
            }
        }
    }
}

} // namespace

void tst_RadialGauge::minimumSizeKeepsIndicatorAndEnds_data()
{
    addScaleColumns();
    addScaleRows();
}

// #60(a): from minimumSizeHint() up, Invalid, Underrange and Overrange show their indicator inside the pod,
// the display covers no scale pixel, and the first and last labels are whole. The last label is left out only
// on a span where it lies on the first one. When even sizeHint() cannot keep both ends the result is
// sizeHint() (documented): the indicator and the scale are still checked.
void tst_RadialGauge::minimumSizeKeepsIndicatorAndEnds()
{
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, startAngle);
    QFETCH(double, spanAngle);
    QFETCH(QString, unit);

    RadialGauge gauge;
    configure(gauge, GaugeConfig{300, minimum, maximum, precision, startAngle, spanAngle});
    gauge.setUnit(unit);
    const int hint = gauge.minimumSizeHint().width();
    QCOMPARE(gauge.minimumSizeHint().height(), hint);
    const int ceiling = gauge.sizeHint().width();
    const bool endsRequired = hint < ceiling;
    const double range = maximum - minimum;

    for (int side : {hint, hint + 1, hint + 2, hint + 5, hint + 10, hint + 20, hint + 40, ceiling, 300, 400}) {
        if (side < hint) {
            continue;
        }
        const QString where = QStringLiteral("side %1, hint %2: ").arg(side).arg(hint);
        gauge.resize(side, side);
        gauge.setValue(minimum);
        gauge.setWarningThreshold(minimum + 0.6 * range);
        gauge.setErrorThreshold(minimum + 0.8 * range);
        gauge.setThresholdBandsVisible(true);
        const int covered = scalePixelsCovered(gauge);
        QVERIFY2(covered == 0, qPrintable(where + QStringLiteral("%1 scale pixels covered").arg(covered)));

        isolateReadout(gauge);
        for (double input : {std::numeric_limits<double>::quiet_NaN(), maximum + range, minimum - range}) {
            const QString state = where + QStringLiteral("input %1: ").arg(input);
            const QVector<QPoint> ink = readoutInkOf(gauge, input);
            QVERIFY2(ink.size() >= 3, qPrintable(state + QStringLiteral("no state indicator")));
            const QRect pod = podBox(gauge);
            const QRect box = boundingBox(ink);
            QVERIFY2(pod.contains(box),
                     qPrintable(state + QStringLiteral("readout %1,%2 %3x%4 outside the pod %5,%6 %7x%8")
                                    .arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height())
                                    .arg(pod.x()).arg(pod.y()).arg(pod.width()).arg(pod.height())));
        }

        if (!endsRequired) {
            continue;
        }
        gauge.setValue(std::numeric_limits<double>::quiet_NaN());
        gauge.setDigitalDisplayVisible(false);
        const LabelInkRender hidden = labelInk(gauge);
        gauge.setDigitalDisplayVisible(true);
        const LabelInkRender shown = labelInk(gauge);
        const KeptInk first = keptInk(hidden, shown, labelBox(gauge, minimum));
        QVERIFY2(first.total > 0 && first.kept == first.total,
                 qPrintable(where + QStringLiteral("first label: %1 of %2 pixels").arg(first.kept).arg(first.total)));
        if (spanAngle < 360.0) {
            const KeptInk last = keptInk(hidden, shown, labelBox(gauge, maximum));
            QVERIFY2(last.total > 0 && last.kept == last.total,
                     qPrintable(where + QStringLiteral("last label: %1 of %2 pixels").arg(last.kept).arg(last.total)));
        }
    }
}

// #60(a): the limits of minimumSizeHint(): not below the former fixed 90 x 90, not above sizeHint()
void tst_RadialGauge::minimumSizeHintLimits()
{
    for (const ScaleArc arc : kScaleArcs) {
        for (double maximum : {1.0, 100.0, 1e7, 1e15, 1e30}) {
            for (int precision : {0, 6}) {
                RadialGauge gauge;
                gauge.setRange(0.0, maximum);
                gauge.setPrecision(precision);
                gauge.setStartAngle(arc.start);
                gauge.setSpanAngle(arc.span);
                gauge.setUnit(QStringLiteral("kWh/m3"));
                const int hint = gauge.minimumSizeHint().width();
                QVERIFY2(hint >= 90 && hint <= gauge.sizeHint().width(),
                         qPrintable(QStringLiteral("span %1, 0-%2, precision %3: %4").arg(arc.span).arg(maximum).arg(precision).arg(hint)));
            }
        }
    }
    // Both ends of a 270-degree scale have to fit around the display; on a full turn the first one is enough
    RadialGauge wide;
    configure(wide, GaugeConfig{300, 0.0, 100000.0, 0, -135.0, 270.0});
    wide.setUnit(QStringLiteral("RPM"));
    RadialGauge turn;
    configure(turn, GaugeConfig{300, 0.0, 100000.0, 0, 0.0, 360.0});
    turn.setUnit(QStringLiteral("RPM"));
    QVERIFY2(wide.minimumSizeHint().width() > turn.minimumSizeHint().width(),
             qPrintable(QStringLiteral("270 degrees: %1, 360 degrees: %2")
                            .arg(wide.minimumSizeHint().width()).arg(turn.minimumSizeHint().width())));
    QVERIFY(turn.minimumSizeHint().width() < turn.sizeHint().width());
}

void tst_RadialGauge::minimumSizeHintFollowsConfiguration_data()
{
    using Change = std::function<void(RadialGauge &)>;
    QTest::addColumn<Change>("change");
    QTest::addColumn<bool>("hintChanges");

    QTest::addRow("range") << Change([](RadialGauge &g) { g.setRange(0.0, 10000000.0); }) << true;
    QTest::addRow("maximum") << Change([](RadialGauge &g) { g.setMaximum(10000000.0); }) << true;
    QTest::addRow("precision") << Change([](RadialGauge &g) { g.setPrecision(6); }) << true;
    QTest::addRow("unit") << Change([](RadialGauge &g) { g.setUnit(QStringLiteral("kWh/m3 per hour")); }) << true;
    QTest::addRow("start angle") << Change([](RadialGauge &g) { g.setStartAngle(-90.0); }) << true;
    // #290: a span at which the arc decides the minimum, chosen through the test hook
    QTest::addRow("span angle") << Change([](RadialGauge &g) {
        const double span = spanThatDecidesTheMinimum();
        if (span == 0.0) qWarning("no span angle decides the minimum of the default gauge");
        g.setSpanAngle(span != 0.0 ? span : g.spanAngle());
    }) << true;
    QTest::addRow("major ticks") << Change([](RadialGauge &g) { g.setMajorTicks(4); }) << false;
    QTest::addRow("display hidden") << Change([](RadialGauge &g) { g.setDigitalDisplayVisible(false); }) << true;
    QTest::addRow("font") << Change([](RadialGauge &g) { g.setFont(FontTest::otherFont(g.font())); }) << false;
}

// #60(a): minimumSizeHint() is that of a new gauge with the same configuration after every setter it depends
// on, and the layout that holds the gauge sees it without being invalidated by hand (updateGeometry()).
void tst_RadialGauge::minimumSizeHintFollowsConfiguration()
{
    using Change = std::function<void(RadialGauge &)>;
    QFETCH(Change, change);
    QFETCH(bool, hintChanges);

    QWidget parent;
    auto *layout = new QVBoxLayout(&parent);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *gauge = new RadialGauge(&parent);
    gauge->setRange(0.0, 100.0);
    layout->addWidget(gauge);
    parent.show();
    QVERIFY(QTest::qWaitForWindowExposed(&parent));

    const int before = gauge->minimumSizeHint().width();
    QCOMPARE(layout->minimumSize().width(), before);

    change(*gauge);
    const int after = gauge->minimumSizeHint().width();

    RadialGauge fresh;
    fresh.setRange(0.0, 100.0);
    change(fresh);
    QCOMPARE(after, fresh.minimumSizeHint().width());
    if (hintChanges) {
        QVERIFY2(after != before, qPrintable(QStringLiteral("still %1").arg(after)));
    }
    QCOMPARE(layout->minimumSize().width(), after);
}

// #184: configurations for the checks of the text-metrics tables of minimumSizeHint(): ranges and precisions,
// the display and the unit, and fonts that differ from the application font in more than family, weight and
// style, at the same pixel size
static void addMinimumTableRows()
{
    using Setup = std::function<void(RadialGauge &)>;
    QTest::addColumn<Setup>("setup");
    const QFont app = QApplication::font();
    QTest::addRow("default") << Setup([](RadialGauge &) {});
    QTest::addRow("display hidden") << Setup([](RadialGauge &g) { g.setDigitalDisplayVisible(false); });
    QTest::addRow("no unit") << Setup([](RadialGauge &g) { g.setUnit(QString()); });
    QTest::addRow("0 to 1e4, precision 1, 20 ticks") << Setup([](RadialGauge &g) {
        g.setRange(0.0, 1e4);
        g.setPrecision(1);
        g.setMajorTicks(20);
    });
    QTest::addRow("0 to 1e12, precision 3, 20 ticks") << Setup([](RadialGauge &g) {
        g.setRange(0.0, 1e12);
        g.setPrecision(3);
        g.setMajorTicks(20);
    });
    QTest::addRow("-1e12 to 1e12, precision 0") << Setup([](RadialGauge &g) {
        g.setRange(-1e12, 1e12);
        g.setPrecision(0);
    });
    QTest::addRow("letter spacing") << Setup([app](RadialGauge &g) { g.setFont(TextMetricsTest::spacedFont(app)); });
    QTest::addRow("word spacing") << Setup([app](RadialGauge &g) {
        QFont f = app;
        f.setWordSpacing(6.0);
        g.setFont(f);
        g.setUnit(QStringLiteral("m3 per h"));
    });
    QTest::addRow("stretch") << Setup([app](RadialGauge &g) {
        QFont f = app;
        f.setStretch(QFont::ExtraExpanded);
        g.setFont(f);
    });
    QTest::addRow("capitals") << Setup([app](RadialGauge &g) {
        QFont f = app;
        f.setCapitalization(QFont::AllUppercase);
        g.setFont(f);
    });
    QTest::addRow("no kerning") << Setup([app](RadialGauge &g) {
        QFont f = app;
        f.setKerning(false);
        g.setFont(f);
    });
    QTest::addRow("other family, italic") << Setup([app](RadialGauge &g) { g.setFont(FontTest::otherFont(app)); });
    QTest::addRow("doubled font") << Setup([](RadialGauge &g) { g.setFont(FontTest::doubledFont()); });
    QTest::addRow("1.5x font") << Setup([](RadialGauge &g) { g.setFont(FontTest::scaledFont(1.5)); }); // #64
    QTest::addRow("0-8000 RPM, 2x font") << Setup([](RadialGauge &g) { // #64
        g.setRange(0.0, 8000.0);
        g.setPrecision(0);
        g.setUnit(QStringLiteral("RPM"));
        g.setFont(FontTest::doubledFont());
    });
    // Value texts (formatFixed() of the range ends) whose decimals decide the minimum
    QTest::addRow("precision 6") << Setup([](RadialGauge &g) { g.setPrecision(6); });
    // Long fractional labels at the ends, which decide the minimum (sideKeepsScaleEnds()): scaleLabelTexts() writes
    // 1000000.5 and 1000010.5 (every tick is a half, written exactly with 1 decimal)
    QTest::addRow("1000000.5 to 1000010.5, precision 1") << Setup([](RadialGauge &g) {
        g.setRange(1000000.5, 1000010.5);
        g.setPrecision(1);
    });
    // A font from tests/fonts, also where no font is installed. Taken out of the font database by the test function
    QTest::addRow("readout test font") << Setup([](RadialGauge &g) {
        QString error;
        g.setFont(readoutTestFont(&error));
        QVERIFY2(error.isEmpty(), qPrintable(error));
    });
}

void tst_RadialGauge::minimumWithTableEqualsReference_data()
{
    addMinimumTableRows();
}

// #184: minimumSizeHint() with its tables (each text measured once in the side search) is the same as the
// reference that measures every text at every side tried, as before the tables
void tst_RadialGauge::minimumWithTableEqualsReference()
{
    using Setup = std::function<void(RadialGauge &)>;
    using Access = internal::RadialGaugeTestAccess;
    QFETCH(Setup, setup);
    RadialGauge withTable;
    setup(withTable);
    RadialGauge reference;
    setup(reference);
    Access::setMinimumWithoutTable(reference, true);
    const QSize hint = withTable.minimumSizeHint();
    const QSize expected = reference.minimumSizeHint();
    // Out of the font database again before the checks: without installed fonts the test font (digits only) would
    // stay the only font of the application in the tests that follow
    QFontDatabase::removeAllApplicationFonts();
    QCOMPARE(hint, expected);
    // The table was used, and the reference did not use it
    QVERIFY(!Access::lastMinimumMeasures(withTable).at(0).empty());
    for (const auto &log : Access::lastMinimumMeasures(reference)) {
        QVERIFY(log.empty());
    }
}

void tst_RadialGauge::minimumMeasuresEachTextOnce_data()
{
    addMinimumTableRows();
}

// #184: one computation of minimumSizeHint() measures each text at each font size once, in each of its tables
// (labels and value; unit)
void tst_RadialGauge::minimumMeasuresEachTextOnce()
{
    using Setup = std::function<void(RadialGauge &)>;
    QFETCH(Setup, setup);
    RadialGauge gauge;
    setup(gauge);
    (void)gauge.minimumSizeHint();
    QFontDatabase::removeAllApplicationFonts(); // as in minimumWithTableEqualsReference()
    const auto logs = internal::RadialGaugeTestAccess::lastMinimumMeasures(gauge);
    QCOMPARE(logs.size(), size_t(2));
    QVERIFY(!logs[0].empty());
    QCOMPARE(logs[1].empty(), gauge.unit().isEmpty() || !gauge.digitalDisplayVisible());
    for (const auto &log : logs) {
        const QString repeated = TextMetricsTest::repeatedMeasure(log);
        QVERIFY2(repeated.isEmpty(), qPrintable(repeated));
    }
}

void tst_RadialGauge::minimumMeasuresTheLabelTexts_data()
{
    addMinimumTableRows();
}

// #184: the label texts, formatted once per computation, are those of the ticks: the texts measured as label
// boxes (boundingRect()) are exactly the major labels, scaleLabelTexts() of the major ticks (#208)
void tst_RadialGauge::minimumMeasuresTheLabelTexts()
{
    using Setup = std::function<void(RadialGauge &)>;
    QFETCH(Setup, setup);
    RadialGauge gauge;
    setup(gauge);
    (void)gauge.minimumSizeHint();
    QFontDatabase::removeAllApplicationFonts(); // as in minimumWithTableEqualsReference()
    const auto logs = internal::RadialGaugeTestAccess::lastMinimumMeasures(gauge);
    std::set<QString> measured;
    for (const auto &m : logs.at(0)) {
        if (m.kind == internal::TextMetricsTable::Kind::BoundingRect) {
            measured.insert(m.text);
        }
    }
    const QStringList texts = majorLabelTexts(gauge);
    const std::set<QString> expected(texts.cbegin(), texts.cend());
    const auto list = [](const std::set<QString> &texts) {
        return QStringList(texts.begin(), texts.end()).join(QStringLiteral(" | "));
    };
    QVERIFY2(measured == expected, qPrintable(QStringLiteral("measured: %1\nexpected: %2").arg(list(measured), list(expected))));
}

namespace {
// #274: the minimum of the reference (computed without the tables) with \a font
QSize referenceMinimum(const QFont &font)
{
    RadialGauge reference;
    reference.setFont(font);
    internal::RadialGaugeTestAccess::setMinimumWithoutTable(reference, true);
    return reference.minimumSizeHint();
}

// #274: a font with the pixel size of \a base and another family, for which the reference gives another minimum
// than with \a base: the first of DejaVu Serif, DejaVu Sans Mono, DejaVu Sans Condensed, Courier New, Courier, Times New
// Roman and Times, then of the other installed families, that is not a private family of the system, has Latin glyphs
// and is resolved to itself; last the test font of tests/fonts, loaded here, without the check of Latin glyphs.
// Without this choice the change of family can leave the minimum unchanged and the test checks nothing: with
// whole-pixel advances (FreeType with full hinting, the offscreen platform of the Windows job) the texts that set the
// minimum measure the same with the test font and with DejaVu Sans at 12 px, and the minimum stayed at 97
QFont familyWithAnotherMinimum(const QFont &base, QString *error)
{
    const QSize minimum = referenceMinimum(base);
    // The test font, known by the id of addApplicationFont(): exempt from the check of Latin glyphs (it has only the
    // readout characters), and last, so that it is taken only when no other family will do (no fonts installed)
    const int id = QFontDatabase::addApplicationFont(QStringLiteral(QIW_TEST_FONT_DIR "/QiwReadoutTest-Bold.ttf"));
    const QStringList testFamilies = id >= 0 ? QFontDatabase::applicationFontFamilies(id) : QStringList();
    if (testFamilies.isEmpty()) {
        *error = QStringLiteral("cannot load the test font of tests/fonts");
        return QFont();
    }
    QStringList families = {QStringLiteral("DejaVu Serif"),    QStringLiteral("DejaVu Sans Mono"),
                            QStringLiteral("DejaVu Sans Condensed"), QStringLiteral("Courier New"),
                            QStringLiteral("Courier"),         QStringLiteral("Times New Roman"),
                            QStringLiteral("Times")};
    for (const QString &family : QFontDatabase::families()) {
        if (!families.contains(family) && !testFamilies.contains(family)) families << family;
    }
    families << testFamilies;
    for (const QString &family : families) {
        const bool testFont = testFamilies.contains(family);
        // Not a private family of the system (".Apple Color Emoji UI" on macOS), and with Latin glyphs
        if (!testFont && (QFontDatabase::isPrivateFamily(family)
                          || !QFontDatabase::writingSystems(family).contains(QFontDatabase::Latin))) {
            continue;
        }
        QFont f = base;
        f.setFamily(family);
        if (testFont) f.setStyleStrategy(QFont::NoFontMerging); // as readoutTestFont()
        if (QFontInfo(f).family() == family && referenceMinimum(f) != minimum) return f;
    }
    *error = QStringLiteral("no family for which the minimum differs from %1x%2 with %3")
                 .arg(minimum.width()).arg(minimum.height()).arg(base.family());
    return QFont();
}
} // namespace

void tst_RadialGauge::minimumTableNotKeptAcrossComputations_data()
{
    // The same pixel size as the application font: only what the table must not keep changes
    QTest::addColumn<bool>("family");
    QTest::addRow("letter spacing") << false;
    QTest::addRow("family") << true;
}

// #184: the tables live for one computation. After a font change at the same pixel sizes, minimumSizeHint() is
// that of the reference with the new font, not one measured with the texts of the old font
void tst_RadialGauge::minimumTableNotKeptAcrossComputations()
{
    QFETCH(bool, family);
    // #290: the first minimum before the test font is loaded. Without installed fonts the application font falls back
    // to the test font once it is loaded, and a minimum decided by the digits of the labels is then that of the other
    // family as well
    RadialGauge gauge;
    const QSize first = gauge.minimumSizeHint();
    QFont other = TextMetricsTest::spacedFont(QApplication::font());
    if (family) {
        QString error;
        other = familyWithAnotherMinimum(QApplication::font(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        qInfo("other family: %s", qPrintable(QFontInfo(other).family()));
    }
    gauge.setFont(other);
    const QSize second = gauge.minimumSizeHint();
    RadialGauge reference;
    reference.setFont(other);
    internal::RadialGaugeTestAccess::setMinimumWithoutTable(reference, true);
    const QSize expected = reference.minimumSizeHint();
    // Out of the font database again before the checks: without installed fonts the test font (digits only) would
    // stay the only font of the application in the tests that follow
    QFontDatabase::removeAllApplicationFonts();
    QVERIFY2(expected != first, qPrintable(QStringLiteral("the font change leaves the minimum at %1: it checks nothing")
                                               .arg(first.width())));
    QCOMPARE(second, expected);
}

void tst_RadialGauge::displayNeverCutsALabel_data()
{
    QTest::addColumn<int>("side");
    addScaleColumns();
    for (int side : {90, 100, 120, 160, 200, 300}) {
        for (const ScaleArc arc : kScaleArcs) {
            for (const ScaleRange &r : kScaleRanges) {
                for (const char *unit : {"", "RPM"}) {
                    QTest::addRow("%d px, %g+%g, %s %s", side, arc.start, arc.span, r.name, unit)
                        << side << r.minimum << r.maximum << r.precision << arc.start << arc.span << QString::fromLatin1(unit);
                }
            }
        }
    }
}

// #43, #60(a): the value has precedence over the labels, but a label is never cut: with the display shown each
// one is either whole or not drawn at all, at every size, also below minimumSizeHint().
// #290: the labels and their state (drawn, or hidden by the display) come from the layout the gauge draws (test hook),
// and the ink of a label is told apart from that of the others. The CI probe of #290 (run 47645091768) measured two
// ways in which the test of the label boxes alone saw a cut that the gauge did not draw: (1) an antialiased pixel
// whose colour differs between two text colours by one step but whose magenta render is the background
// (Windows DPR 1, "100000" at 100 px; macOS DPR 2, "-1000" at 90 px): the hidden label left it "kept"; (2) the box
// of a label, 1 px wider than its text, held ink of the next labels (Windows DPR 1.25, "10" and "90" at 90 px), one
// hidden and one drawn. So a pixel is ink of a label only if its render differs from the gauge drawn without labels,
// and only if it lies within 2 logical px of that label's box and of no other
void tst_RadialGauge::displayNeverCutsALabel()
{
    QFETCH(int, side);
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, startAngle);
    QFETCH(double, spanAngle);
    QFETCH(QString, unit);

    RadialGauge gauge;
    configure(gauge, GaugeConfig{side, minimum, maximum, precision, startAngle, spanAngle});
    gauge.setUnit(unit);
    isolateReadout(gauge);
    gauge.setValue(minimum + 0.5 * (maximum - minimum));

    gauge.setDigitalDisplayVisible(false);
    gauge.setTextColor(QColor(0, 0, 0, 0));
    const QImage background = renderGauge(gauge);
    const LabelInkRender hidden = labelInk(gauge);
    const RadialGaugePrivate::ScaleLayout withoutDisplay = internal::RadialGaugeTestAccess::layout(gauge);
    gauge.setDigitalDisplayVisible(true);
    const LabelInkRender shown = labelInk(gauge);
    const RadialGaugePrivate::ScaleLayout layout = internal::RadialGaugeTestAccess::layout(gauge);
    // The display hides labels, it does not change which ones the scale draws
    QCOMPARE(layout.labels.drawn, withoutDisplay.labels.drawn);

    const double dpr = gauge.devicePixelRatioF();
    std::vector<QRectF> zones;
    for (const internal::LayoutRect &box : layout.labelRects) {
        zones.emplace_back((box.x - 2.0) * dpr, (box.y - 2.0) * dpr, (box.w + 4.0) * dpr, (box.h + 4.0) * dpr);
    }
    for (size_t slot = 0; slot < zones.size(); ++slot) {
        KeptInk ink;
        for (const QPoint &p : hidden.ink) {
            const QPointF centre = QPointF(p) + QPointF(0.5, 0.5);
            if (!zones[slot].contains(centre) || hidden.image.pixel(p) == background.pixel(p)) continue;
            bool other = false;
            for (size_t k = 0; k < zones.size() && !other; ++k) other = k != slot && zones[k].contains(centre);
            if (other) continue;
            ++ink.total;
            ink.kept += hidden.image.pixel(p) == shown.image.pixel(p) ? 1 : 0;
        }
        const bool hiddenByDisplay = std::find(layout.pod.hiddenLabels.begin(), layout.pod.hiddenLabels.end(),
                                               static_cast<int>(slot)) != layout.pod.hiddenLabels.end();
        QVERIFY2(ink.kept == 0 || ink.kept == ink.total,
                 qPrintable(QStringLiteral("label %1 (%2) cut: %3 of %4 pixels")
                                .arg(shownLabelText(layout, slot), hiddenByDisplay ? QStringLiteral("hidden")
                                                                                   : QStringLiteral("drawn"))
                                .arg(ink.kept).arg(ink.total)));
    }
}

// #60(a): the value is never below 7 pt: wherever it is drawn, its digits are as high as at 7 pt
void tst_RadialGauge::valueFontNeverBelow7pt()
{
    int checked = 0;
    for (int side : {90, 100, 110, 120, 140, 160}) {
        for (double maximum : {100.0, 8000.0, 100000.0}) {
            RadialGauge gauge;
            configure(gauge, GaugeConfig{side, 0.0, maximum, 0, -135.0, 270.0});
            gauge.setUnit(QString());
            const QRect ink = valueInkBox(gauge);
            if (ink.isEmpty()) {
                continue; // no room: left out, never smaller (see minimumSizeKeepsIndicatorAndEnds)
            }
            ++checked;
            QFont font = gauge.font();
            font.setPixelSize(internal::minimumReadoutPixelSize(gauge.logicalDpiY()));
            font.setBold(true);
            const QRect reference = LabelInk::inkBoxAlone(internal::formatFixed(maximum, 0), font, gauge.devicePixelRatioF());
            // The height of the ink can vary by 1 device px with the vertical sub-pixel position of the text
            QVERIFY2(ink.height() >= reference.height() - 1,
                     qPrintable(QStringLiteral("%1 px, 0-%2: ink %3 px high, %4 at 7 pt").arg(side).arg(maximum).arg(ink.height()).arg(reference.height())));
        }
    }
    QVERIFY(checked >= 6);
}

// #50: the digital display is laid out against the drawn labels only. On a 360-degree arc from
// -100000 to 100000 with 14 major ticks, every other label is drawn (0, 2, ..., 12; the last one
// lies on the first): the same labels as with 7 major ticks. The label under the pod (index 7, "0")
// is not drawn, so the pod and the value must be exactly those of the 7-tick gauge. (Before #64: 10 and 5 ticks.
// The labels now keep off the ticks, nearer the centre, and with 10 ticks all of them have room.) The selection
// depends on the size of the label font, which grows in steps with the side, and on the font: the gauges are compared
// at the first side from 300 px down to 200 px at which the 14-tick gauge draws every other label (test hook)
void tst_RadialGauge::digitalDisplayIgnoresUndrawnLabels()
{
    auto make = [](int majorTicks) {
        auto g = std::make_unique<RadialGauge>();
        configure(*g, GaugeConfig{300, -100000.0, 100000.0, 0, 0.0, 360.0});
        g->setMajorTicks(majorTicks);
        g->setUnit(QStringLiteral("RPM"));
        return g;
    };
    auto labelPixels = [](RadialGauge &g) {
        g.setDigitalDisplayVisible(false);
        g.setTextColor(Qt::white);
        const QImage white = renderGauge(g);
        g.setTextColor(Qt::red);
        const QImage red = renderGauge(g);
        g.setDigitalDisplayVisible(true);
        return differingPixels(white, red);
    };

    auto fourteen = make(14);
    auto seven = make(7);
    const std::vector<int> everyOther{0, 2, 4, 6, 8, 10, 12};
    int side = 300;
    while (side > 200 && internal::RadialGaugeTestAccess::layout(*fourteen).labels.drawn != everyOther) {
        --side;
        fourteen->resize(side, side);
    }
    QCOMPARE(internal::RadialGaugeTestAccess::layout(*fourteen).labels.drawn, everyOther);
    seven->resize(side, side);
    const QVector<QPoint> fourteenLabels = labelPixels(*fourteen);
    QVERIFY(fourteenLabels.size() > 100);
    QVERIFY2(fourteenLabels == labelPixels(*seven), "the 14-tick gauge does not draw the labels of the 7-tick gauge");

    const QRect fourteenValue = valueInkBox(*fourteen);
    const QRect sevenValue = valueInkBox(*seven);
    QVERIFY(!sevenValue.isEmpty());
    QVERIFY2(fourteenValue == sevenValue,
             qPrintable(QStringLiteral("value ink %1x%2 at (%3, %4) with 14 ticks, %5x%6 at (%7, %8) with 7")
                            .arg(fourteenValue.width()).arg(fourteenValue.height()).arg(fourteenValue.x()).arg(fourteenValue.y())
                            .arg(sevenValue.width()).arg(sevenValue.height()).arg(sevenValue.x()).arg(sevenValue.y())));
}

// #60(a): an out-of-range readout that does not fit is left out, the triangle staying, rather than drawn smaller:
// what remains is never lower than the triangle at 7 pt
void tst_RadialGauge::outOfRangeReadoutNeverBelow7pt()
{
    for (int side : {90, 100, 120, 160, 200}) {
        for (double maximum : {100.0, 8000.0, 100000.0}) {
            for (double factor : {1.5, 1000.0, 1.0e6}) {
                RadialGauge gauge;
                configure(gauge, GaugeConfig{side, 0.0, maximum, 0, -135.0, 270.0});
                gauge.setUnit(QString());
                isolateReadout(gauge);
                const QRect ink = boundingBox(readoutInkOf(gauge, maximum * factor));
                QFont font = gauge.font();
                font.setPixelSize(internal::minimumReadoutPixelSize(gauge.logicalDpiY()));
                font.setBold(true);
                const double triangle = QFontMetricsF(font).capHeight() * 0.9 * gauge.devicePixelRatioF();
                QVERIFY2(ink.height() >= std::floor(triangle) - 1,
                         qPrintable(QStringLiteral("%1 px, input %2: ink %3 px high, the triangle at 7 pt %4")
                                        .arg(side).arg(maximum * factor).arg(ink.height()).arg(triangle)));
            }
        }
    }
}

// #60(a): minimumSizeHint() makes room for the state indicator: with fonts so wide that "---" does not fit at
// 90 px, the indicator stays clear of the scale at the size it returns. The width of a stretched font depends on
// the platform, so several are tried: those that reach the ceiling say nothing, and at least one must not
void tst_RadialGauge::minimumSizeHintMakesRoomForAWideFont()
{
    int checked = 0;
    for (int stretch : {150, 200, 250, 300, 400}) {
        RadialGauge gauge;
        configure(gauge, GaugeConfig{300, 0.0, 100.0, 0, 0.0, 360.0});
        gauge.setUnit(QString());
        QFont wide = gauge.font();
        wide.setStretch(stretch);
        gauge.setFont(wide);

        const int hint = gauge.minimumSizeHint().width();
        if (hint <= 90 || hint >= gauge.sizeHint().width()) {
            continue;
        }
        ++checked;
        gauge.resize(hint, hint);
        gauge.setWarningThreshold(60.0);
        gauge.setErrorThreshold(80.0);
        gauge.setValue(0.0);
        const int covered = scalePixelsCovered(gauge);
        QVERIFY2(covered == 0, qPrintable(QStringLiteral("stretch %1: %2 scale pixels covered at %3 px").arg(stretch).arg(covered).arg(hint)));
        isolateReadout(gauge);
        QVERIFY(readoutInkOf(gauge, std::numeric_limits<double>::quiet_NaN()).size() >= 3);
    }
    QVERIFY2(checked > 0, "no stretched font gives a size between the floor and the ceiling");
}

// #51: the scale labels (digital display hidden) are drawn into the static cache with the widget font (family, style, spacing),
// not with the application font: a widget created with another font of the same size draws other
// text pixels. Before #51 the cached text used painter.font() (the application font on a pixmap)
void tst_RadialGauge::labelsFollowWidgetFont()
{
    auto make = [](const QFont *font) {
        auto g = std::make_unique<RadialGauge>();
        if (font) g->setFont(*font);
        g->setDigitalDisplayVisible(false);
        g->resize(300, 300);
        return g;
    };
    auto standard = make(nullptr);
    const QFont other = FontTest::otherFont(standard->font());
    auto changed = make(&other);
    const int pixels = FontTest::differingPixelCount(FontTest::render(*standard), FontTest::render(*changed));
    QVERIFY2(pixels > 100, qPrintable(QStringLiteral("only %1 pixels change with the widget font").arg(pixels)));
}

// #51: setFont() on a widget already painted refreshes its cached background: the next render is
// identical to that of a widget created with the new font. Before #51 the cache was invalidated only
// by the widget's own setters, resizeEvent() and (some widgets) PaletteChange, not by FontChange
void tst_RadialGauge::fontChangeRefreshesCache()
{
    auto make = [](const QFont *font) {
        auto g = std::make_unique<RadialGauge>();
        if (font) g->setFont(*font);
        g->resize(300, 300);
        return g;
    };
    // Shown widgets: grab() on a hidden one delivers a pending resize event, which refreshes the
    // cache by itself and hides the defect
    auto painted = make(nullptr);
    painted->show();
    QVERIFY(QTest::qWaitForWindowExposed(painted.get()));
    const QFont other = FontTest::otherFont(painted->font());
    const QImage before = FontTest::render(*painted);
    painted->setFont(other);
    QCoreApplication::processEvents();
    const QImage after = FontTest::render(*painted);
    // One window at a time: the active one has the focus (IndustrialKnob draws a focus ring)
    painted->hide();
    auto fresh = make(&other);
    fresh->show();
    QVERIFY(QTest::qWaitForWindowExposed(fresh.get()));
    const QImage expected = FontTest::render(*fresh);
    QVERIFY2(FontTest::differingPixelCount(before, expected) > 100, "the font change is not visible: the test checks nothing");
    const int stale = FontTest::differingPixelCount(after, expected);
    QVERIFY2(stale == 0, qPrintable(QStringLiteral("%1 pixels differ from a widget created with the new font").arg(stale)));
}

namespace {

// #290: the configurations of the pixel tests from the minimum up: the default gauge (0-100.0 bar) and 0-8000 RPM
struct ClearCase {
    const char *name;
    std::function<void(RadialGauge &)> configure;
};
const ClearCase kClearCases[] = {
    {"0-100.0 bar", [](RadialGauge &) {}},
    {"0-8000 RPM", [](RadialGauge &g) {
         g.setRange(0.0, 8000.0);
         g.setPrecision(0);
         g.setUnit(QStringLiteral("RPM"));
     }},
};

// #64: the rows of kClearCases, each with the widget font at 1, 1.5 and 2 times the application font
void addClearCaseRowsWithFonts()
{
    QTest::addColumn<int>("caseIndex");
    QTest::addColumn<double>("fontFactor");
    for (const double factor : {1.0, 1.5, 2.0}) {
        for (int i = 0; i < 2; ++i) {
            QTest::addRow("%s, %gx font", kClearCases[i].name, factor) << i << factor;
        }
    }
}

struct ClearCaseSizes {
    int hint{0};              // minimumSizeHint()
    int ceiling{0};           // sizeHint()
    bool lastRequired{false}; // The last label is drawn at sizeHint() (it does not lie on the first)
};

// #290: \a gauge configured as kClearCases[caseIndex], its minimum and preferred sides, and whether its last label
// is required (drawn at the preferred size, test hook)
ClearCaseSizes configureClearCase(RadialGauge &gauge, int caseIndex, double fontFactor = 1.0)
{
    kClearCases[caseIndex].configure(gauge);
    if (fontFactor != 1.0) gauge.setFont(FontTest::scaledFont(fontFactor)); // #64
    ClearCaseSizes out;
    out.hint = gauge.minimumSizeHint().width();
    out.ceiling = gauge.sizeHint().width();
    gauge.resize(out.ceiling, out.ceiling);
    const RadialGaugePrivate::ScaleLayout preferred = internal::RadialGaugeTestAccess::layout(gauge);
    out.lastRequired = std::find(preferred.labels.drawn.begin(), preferred.labels.drawn.end(), gauge.majorTicks())
                       != preferred.labels.drawn.end();
    return out;
}

// Ink of what a gauge draws, in device pixels, told apart by colour: each set holds the pixels that change when only
// its colours change. The needle is transparent, the thresholds above the range (the readout in readoutColor, the band
// in normalColor over the whole arc), the value at the maximum (the widest readout)
struct GaugeInk {
    QSize size;
    std::vector<char> labels;  // textColor: the scale labels
    std::vector<char> readout; // readoutColor: the value
    std::vector<char> scale;   // scaleColor, the zone colours and bezelColor: ticks, arc, unit, pod border, bezel, pivot
};

GaugeInk gaugeInk(RadialGauge &gauge)
{
    const double top = gauge.maximum() + 2.0 * (gauge.maximum() - gauge.minimum());
    gauge.setThresholdBandsVisible(true);
    gauge.setWarningThreshold(top);
    gauge.setErrorThreshold(top * 2.0 + 1.0);
    gauge.setNeedleColor(QColor(0, 0, 0, 0));
    gauge.setValue(gauge.maximum());
    const auto scaleColours = [&](bool second) {
        gauge.setScaleColor(second ? QColor(255, 120, 0) : QColor(1, 200, 255));
        gauge.setNormalColor(second ? QColor(0, 255, 120) : QColor(200, 1, 255));
        gauge.setWarningColor(second ? QColor(120, 0, 255) : QColor(255, 200, 1));
        gauge.setErrorColor(second ? QColor(255, 0, 120) : QColor(1, 255, 200));
        gauge.setBezelColor(second ? QColor(30, 200, 30) : QColor(200, 30, 30));
    };
    gauge.setTextColor(QColor(255, 255, 0));
    gauge.setReadoutColor(QColor(0, 255, 255));
    scaleColours(false);
    const QImage base = renderGauge(gauge);
    gauge.setTextColor(QColor(255, 0, 255));
    const QImage text = renderGauge(gauge);
    gauge.setTextColor(QColor(255, 255, 0));
    gauge.setReadoutColor(QColor(255, 128, 0));
    const QImage readout = renderGauge(gauge);
    gauge.setReadoutColor(QColor(0, 255, 255));
    scaleColours(true);
    const QImage scale = renderGauge(gauge);
    scaleColours(false);

    GaugeInk out;
    out.size = base.size();
    const size_t n = static_cast<size_t>(base.width()) * static_cast<size_t>(base.height());
    out.labels.assign(n, 0);
    out.readout.assign(n, 0);
    out.scale.assign(n, 0);
    for (int y = 0; y < base.height(); ++y) {
        const auto *b = reinterpret_cast<const QRgb *>(base.constScanLine(y));
        const auto *t = reinterpret_cast<const QRgb *>(text.constScanLine(y));
        const auto *r = reinterpret_cast<const QRgb *>(readout.constScanLine(y));
        const auto *c = reinterpret_cast<const QRgb *>(scale.constScanLine(y));
        for (int x = 0; x < base.width(); ++x) {
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(base.width()) + static_cast<size_t>(x);
            out.labels[i] = b[x] != t[x] ? 1 : 0;
            out.readout[i] = b[x] != r[x] ? 1 : 0;
            out.scale[i] = b[x] != c[x] ? 1 : 0;
        }
    }
    return out;
}

// The pixels of both sets, with the box around them (device px)
struct Shared {
    int count{0};
    QRect box;
};
Shared sharedPixels(const GaugeInk &ink, const std::vector<char> &a, const std::vector<char> &b)
{
    Shared out;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i] && b[i]) {
            ++out.count;
            const int w = ink.size.width();
            out.box |= QRect(static_cast<int>(i) % w, static_cast<int>(i) / w, 1, 1);
        }
    }
    return out;
}

QString describeShared(const char *what, const Shared &s)
{
    return QStringLiteral("%1: %2 device px, box %3,%4 %5x%6").arg(QLatin1String(what)).arg(s.count)
        .arg(s.box.x()).arg(s.box.y()).arg(s.box.width()).arg(s.box.height());
}

// Ink of \a set on the outermost device pixels of the render: clipped by the widget edge
int inkOnTheEdge(const GaugeInk &ink, const std::vector<char> &set)
{
    const int w = ink.size.width();
    const int h = ink.size.height();
    int n = 0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if ((x == 0 || y == 0 || x == w - 1 || y == h - 1) && set[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)]) ++n;
        }
    }
    return n;
}

int inkCount(const std::vector<char> &set)
{
    return static_cast<int>(std::count(set.begin(), set.end(), 1));
}

} // namespace

void tst_RadialGauge::scaleLabelsKeepOffTheScale_data()
{
    addScaleColumns();
    for (const ScaleArc arc : kScaleArcs) {
        for (const ScaleRange &r : kScaleRanges) {
            QTest::addRow("%g+%g, %s", arc.start, arc.span, r.name)
                << r.minimum << r.maximum << r.precision << arc.start << arc.span << QString();
        }
    }
}

// #290 (exists on main, with the application font): from minimumSizeHint() up, no scale label is drawn on the ticks or
// on the arc. The label pixels (textColor) and the scale pixels (scaleColor and the zone colours) of the same render
// share none. Display hidden: the labels are placed whatever the display does
void tst_RadialGauge::scaleLabelsKeepOffTheScale()
{
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, startAngle);
    QFETCH(double, spanAngle);
    RadialGauge gauge;
    configure(gauge, GaugeConfig{300, minimum, maximum, precision, startAngle, spanAngle});
    gauge.setUnit(QString());
    const int hint = gauge.minimumSizeHint().width();
    gauge.setDigitalDisplayVisible(false);
    for (int side : {hint, hint + 1, hint + 2, hint + 5, hint + 10, hint + 20, hint + 40, 220, 300, 400}) {
        if (side < hint) continue;
        gauge.resize(side, side);
        const GaugeInk ink = gaugeInk(gauge);
        QVERIFY2(inkCount(ink.labels) > 20, qPrintable(QStringLiteral("side %1: no labels drawn").arg(side)));
        const Shared onScale = sharedPixels(ink, ink.labels, ink.scale);
        QVERIFY2(onScale.count == 0, qPrintable(QStringLiteral("side %1 (minimum %2, DPR %3): ").arg(side).arg(hint)
                                                    .arg(gauge.devicePixelRatioF())
                                                + describeShared("labels on the scale", onScale)));
    }
}

void tst_RadialGauge::textsKeepClearFromTheMinimumUp_data()
{
    addClearCaseRowsWithFonts();
}

// #290, #64: from minimumSizeHint() up, with the application font and with fonts 1.5 and 2 times larger, the texts keep
// clear:
// no scale label on the ticks, the arc, the unit, the pod border, the pivot or the value; the value inside its pod, off
// the scale and the unit; no label or value on the edge of the widget; both ends of the scale drawn (#60, through the
// test hook). At every side from the minimum to 15 px above it, then every 20 px up to 400 px; and where the widget is
// wide and low: at the height of the minimum, every third width up to sizeHint()
void tst_RadialGauge::textsKeepClearFromTheMinimumUp()
{
    QFETCH(int, caseIndex);
    QFETCH(double, fontFactor);
    RadialGauge gauge;
    const ClearCaseSizes c = configureClearCase(gauge, caseIndex, fontFactor);
    const int hint = c.hint;
    const int ceiling = c.ceiling;
    const bool lastRequired = c.lastRequired;
    std::vector<QSize> sizes;
    for (int side = hint; side <= hint + 15; ++side) sizes.emplace_back(side, side);
    for (int side = hint + 20; side <= 400; side += 20) sizes.emplace_back(side, side);
    for (int width = hint + 3; width <= ceiling; width += 3) sizes.emplace_back(width, hint);
    for (const QSize &size : sizes) {
        gauge.resize(size);
        const QString where = QStringLiteral("%1x%2 (minimum %3, DPR %4): ").arg(size.width()).arg(size.height()).arg(hint)
                                  .arg(gauge.devicePixelRatioF());
        const RadialGaugePrivate::ScaleLayout layout = internal::RadialGaugeTestAccess::layout(gauge);
        if (hint < ceiling) {
            QVERIFY2(layoutKeepsTheEnds(layout, gauge.majorTicks(), lastRequired, true),
                     qPrintable(where + QStringLiteral("an end of the scale is not drawn")));
        }
        const GaugeInk ink = gaugeInk(gauge);
        QVERIFY2(inkCount(ink.labels) > 20 && inkCount(ink.readout) > 20,
                 qPrintable(where + QStringLiteral("%1 label and %2 value pixels").arg(inkCount(ink.labels)).arg(inkCount(ink.readout))));
        const Shared labelsOnScale = sharedPixels(ink, ink.labels, ink.scale);
        QVERIFY2(labelsOnScale.count == 0, qPrintable(where + describeShared("labels on the scale, unit or pod border", labelsOnScale)));
        const Shared labelsOnValue = sharedPixels(ink, ink.labels, ink.readout);
        QVERIFY2(labelsOnValue.count == 0, qPrintable(where + describeShared("labels on the value", labelsOnValue)));
        const Shared valueOnScale = sharedPixels(ink, ink.readout, ink.scale);
        QVERIFY2(valueOnScale.count == 0, qPrintable(where + describeShared("value on the scale, unit or pod border", valueOnScale)));
        const int onEdge = inkOnTheEdge(ink, ink.labels) + inkOnTheEdge(ink, ink.readout);
        QVERIFY2(onEdge == 0, qPrintable(where + QStringLiteral("%1 text pixels on the edge of the widget").arg(onEdge)));
    }
}

void tst_RadialGauge::scaleLabelsKeepOffTheTicks_data()
{
    addScaleRowsWithFonts({1.0, 2.0});
}

// #290: the box of every label drawn (test hook), from minimumSizeHint() up (every side to sizeHint(), then every
// 10 px up to 400 px), has its farthest corner podLabelMargin() inside the circle of the inner end of the major ticks
// with their round cap, computed here from the dial geometry. Unlike the pixels of scaleLabelsKeepOffTheScale, it
// holds where no font is installed and the glyphs are drawn as boxes. #64: also with a font 2 times larger
void tst_RadialGauge::scaleLabelsKeepOffTheTicks()
{
    checkShownLabelsFromTheMinimumUp([](int side, int hint, const RadialGaugePrivate::ScaleLayout &layout, size_t slot) {
        const double radius = side * 0.5 - 4.0;
        const double arcRadius = radius * 0.82;
        const double tickOuter = arcRadius - std::max(3.0, radius * 0.055) * 0.6;
        const double majorTickInner = tickOuter - radius * 0.09;
        const double clear = majorTickInner - std::max(1.8, radius * 0.022) * 0.5 - std::max(2.0, radius * 0.02);
        const double centre = side * 0.5;
        const internal::LayoutRect &box = layout.labelRects[slot];
        const double dx = std::max(std::abs(box.x - centre), std::abs(box.right() - centre));
        const double dy = std::max(std::abs(box.y - centre), std::abs(box.bottom() - centre));
        const double corner = std::hypot(dx, dy);
        QVERIFY2(corner <= clear + 1e-9,
                 qPrintable(QStringLiteral("side %1 (minimum %2): label \"%3\" has a corner %4 px from the centre, the "
                                           "ticks with the gap begin at %5 px")
                                .arg(side).arg(hint).arg(shownLabelText(layout, slot)).arg(corner).arg(clear)));
    });
}

void tst_RadialGauge::scaleLabelsKeepOffThePivot_data()
{
    addScaleRowsWithFonts({1.0, 1.5, 2.0});
}

// #290: once the labels move inward to keep off the ticks, a label could reach the pivot cap, which paintEvent() draws
// over it. From minimumSizeHint() up (every side to sizeHint(), then every 10 px up to 400 px), the box of every label
// drawn (test hook) keeps podLabelMargin() from the pivot: a circle of max(4 px, 0.11 r), with half of its 1.2 px pen.
// The pixels of the pivot are checked by scaleLabelsKeepOffTheScale (bezelColor). #64: also with fonts 1.5 and 2 times
// larger, whose larger labels come nearer the centre
void tst_RadialGauge::scaleLabelsKeepOffThePivot()
{
    checkShownLabelsFromTheMinimumUp([](int side, int hint, const RadialGaugePrivate::ScaleLayout &layout, size_t slot) {
        const double radius = side * 0.5 - 4.0;
        const double keepOut = std::max(4.0, radius * 0.11) + 0.6 + std::max(2.0, radius * 0.02);
        const double centre = side * 0.5;
        const internal::LayoutRect &box = layout.labelRects[slot];
        const double dx = std::max({box.x - centre, 0.0, centre - box.right()});
        const double dy = std::max({box.y - centre, 0.0, centre - box.bottom()});
        const double distance = std::hypot(dx, dy);
        QVERIFY2(distance >= keepOut - 1e-9,
                 qPrintable(QStringLiteral("side %1 (minimum %2): label \"%3\" %4 px from the centre, the pivot with its "
                                           "margin reaches %5 px")
                                .arg(side).arg(hint).arg(shownLabelText(layout, slot)).arg(distance).arg(keepOut)));
    });
}

void tst_RadialGauge::minimumIsWhereThePaintedEndsStart_data()
{
    addClearCaseRowsWithFonts();
}

// #60, #290: minimumSizeHint() is the smallest side from which, at every side up to sizeHint(), the layout the gauge
// draws (test hook) keeps both ends of the scale and the display clear of the scale; one pixel below it, the layout does
// not (unless the minimum is the 90 px floor). The layout drawn, not the one of the search: the search must make room
// for the labels where the gauge places them (#290). #64: with the application font and with fonts 1.5 and 2 times larger,
// whose larger labels the search must take where the gauge draws them; the minimum can then be smaller than with the
// application font (decision of the maintainer, option (a))
void tst_RadialGauge::minimumIsWhereThePaintedEndsStart()
{
    QFETCH(int, caseIndex);
    QFETCH(double, fontFactor);
    RadialGauge gauge;
    const ClearCaseSizes c = configureClearCase(gauge, caseIndex, fontFactor);
    const int hint = c.hint;
    const int ceiling = c.ceiling;
    const bool lastRequired = c.lastRequired;
    QVERIFY2(hint < ceiling, qPrintable(QStringLiteral("minimum %1, sizeHint() %2").arg(hint).arg(ceiling)));
    for (int side = hint; side <= ceiling; ++side) {
        gauge.resize(side, side);
        QVERIFY2(layoutKeepsTheEnds(internal::RadialGaugeTestAccess::layout(gauge), gauge.majorTicks(), lastRequired, true),
                 qPrintable(QStringLiteral("side %1 (minimum %2): an end of the scale is not drawn, or the display "
                                           "reaches the scale").arg(side).arg(hint)));
    }
    if (hint > 90) {
        gauge.resize(hint - 1, hint - 1);
        QVERIFY2(!layoutKeepsTheEnds(internal::RadialGaugeTestAccess::layout(gauge), gauge.majorTicks(), lastRequired, true),
                 qPrintable(QStringLiteral("side %1 keeps both ends too: the minimum %2 is not the smallest").arg(hint - 1).arg(hint)));
    }
}

namespace {

using Access = internal::RadialGaugeTestAccess;

// #64: two gauges of the same configuration, the second with the application font \a factor times larger
struct FontPair {
    RadialGauge one;
    RadialGauge larger;
    void resize(int side)
    {
        one.resize(side, side);
        larger.resize(side, side);
    }
};

void configureFontPair(FontPair &pair, double factor, const std::function<void(RadialGauge &)> &setup)
{
    setup(pair.one);
    setup(pair.larger);
    pair.larger.setFont(FontTest::scaledFont(factor));
}

// The sides from sizeHint() up to 400 px: every side up to 10 px above it, then every 10 px
std::vector<int> sidesFromThePreferredUp(const RadialGauge &gauge)
{
    std::vector<int> sides;
    const int ceiling = gauge.sizeHint().width();
    for (int side = ceiling; side < ceiling + 10; ++side) sides.push_back(side);
    for (int side = ceiling + 10; side <= 400; side += 10) sides.push_back(side);
    return sides;
}

} // namespace

void tst_RadialGauge::textSizeFollowsTheWidgetFont_data()
{
    QTest::addColumn<int>("caseIndex");
    for (int i = 0; i < 2; ++i) {
        QTest::addRow("%s", kClearCases[i].name) << i;
    }
}

// #64: rule (b) of #51, criterion of the maintainer for the gauges of the pixel tests (0-100.0 bar, 0-8000 RPM). From
// sizeHint() up to 400 px, with the application font 2 times larger, against the same gauge with the application font
// at the same side: the label pixel size (test hook) is never smaller, and larger at some side; where the font has the
// glyphs of the labels, the tallest label glyph (textColor, display shown) is at least 1.25 times as tall at every side.
// Where it has not, Qt draws boxes whose height does not follow the text, and only the layout is checked (option (i))
void tst_RadialGauge::textSizeFollowsTheWidgetFont()
{
    QFETCH(int, caseIndex);
    FontPair pair;
    configureFontPair(pair, 2.0, kClearCases[caseIndex].configure);
    const bool glyphs = FontTest::glyphsInFont(pair.larger.font(), majorLabelTexts(pair.larger));
    bool grows = false;
    for (const int side : sidesFromThePreferredUp(pair.one)) {
        pair.resize(side);
        const int base = Access::layout(pair.one).labelFont.pixelSize();
        const int grown = Access::layout(pair.larger).labelFont.pixelSize();
        const QString where = QStringLiteral("side %1 (DPR %2): labels %3 px, %4 px with the 2x font")
                                  .arg(side).arg(pair.one.devicePixelRatioF()).arg(base).arg(grown);
        QVERIFY2(grown >= base, qPrintable(where));
        grows = grows || grown > base;
        if (glyphs) {
            const int tallest = FontTest::textGlyphHeight(pair.one);
            const int tallestGrown = FontTest::textGlyphHeight(pair.larger);
            QVERIFY2(tallest > 0 && tallestGrown >= 1.25 * tallest,
                     qPrintable(where + QStringLiteral(", tallest glyph %1 / %2 device px").arg(tallest).arg(tallestGrown)));
        }
    }
    QVERIFY2(grows, "the labels are nowhere larger with the 2x font");
}

// #64: the value follows the widget font, within its pod: no growth is required at a given size (the pod, which the
// labels leave, limits it), but a short readout ("100", 0-100 at precision 0) has the room to grow. From sizeHint() up
// to 400 px, with the application font 1.5 and 2 times larger, against the application font at the same side: the value
// is shown, its pixel size (test hook) never smaller and larger at some side
void tst_RadialGauge::valueFollowsTheWidgetFont()
{
    for (const double factor : {1.5, 2.0}) {
        FontPair pair;
        configureFontPair(pair, factor, [](RadialGauge &g) {
            g.setPrecision(0);
            g.setUnit(QStringLiteral("RPM"));
        });
        bool grows = false;
        for (const int side : sidesFromThePreferredUp(pair.one)) {
            pair.resize(side);
            const RadialGaugePrivate::ScaleLayout one = Access::layout(pair.one);
            const RadialGaugePrivate::ScaleLayout larger = Access::layout(pair.larger);
            const QString where = QStringLiteral("%1x font, side %2: value %3 px, %4 px with the larger font")
                                      .arg(factor).arg(side).arg(one.pod.valueFontPx).arg(larger.pod.valueFontPx);
            QVERIFY2(one.pod.showValue && larger.pod.showValue, qPrintable(where));
            QVERIFY2(larger.pod.valueFontPx >= one.pod.valueFontPx, qPrintable(where));
            grows = grows || larger.pod.valueFontPx > one.pod.valueFontPx;
        }
        QVERIFY2(grows, qPrintable(QStringLiteral("the value is nowhere larger with the %1x font").arg(factor)));
    }
}

void tst_RadialGauge::labelsGrowWhereTheLargerUnitHasNoRoom_data()
{
    QTest::addColumn<QString>("unit");
    QTest::addRow("kWh/m3") << QStringLiteral("kWh/m3");
    QTest::addRow("kWh/m3 per hour") << QStringLiteral("kWh/m3 per hour");
}

// #64: a unit that, at the size of the larger font, would leave the value or the ends less room than with the
// application font stays at its size of the application font, and the labels still grow. Long units, with the
// application font 1.5 times larger, from sizeHint() up to 400 px: the labels never smaller and larger at some side,
// the unit never smaller. With fonts, the longer unit has no room at 1.5x; without fonts (glyphs drawn as boxes), the
// shorter one
void tst_RadialGauge::labelsGrowWhereTheLargerUnitHasNoRoom()
{
    QFETCH(QString, unit);
    FontPair pair;
    configureFontPair(pair, 1.5, [unit](RadialGauge &g) { g.setUnit(unit); });
    bool grows = false;
    for (const int side : sidesFromThePreferredUp(pair.one)) {
        pair.resize(side);
        const RadialGaugePrivate::ScaleLayout one = Access::layout(pair.one);
        const RadialGaugePrivate::ScaleLayout larger = Access::layout(pair.larger);
        const QString where = QStringLiteral("side %1: labels %2 / %3 px, unit %4 / %5 px with the font at 1x / 1.5x")
                                  .arg(side).arg(one.labelFont.pixelSize()).arg(larger.labelFont.pixelSize())
                                  .arg(one.unitFont.pixelSize()).arg(larger.unitFont.pixelSize());
        QVERIFY2(larger.labelFont.pixelSize() >= one.labelFont.pixelSize(), qPrintable(where));
        QVERIFY2(larger.unitFont.pixelSize() >= one.unitFont.pixelSize(), qPrintable(where));
        grows = grows || larger.labelFont.pixelSize() > one.labelFont.pixelSize();
    }
    QVERIFY2(grows, "the labels are nowhere larger with the 1.5x font");
}

void tst_RadialGauge::textsNeverSmallerWithALargerFont_data()
{
    addScaleRowsWithFonts({1.5, 2.0});
}

// #64: a larger widget font never makes a text smaller (decision of the maintainer). For each scale, with the
// application font 1.5 and 2 times larger, from the minimumSizeHint() of that gauge up (every side to 9 px above it,
// then every 10 px up to 400 px), against the same gauge with the application font at the same side (test hook): the
// scale labels are never smaller; a value shown with the application font is shown and never smaller; a unit shown with
// it is shown and never smaller
void tst_RadialGauge::textsNeverSmallerWithALargerFont()
{
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, startAngle);
    QFETCH(double, spanAngle);
    QFETCH(QString, unit);
    QFETCH(double, fontFactor);
    FontPair pair;
    configureFontPair(pair, fontFactor, [&](RadialGauge &g) {
        configure(g, GaugeConfig{300, minimum, maximum, precision, startAngle, spanAngle});
        g.setUnit(unit);
    });
    const int hint = pair.larger.minimumSizeHint().width();
    for (int side = hint; side <= 400; side += side < hint + 9 ? 1 : 10) {
        pair.resize(side);
        const RadialGaugePrivate::ScaleLayout one = Access::layout(pair.one);
        const RadialGaugePrivate::ScaleLayout larger = Access::layout(pair.larger);
        const QString where = QStringLiteral("side %1 (minimum %2): labels %3 / %4 px, value %5 / %6 px (%7 / %8), unit "
                                             "%9 / %10 px (%11 / %12) with the font at 1x / larger")
                                  .arg(side).arg(hint).arg(one.labelFont.pixelSize()).arg(larger.labelFont.pixelSize())
                                  .arg(one.pod.valueFontPx).arg(larger.pod.valueFontPx)
                                  .arg(one.pod.showValue ? "shown" : "hidden").arg(larger.pod.showValue ? "shown" : "hidden")
                                  .arg(one.unitFont.pixelSize()).arg(larger.unitFont.pixelSize())
                                  .arg(one.pod.showUnit ? "shown" : "hidden").arg(larger.pod.showUnit ? "shown" : "hidden");
        QVERIFY2(larger.labelFont.pixelSize() >= one.labelFont.pixelSize(), qPrintable(where));
        if (one.pod.showValue) {
            QVERIFY2(larger.pod.showValue && larger.pod.valueFontPx >= one.pod.valueFontPx, qPrintable(where));
        }
        if (!unit.isEmpty() && one.pod.showUnit) {
            QVERIFY2(larger.pod.showUnit && larger.unitFont.pixelSize() >= one.unitFont.pixelSize(), qPrintable(where));
        }
    }
}

void tst_RadialGauge::minimumIsWhereThePaintedEndsStartOnEveryScale_data()
{
    addScaleRowsWithFonts({1.5, 2.0});
}

// #64: minimumIsWhereThePaintedEndsStart for every scale of the tests, with the application font 1.5 and 2 times
// larger: from minimumSizeHint() to sizeHint() (every side to 9 px above the minimum, then every 5 px, and sizeHint())
// the layout drawn keeps both ends of the scale, the display off the scale and the labels off the pivot (#290), as the
// search requires; one pixel below the minimum it does not (unless the minimum is the 90 px floor). Where sizeHint()
// does not keep them either, the minimum is sizeHint()
void tst_RadialGauge::minimumIsWhereThePaintedEndsStartOnEveryScale()
{
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, startAngle);
    QFETCH(double, spanAngle);
    QFETCH(QString, unit);
    QFETCH(double, fontFactor);
    RadialGauge gauge;
    configure(gauge, GaugeConfig{300, minimum, maximum, precision, startAngle, spanAngle});
    gauge.setUnit(unit);
    gauge.setFont(FontTest::scaledFont(fontFactor));
    const int hint = gauge.minimumSizeHint().width();
    const int ceiling = gauge.sizeHint().width();
    gauge.resize(ceiling, ceiling);
    const RadialGaugePrivate::ScaleLayout preferred = Access::layout(gauge);
    const bool lastRequired = std::find(preferred.labels.drawn.begin(), preferred.labels.drawn.end(), gauge.majorTicks())
                              != preferred.labels.drawn.end();
    std::vector<int> sides;
    for (int side = hint; side < ceiling; side += side < hint + 9 ? 1 : 5) sides.push_back(side);
    sides.push_back(ceiling);
    const auto keeps = [&](int side) {
        gauge.resize(side, side);
        const RadialGaugePrivate::ScaleLayout layout = Access::layout(gauge);
        return layoutKeepsTheEnds(layout, gauge.majorTicks(), lastRequired, true) && layoutKeepsOffThePivot(layout, side);
    };
    if (!keeps(ceiling)) {
        // Not even sizeHint() keeps them (long labels where no font is installed): the search returns sizeHint()
        QCOMPARE(hint, ceiling);
        return;
    }
    for (const int side : sides) {
        QVERIFY2(keeps(side), qPrintable(QStringLiteral("side %1 (minimum %2): an end of the scale is not drawn, the "
                                                        "display reaches the scale or a label the pivot").arg(side).arg(hint)));
    }
    if (hint > 90) {
        QVERIFY2(!keeps(hint - 1), qPrintable(QStringLiteral("side %1 keeps both ends and the pivot clear too: the "
                                                             "minimum %2 is not the smallest").arg(hint - 1).arg(hint)));
    }
}

// #227, #64: the gauge sizes its texts by the ratio of its font to the application font at its own logical DPI
static std::vector<FontDpi::Case<RadialGauge>> fontDpiCases()
{
    return {
        {"default", QSize(300, 300), [](RadialGauge &g) { g.setValue(42.0); }},
        {"0-8000 RPM", QSize(220, 220),
         [](RadialGauge &g) {
             g.setRange(0.0, 8000.0);
             g.setPrecision(0);
             g.setUnit(QStringLiteral("RPM"));
             g.setValue(2400.0);
         }},
    };
}

void tst_RadialGauge::applicationFontAtAnotherDpi_data()
{
    FontDpi::addScreens();
}

void tst_RadialGauge::applicationFontAtAnotherDpi()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    FontDpi::checkApplicationFontAtDpi(fontDpiCases(), dpr, dpi);
}

void tst_RadialGauge::widgetFontAcrossADpiChange_data()
{
    QTest::addColumn<double>("dpr");
    QTest::addColumn<int>("dpi");
    QTest::addColumn<double>("factor"); // 0: FontTest::otherFont(), else the application font that many times larger
    for (const double factor : {0.0, 2.0}) {
        const char *font = factor == 0.0 ? "other font" : "2x font";
        QTest::addRow("DPI 120, %s", font) << 1.0 << 120 << factor;
        QTest::addRow("DPI 144, %s", font) << 1.0 << 144 << factor;
        QTest::addRow("DPR 1.5, DPI 144, %s", font) << 1.5 << 144 << factor;
    }
}

void tst_RadialGauge::widgetFontAcrossADpiChange()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    QFETCH(double, factor);
    const QFont font = factor == 0.0 ? FontTest::otherFont(QApplication::font()) : FontTest::scaledFont(factor);
    FontDpi::checkWidgetFontAcrossDpiChange(fontDpiCases(), dpr, dpi, &font);
}

// #151: a NaN input is shown as invalid, never as the last value: no needle, readout "---"
void tst_RadialGauge::nanHidesNeedleAndShowsDashes()
{
    RadialGauge gauge;
    prepareForReadout(gauge);
    gauge.setValue(50.0);
    const QRect box = displayBox(gauge);
    QVERIFY(!box.isEmpty());

    const QImage valid = renderGauge(gauge);
    QVERIFY(!needlePixels(valid).isEmpty());

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QVERIFY2(std::isnan(gauge.value()), qPrintable(QStringLiteral("value() = %1").arg(gauge.value())));

    const QImage invalid = renderGauge(gauge);
    QCOMPARE(needlePixels(invalid).size(), 0);
    // "---" (ReadoutTest::dashesError()), where the held "50.0" gives four ink groups
    const QVector<InkGroup> held = readoutInkGroups(valid, box);
    QVERIFY2(held.size() == 4, qPrintable(QStringLiteral("%1 ink groups for \"50.0\"").arg(held.size())));
    const QString dashes = dashesError(readoutInkGroups(invalid, box));
    QVERIFY2(dashes.isEmpty(), qPrintable(dashes));

    // Without the digital display the needle is hidden too
    gauge.setDigitalDisplayVisible(false);
    QCOMPARE(needlePixels(renderGauge(gauge)).size(), 0);
}

// #151: entering the invalid state emits valueChanged(NaN) once; a repeated NaN emits nothing
void tst_RadialGauge::nanEmitsValueChangedOnce()
{
    RadialGauge gauge;
    gauge.setValue(50.0);
    QSignalSpy spy(&gauge, &RadialGauge::valueChanged);

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QCOMPARE(spy.count(), 1);
    QVERIFY(std::isnan(spy.at(0).at(0).toDouble()));

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QCOMPARE(spy.count(), 1);

    gauge.setValue(50.0);
    QCOMPARE(spy.count(), 2);
    QCOMPARE(spy.at(1).at(0).toDouble(), 50.0);
}

// #151: a finite value above the range keeps the needle at the stop, but the readout is not the
// one of the maximum itself: it shows the true value
void tst_RadialGauge::outOfRangeReadoutShowsTheTrueValue()
{
    RadialGauge gauge;
    prepareForReadout(gauge);
    gauge.setValue(100.0);
    const QRect box = displayBox(gauge);
    const QImage atMaximum = renderGauge(gauge);

    gauge.setValue(150.0);
    QCOMPARE(gauge.value(), 100.0);
    const QImage above = renderGauge(gauge);
    QCOMPARE(TextInk::sorted(needlePixelsOutside(above, box)), TextInk::sorted(needlePixelsOutside(atMaximum, box)));
    QVERIFY2(above.copy(box) != atMaximum.copy(box), "the readout of 150 equals the readout of the maximum");

    gauge.setValue(0.0);
    const QImage atMinimum = renderGauge(gauge);
    gauge.setValue(-20.0);
    QCOMPARE(gauge.value(), 0.0);
    const QImage below = renderGauge(gauge);
    QCOMPARE(TextInk::sorted(needlePixelsOutside(below, box)), TextInk::sorted(needlePixelsOutside(atMinimum, box)));
    QVERIFY2(below.copy(box) != atMinimum.copy(box), "the readout of -20 equals the readout of the minimum");
}

// #151: +Inf / -Inf keep the needle at the stop, and the readout is not the one of the bound
void tst_RadialGauge::infiniteReadoutDiffersFromTheBound()
{
    RadialGauge gauge;
    prepareForReadout(gauge);
    gauge.setValue(100.0);
    const QRect box = displayBox(gauge);
    const QImage atMaximum = renderGauge(gauge);

    gauge.setValue(std::numeric_limits<double>::infinity());
    QCOMPARE(gauge.value(), 100.0);
    const QImage plusInf = renderGauge(gauge);
    QCOMPARE(TextInk::sorted(needlePixelsOutside(plusInf, box)), TextInk::sorted(needlePixelsOutside(atMaximum, box)));
    QVERIFY2(plusInf.copy(box) != atMaximum.copy(box), "the readout of +Inf equals the readout of the maximum");

    gauge.setValue(0.0);
    const QImage atMinimum = renderGauge(gauge);
    gauge.setValue(-std::numeric_limits<double>::infinity());
    QCOMPARE(gauge.value(), 0.0);
    const QImage minusInf = renderGauge(gauge);
    QCOMPARE(TextInk::sorted(needlePixelsOutside(minusInf, box)), TextInk::sorted(needlePixelsOutside(atMinimum, box)));
    QVERIFY2(minusInf.copy(box) != atMinimum.copy(box), "the readout of -Inf equals the readout of the minimum");
}

// #151: a range change classifies the last input again instead of keeping the clamped value
void tst_RadialGauge::rangeChangeReclassifiesTheLastInput()
{
    RadialGauge gauge;
    gauge.setRange(0.0, 100.0);
    gauge.setValue(150.0);
    QCOMPARE(gauge.value(), 100.0);

    gauge.setRange(0.0, 200.0);
    QCOMPARE(gauge.value(), 150.0);

    gauge.setRange(0.0, 120.0);
    QCOMPARE(gauge.value(), 120.0);

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    gauge.setRange(0.0, 300.0);
    QVERIFY(std::isnan(gauge.value()));
}

void tst_RadialGauge::valueStateAndRawValue()
{
    ValueStateTest::checkStateAndRawValue<RadialGauge>();
}

void tst_RadialGauge::valueStateSignalOrder()
{
    ValueStateTest::checkSignalOrder<RadialGauge>();
}

// #151: the zones of an invalid input are unknown, so the zone signals keep their last state
void tst_RadialGauge::invalidInputKeepsZoneSignals()
{
    RadialGauge gauge;
    gauge.setRange(0.0, 100.0);
    gauge.setWarningThreshold(70.0);
    gauge.setErrorThreshold(85.0);
    QSignalSpy warning(&gauge, &RadialGauge::warningExceeded);
    QSignalSpy error(&gauge, &RadialGauge::errorExceeded);

    gauge.setValue(90.0);
    QCOMPARE(error.count(), 1);
    QCOMPARE(error.at(0).at(0).toBool(), true);

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QCOMPARE(error.count(), 1);
    QCOMPARE(warning.count(), 0);

    gauge.setValue(50.0);
    QCOMPARE(error.count(), 2);
    QCOMPARE(error.at(1).at(0).toBool(), false);
}

void tst_RadialGauge::readoutTextOfEveryState()
{
    using IS = internal::InputState;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    QCOMPARE(internal::gaugeReadoutText(IS::Valid, 42.31, 0.0, 100.0, 1), QStringLiteral("42.3"));
    QCOMPARE(internal::gaugeReadoutText(IS::Overrange, 8350.0, 0.0, 8000.0, 0), QStringLiteral("8350"));
    QCOMPARE(internal::gaugeReadoutText(IS::Underrange, -12.5, 0.0, 100.0, 1), QStringLiteral("-12.5"));
    QCOMPARE(internal::gaugeReadoutText(IS::Overrange, inf, 0.0, 8000.0, 0), QStringLiteral(">8000"));
    QCOMPARE(internal::gaugeReadoutText(IS::Underrange, -inf, -20.0, 80.0, 2), QStringLiteral("<-20.00"));
    QCOMPARE(internal::gaugeReadoutText(IS::Invalid, nan, 0.0, 100.0, 1), QStringLiteral("---"));
    QCOMPARE(internal::gaugeReadoutText(IS::Valid, -0.04, -1.0, 1.0, 1), QStringLiteral("0.0"));
}

// #151: the out-of-range readout carries a triangle, so the state is not told by colour alone: one more ink
// group than the same text read as a valid value, pointing up above the range and down below it
void tst_RadialGauge::outOfRangeMarkIsAShape()
{
    checkOutOfRangeMark(nullptr);
}

// #151: the mark is a painted shape, so a widget font without the triangle characters still shows it
void tst_RadialGauge::outOfRangeMarkWithoutTheGlyphInTheFont()
{
    QString error;
    const QFont font = readoutTestFont(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QFontMetricsF fm(font);
    QVERIFY2(!fm.inFontUcs4(0x25B2) && !fm.inFontUcs4(0x25BC), "the test font has a triangle glyph");
    for (const QChar c : QStringLiteral("0123456789.-<>")) {
        QVERIFY2(fm.inFontUcs4(c.unicode()), qPrintable(QStringLiteral("the test font has no glyph for '%1'").arg(c)));
    }
    qInfo("test font: %s", qPrintable(QFontInfo(font).family()));
    checkOutOfRangeMark(&font);
}

// #151: an out-of-range value wider than the pod's valid values is drawn smaller, inside the pod
void tst_RadialGauge::longOutOfRangeReadoutStaysInThePod()
{
    RadialGauge gauge;
    prepareForReadout(gauge);
    gauge.setValue(50.0);
    const QRect box = displayBox(gauge);

    gauge.setValue(123456789.0);
    QCOMPARE(gauge.valueState(), ValueState::Overrange);
    gauge.setDigitalDisplayVisible(false);
    const QImage without = renderGauge(gauge);
    gauge.setDigitalDisplayVisible(true);
    const QImage with = renderGauge(gauge);
    QVector<QPoint> display = differingPixels(without, with);
    // The needle at the stop crosses the pod; its blended edge pixels are not the readout
    display.erase(std::remove_if(display.begin(), display.end(),
                                 [&](const QPoint &p) { return isNeedlePixel(with.pixel(p)); }),
                  display.end());
    const QRect drawn = boundingBox(display);
    QVERIFY2(box.contains(drawn),
             qPrintable(QStringLiteral("readout box %1,%2 %3x%4 outside the pod %5,%6 %7x%8")
                            .arg(drawn.x()).arg(drawn.y()).arg(drawn.width()).arg(drawn.height())
                            .arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height())));
}

// #151: the unit label stays on the dial for an invalid input, drawn as for a valid value
void tst_RadialGauge::unitShownForAnInvalidInput()
{
    QString error;
    const QFont font = readoutTestFont(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const auto make = [&font](RadialGauge &g, const QString &unit, double value) {
        prepareForReadout(g);
        g.setFont(font);
        g.setUnit(unit);
        g.setValue(value);
    };
    // The unit label: the pixels that the unit changes on a valid gauge (value 0, needle away from the label)
    RadialGauge validUnit;
    make(validUnit, QStringLiteral("88"), 0.0);
    RadialGauge validPlain;
    make(validPlain, QString(), 0.0);
    const QImage withUnit = renderGauge(validUnit);
    // The readout box of the gauge without a unit (with one, displayBox() also holds the unit label, which is
    // drawn only with the display)
    const QRect box = displayBox(validPlain);
    const QVector<QPoint> label = differingPixels(withUnit, renderGauge(validPlain));

    RadialGauge invalidUnit;
    make(invalidUnit, QStringLiteral("88"), std::numeric_limits<double>::quiet_NaN());
    const QImage invalid = renderGauge(invalidUnit);
    int outside = 0;
    int different = 0;
    for (const QPoint &p : label) {
        if (box.contains(p) || isNeedlePixel(withUnit.pixel(p))) {
            continue;
        }
        ++outside;
        different += invalid.pixel(p) != withUnit.pixel(p) ? 1 : 0;
    }
    QVERIFY2(outside > 0, "no unit label outside the display");
    QVERIFY2(different == 0,
             qPrintable(QStringLiteral("%1 of the %2 unit label pixels differ for an invalid input").arg(different).arg(outside)));
}

// #151: before the first setValue() there is no input to classify: the initial value follows the range, as
// before #151, so that configuring a range that does not hold it shows the minimum, not an out-of-range readout
void tst_RadialGauge::initialValueFollowsTheRange()
{
    RadialGauge fresh;
    fresh.resize(QSize(240, 240));
    QSignalSpy states(&fresh, &RadialGauge::valueStateChanged);
    fresh.setRange(10.0, 100.0);
    QCOMPARE(fresh.valueState(), ValueState::Valid);
    QCOMPARE(fresh.value(), 10.0);
    QCOMPARE(fresh.rawValue(), 10.0);
    QCOMPARE(states.count(), 0);

    // Drawn as the minimum given as an input
    RadialGauge given;
    given.resize(QSize(240, 240));
    given.setRange(10.0, 100.0);
    given.setValue(10.0);
    QVERIFY(renderGauge(fresh) == renderGauge(given));

    fresh.setRange(-50.0, -10.0);
    QCOMPARE(fresh.valueState(), ValueState::Valid);
    QCOMPARE(fresh.value(), -10.0);
    QCOMPARE(states.count(), 0);

    // An input given with setValue() is classified, even if it is the initial value
    RadialGauge explicitZero;
    explicitZero.setValue(0.0);
    explicitZero.setRange(10.0, 100.0);
    QCOMPARE(explicitZero.valueState(), ValueState::Underrange);
    QCOMPARE(explicitZero.rawValue(), 0.0);
    QCOMPARE(explicitZero.value(), 10.0);
}

void tst_RadialGauge::screenChangeOfAVisibleRadialGauge_data()
{
    ScreenChange::addScreens();
}

// #177: a window moved to a screen of another DPR or logical DPI. From its next repaint the RadialGauge draws and
// sizes itself as a new one on that screen, and the layout that holds it gets the new minimum, once
void tst_RadialGauge::screenChangeOfAVisibleRadialGauge()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    const std::vector<std::pair<const char *, std::function<void(RadialGauge &)>>> configurations = {
        {"default", [](RadialGauge &) {}},
        {"0-8000 RPM", [](RadialGauge &g) { g.setRange(0.0, 8000.0); g.setUnit(QStringLiteral("RPM")); }},
        {"0-100000 RPM", [](RadialGauge &g) { g.setRange(0.0, 100000.0); g.setUnit(QStringLiteral("RPM")); }},
    };
    int changed = 0;
    for (const auto &configuration : configurations) {
        bool minimumChanged = false;
        ScreenChange::checkScreenChange<RadialGauge>(configuration.second, dpr, dpi, &minimumChanged);
        if (QTest::currentTestFailed()) {
            qWarning("configuration: %s", configuration.first);
            return;
        }
        changed += minimumChanged ? 1 : 0;
    }
    if (dpi != 96) {
        QVERIFY2(changed > 0, "the minimum is the same on both screens for every configuration");
    }
}

void tst_RadialGauge::scaleLabelsFollowThePrecision_data()
{
    ScaleLabelCases::addRows();
}

// #208: the scale labels have the decimals of the precision, as few as write every tick exactly, more only to keep
// adjacent labels distinct. The texts minimumSizeHint() measures as label boxes, which paintEvent() draws (#184)
void tst_RadialGauge::scaleLabelsFollowThePrecision()
{
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, majorTicks);
    QFETCH(int, precision);
    QFETCH(QStringList, expected);
    RadialGauge gauge;
    gauge.setRange(minimum, maximum);
    gauge.setMajorTicks(majorTicks);
    gauge.setPrecision(precision);
    (void)gauge.minimumSizeHint();
    const auto logs = internal::RadialGaugeTestAccess::lastMinimumMeasures(gauge);
    QVERIFY(!logs.empty());
    std::set<QString> measured;
    for (const auto &m : logs.at(0)) {
        if (m.kind == internal::TextMetricsTable::Kind::BoundingRect) measured.insert(m.text);
    }
    const std::set<QString> labels(expected.cbegin(), expected.cend());
    QCOMPARE(QStringList(measured.cbegin(), measured.cend()), QStringList(labels.cbegin(), labels.cend()));
}

// #204 item 4: setMinimum() and setMaximum() give the same range in either order: a bound past the other moves it,
// keeping the span, with the effects of setRange(); a range that is not finite or has lost its span is ignored
void tst_RadialGauge::rangeOrder_data()
{
    RangeOrderTest::addRows();
}

void tst_RadialGauge::rangeOrder()
{
    const auto make = [] {
        auto w = std::make_unique<RadialGauge>();
        w->setRange(0, 100);
        w->setValue(50);
        return w;
    };
    RangeOrderTest::check<RadialGauge>(make, RangeOrderTest::Accessors<RadialGauge>{&RadialGauge::setMinimum, &RadialGauge::setMaximum, &RadialGauge::setRange, &RadialGauge::minimum, &RadialGauge::maximum, "rangeChanged"});
}

QTEST_MAIN(tst_RadialGauge)
#include "tst_RadialGauge.moc"


