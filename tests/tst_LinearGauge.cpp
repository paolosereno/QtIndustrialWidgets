// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include <QtTest/QtTest>
#include <QtWidgets/QApplication>
#include <QtIndustrialWidgets/LinearGauge.h>

#include "ScaleLabelCases.h"
#include "FontDpiTestUtils.h"
#include "FontTestUtils.h"
#include "PrecisionTestUtils.h"
#include "HatchTestUtils.h"
#include "ReadoutTestUtils.h"
#include "ScreenChangeTestUtils.h"
#include "ValueStateTestUtils.h"

#include <memory>
#include <QtGui/QFontInfo>
#include <QtGui/QFontMetricsF>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>
#include <QtTest/QSignalSpy>

#include "internal/FontScale.h"
#include "internal/LinearGaugeScale.h"
#include "internal/LinearGaugeTestAccess.h"
#include "internal/NumberFormat.h"
#include "RangeOrderTestUtils.h"

#include <algorithm>

#include <cmath>
#include <functional>
#include <limits>

using namespace QtIndustrialWidgets;
using HatchTest::hatchError;
using HatchTest::isHatchPixel;
using namespace ReadoutTest;

class tst_LinearGauge : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void applicationFontAtAnotherDpi_data();
    void applicationFontAtAnotherDpi();
    void widgetFontAcrossADpiChange_data();
    void widgetFontAcrossADpiChange();
    void labelPixelSizeRule();
    void fontScaleFromEffectiveSize();
    void fontScaleAtTheWidgetDpi_data();
    void fontScaleAtTheWidgetDpi();
    void sizeHintShowsEveryOtherLabel();
    void textFollowsWidgetFontSize();
    void fontChangeRefreshesCache();
    void labelsFollowWidgetFont();
    void initTestCase();
    void defaultValues();
    void rangeAndClamping();
    void orientationSwitching();
    void thermometerMode();
    void signalEmission();
    void setRangeEmitsValueChangedOnlyWhenTheValueChanges();
    void negativePrecisionAtZeroChangesNothing();
    void renderOffscreen();
    void extremeResizeNoCrash();
    void nanAndInfinityResilience();
    void scaleLabelLayout_data();
    void scaleLabelLayout();
    void scaleLabelLayoutNonFinite();
    void scaleLabelMinGap();
    void scaleLabelsReadable_data();
    void scaleLabelsReadable();
    void scaleLabelsFollowThePrecision_data();
    void scaleLabelsFollowThePrecision();
    void verticalEndLabelsCentredOnTicks_data();
    void verticalEndLabelsCentredOnTicks();
    void verticalScaleRoom();
    void verticalLabelLayout();
    void verticalLabelsKeepTheMinimumGap_data();
    void verticalLabelsKeepTheMinimumGap();
    void verticalEndLabelStopsAtTheDisplay_data();
    void verticalEndLabelStopsAtTheDisplay();
    void nanHidesLiquidAndShowsHatch_data();
    void nanHidesLiquidAndShowsHatch();
    void hatchVisibleAtSmallSizes_data();
    void hatchVisibleAtSmallSizes();
    void nanReadoutShowsDashes_data();
    void nanReadoutShowsDashes();
    void nanEmitsValueChangedOnce();
    void outOfRangeReadoutShowsTheTrueValue_data();
    void outOfRangeReadoutShowsTheTrueValue();
    void infiniteReadoutDiffersFromTheBound_data();
    void infiniteReadoutDiffersFromTheBound();
    void rangeChangeReclassifiesTheLastInput();
    void outOfRangeMarkIsAShape_data();
    void outOfRangeMarkIsAShape();
    void valueStateAndRawValue();
    void valueStateSignalOrder();
    void longOutOfRangeReadoutStaysInThePod_data();
    void longOutOfRangeReadoutStaysInThePod();
    void unitShownForAnInvalidInput();
    void initialValueFollowsTheRange();
    void rangeOrder_data();
    void rangeOrder();
};

namespace {

constexpr QRgb kLabelColor = 0xffff00ff; // magenta: used by nothing else in the gauge
constexpr QRgb kTickColor = 0xff0000ff;  // pure blue major ticks

bool isLabelPixel(QRgb p)
{
    // Anti-aliased magenta on the dark casing: red and blue well above green
    return qRed(p) >= 120 && qBlue(p) >= 120 && qGreen(p) * 2 <= qRed(p) && qGreen(p) * 2 <= qBlue(p);
}

bool isTickPixel(QRgb p)
{
    return qBlue(p) >= 200 && qRed(p) <= 60 && qGreen(p) <= 60;
}

struct Run {
    double start; // logical px along the scan axis
    double end;
};

// Runs of image columns (horizontal) or rows (vertical) that contain a pixel matching \a pred,
// merging runs closer than \a mergeGap logical px (a negative value merges nothing)
template <typename Pred>
QVector<Run> runsAlong(const QImage &img, Qt::Orientation axis, double mergeGap, Pred pred)
{
    const double dpr = img.devicePixelRatio();
    const int len = axis == Qt::Horizontal ? img.width() : img.height();
    const int across = axis == Qt::Horizontal ? img.height() : img.width();
    QVector<Run> runs;
    int runStart = -1;
    for (int a = 0; a <= len; ++a) {
        bool hit = false;
        for (int b = 0; a < len && b < across && !hit; ++b) {
            hit = pred(axis == Qt::Horizontal ? img.pixel(a, b) : img.pixel(b, a));
        }
        if (hit && runStart < 0) {
            runStart = a;
        } else if (!hit && runStart >= 0) {
            const Run run{runStart / dpr, a / dpr};
            if (!runs.isEmpty() && run.start - runs.last().end <= mergeGap) {
                runs.last().end = run.end;
            } else {
                runs.append(run);
            }
            runStart = -1;
        }
    }
    return runs;
}

// Most frequent non-label colour around the label pixels: the background the labels are drawn on
QRgb labelBackground(const QImage &img)
{
    QRect box;
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            if (isLabelPixel(img.pixel(x, y))) {
                box |= QRect(x, y, 1, 1);
            }
        }
    }
    QHash<QRgb, int> count;
    for (int y = box.top(); y <= box.bottom(); ++y) {
        for (int x = box.left(); x <= box.right(); ++x) {
            const QRgb p = img.pixel(x, y);
            if (!isLabelPixel(p)) {
                ++count[p];
            }
        }
    }
    QRgb best = qRgb(0, 0, 0);
    int bestCount = -1;
    for (auto it = count.cbegin(); it != count.cend(); ++it) {
        if (it.value() > bestCount) {
            bestCount = it.value();
            best = it.key();
        }
    }
    return best;
}

// One label rendered alone, with the gauge's label font, at the same DPR and on the same background
struct LabelInk {
    double minLength{1e9};   // length of its pixels along the scale axis (smallest over the phases)
    double maxLength{0.0};   // largest over the phases
    double maxInnerGap{0.0}; // largest space between glyphs of the label along the axis
};

LabelInk referenceInk(const QString &text, const QFont &font, Qt::Orientation axis, qreal dpr, QRgb background)
{
    // Glyph edges fall differently with the sub-pixel position (e.g. CoreText on macOS), so the
    // label is rendered at four sub-pixel phases along the axis
    LabelInk ink;
    const QFontMetricsF fm(font);
    const QSize logical = (fm.boundingRect(text).size() + QSizeF(8, 8)).toSize();
    for (int phase = 0; phase < 4; ++phase) {
        QImage img(logical * dpr, QImage::Format_ARGB32_Premultiplied);
        img.setDevicePixelRatio(dpr);
        img.fill(QColor::fromRgb(background));
        {
            QPainter p(&img);
            p.setRenderHint(QPainter::TextAntialiasing, true);
            p.setFont(font);
            p.setPen(QColor::fromRgb(kLabelColor));
            const double shift = phase * 0.25 / dpr; // a quarter device pixel per phase
            const QPointF offset = axis == Qt::Horizontal ? QPointF(shift, 0.0) : QPointF(0.0, shift);
            p.drawText(QRectF(offset, QSizeF(logical) - QSizeF(1.0, 1.0)), Qt::AlignCenter, text);
        }
        const QVector<Run> glyphs = runsAlong(img, axis, -1.0, isLabelPixel);
        if (glyphs.isEmpty()) {
            continue;
        }
        const double length = glyphs.last().end - glyphs.first().start;
        ink.minLength = std::min(ink.minLength, length);
        ink.maxLength = std::max(ink.maxLength, length);
        for (int i = 1; i < glyphs.size(); ++i) {
            ink.maxInnerGap = std::max(ink.maxInnerGap, glyphs[i].start - glyphs[i - 1].end);
        }
    }
    return ink;
}

// Groups pixel runs into labels: runs separated by at most \a maxInnerGap belong to one label
QVector<Run> groupIntoLabels(const QVector<Run> &runs, double maxInnerGap)
{
    QVector<Run> labels;
    for (const Run &r : runs) {
        if (!labels.isEmpty() && r.start - labels.last().end <= maxInnerGap) {
            labels.last().end = r.end;
        } else {
            labels.append(r);
        }
    }
    return labels;
}

// The rasterization margin of the widgets (docs/widgets.md; kRasterMargin of Compass, #226): 1 logical px allowed
// between the drawn ink of a text and its measured box
constexpr double kRasterMargin = 1.0;

// #274: the ink of each scale label, from the labels the gauge drew (LinearGaugeTestAccess): every run of label pixels
// goes to the label whose laid-out box it overlaps, or else to the nearest box. A run that overlaps the boxes of two
// labels is ink of both, merged: \a error names it. The labels come in increasing coordinate order. Grouping by the
// gaps of a reference image was not reliable: on the Windows job (FreeType, full hinting) the same text drawn alone
// came out 1 px different from one process to another, so that the inner gap of "100" on the widget (2 px) was
// wider than the reference (1 px) and the label was split in two
QVector<Run> labelsOfLayout(const QVector<Run> &runs, const std::vector<internal::LinearGaugeTestAccess::DrawnScaleLabel> &drawn,
                            QString *error)
{
    std::vector<internal::ScaleLabelSlot> laidOut;
    for (const auto &label : drawn) laidOut.push_back(label.slot);
    std::sort(laidOut.begin(), laidOut.end(),
              [](const internal::ScaleLabelSlot &a, const internal::ScaleLabelSlot &b) { return a.start < b.start; });
    QVector<Run> labels(static_cast<int>(laidOut.size()), Run{1e9, -1e9});
    for (const Run &r : runs) {
        std::vector<size_t> overlapped;
        for (size_t i = 0; i < laidOut.size(); ++i) {
            if (r.start < laidOut[i].end && r.end > laidOut[i].start) overlapped.push_back(i);
        }
        if (overlapped.size() > 1) {
            *error = QStringLiteral("ink run %1-%2 overlaps the boxes of the labels %3 and %4: labels merged")
                         .arg(r.start, 0, 'f', 1).arg(r.end, 0, 'f', 1).arg(laidOut[overlapped[0]].index)
                         .arg(laidOut[overlapped[1]].index);
            return {};
        }
        size_t own = overlapped.empty() ? 0 : overlapped.front();
        if (overlapped.empty()) {
            double nearest = 1e9;
            for (size_t i = 0; i < laidOut.size(); ++i) {
                const double distance = std::max(laidOut[i].start - r.end, r.start - laidOut[i].end);
                if (distance < nearest) {
                    nearest = distance;
                    own = i;
                }
            }
        }
        Run &label = labels[static_cast<int>(own)];
        label.start = std::min(label.start, r.start);
        label.end = std::max(label.end, r.end);
    }
    for (int i = 0; i < labels.size(); ++i) {
        if (labels[i].end < labels[i].start) {
            *error = QStringLiteral("label %1 laid out at %2-%3 but no ink").arg(laidOut[static_cast<size_t>(i)].index)
                         .arg(laidOut[static_cast<size_t>(i)].start, 0, 'f', 1)
                         .arg(laidOut[static_cast<size_t>(i)].end, 0, 'f', 1);
            return {};
        }
    }
    return labels;
}

// #208: the major labels of a gauge 0..maximum, as LinearGauge writes them (the decimals of the whole scale)
QStringList majorLabelTexts(double maximum, int majorTicks, int precision)
{
    std::vector<double> values;
    for (int i = 0; i <= majorTicks; ++i) values.push_back(0.0 + static_cast<double>(i) / majorTicks * maximum);
    return internal::scaleLabelTexts(values, precision);
}

// Offset of a label from a tick along a vertical scale, in pixels towards the top
double offsetFromTick(const Run &tick, const Run &label)
{
    return (tick.start + tick.end) * 0.5 - (label.start + label.end) * 0.5;
}

double offsetFromNearestTick(const Run &label, const QVector<Run> &ticks)
{
    double best = std::numeric_limits<double>::infinity();
    for (const Run &t : ticks) {
        if (std::abs(offsetFromTick(t, label)) < std::abs(best)) {
            best = offsetFromTick(t, label);
        }
    }
    return best;
}

// Label font and layout of a vertical gauge, from the helpers the widget uses
struct VerticalLabels {
    QFont font;
    internal::VerticalScaleRoom room;
    double scaleLength{0.0};
    double minGap{0.0};
    std::vector<internal::VerticalLabelMetrics> metrics;
    internal::ScaleLabelLayout layout;
};

VerticalLabels verticalLabels(const LinearGauge &gauge, double maximum, int precision)
{
    const QStringList texts = majorLabelTexts(maximum, gauge.majorTicks(), precision);
    auto fontAt = [&](int px) {
        QFont f = gauge.font();
        f.setPixelSize(px);
        f.setBold(true);
        return f;
    };
    auto metricsAt = [&](int px) {
        const QFontMetricsF m(fontAt(px));
        std::vector<internal::VerticalLabelMetrics> labels;
        for (int i = 0; i < texts.size(); ++i) {
            const bool end = i == 0 || i == texts.size() - 1;
            const internal::TextInk ink = end ? internal::measureTextInk(texts.at(i), fontAt(px), gauge.devicePixelRatioF())
                                              : internal::TextInk{};
            labels.push_back(internal::verticalLabelMetrics(m.height(), m.ascent(), ink.top, ink.bottom));
        }
        return labels;
    };
    auto minGapAt = [&](int px) { return internal::scaleLabelMinGap(QFontMetricsF(fontAt(px)).height()); };

    VerticalLabels out;
    out.scaleLength = internal::linearGaugeScaleLength(true, gauge.width(), gauge.height(), gauge.isThermometerMode(),
                                                       gauge.digitalDisplayVisible());
    out.room = internal::linearGaugeVerticalRoom(gauge.width(), gauge.height(), gauge.isThermometerMode(),
                                                 gauge.digitalDisplayVisible());
    const double scale = internal::fontScale(gauge.font(), QApplication::font(), &gauge);
    const int px = internal::chooseVerticalLabelPixelSize(
        internal::scalePixelSize(internal::linearGaugeBaseLabelPixelSize(true, gauge.height()), scale),
        internal::scalePixelSize(8, scale), out.scaleLength, out.room, metricsAt, minGapAt);
    out.font = fontAt(px);
    out.minGap = minGapAt(px);
    out.metrics = metricsAt(px);
    out.layout = internal::layoutVerticalScaleLabels(out.metrics, out.scaleLength, out.minGap, out.room);
    return out;
}

// #151 ------------------------------------------------------------------------------------------------------

// The gauge rendered at the screen device pixel ratio (QT_SCALE_FACTOR in ctest)
QImage renderGauge(LinearGauge &gauge)
{
    return gauge.grab().toImage().convertToFormat(QImage::Format_ARGB32);
}

// A gauge whose liquid and hatch can be told apart in a render: the liquid is pure blue (its gradient stops
// are lighter and darker shades of it) and the scale colour, used by the hatch of an invalid input, pure green.
// The digital display is hidden, since its readout is drawn in the liquid colour
void prepareForTube(LinearGauge &gauge, Qt::Orientation orientation, bool thermometer, const QSize &size)
{
    gauge.setDigitalDisplayVisible(false);
    gauge.setOrientation(orientation);
    gauge.setThermometerMode(thermometer);
    gauge.setRange(0.0, 100.0);
    gauge.setDynamicLiquidColor(false);
    gauge.setLiquidColor(QColor(0, 0, 255));
    gauge.setScaleColor(QColor(0, 255, 0));
    gauge.resize(size);
}

bool isLiquidPixel(QRgb p)
{
    return qBlue(p) > 150 && qBlue(p) - qRed(p) > 80 && qBlue(p) - qGreen(p) > 80;
}


template <typename Pred>
QVector<QPoint> pixelsWhere(const QImage &image, Pred pred)
{
    QVector<QPoint> out;
    for (int y = 0; y < image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (pred(line[x])) {
                out.push_back(QPoint(x, y));
            }
        }
    }
    return out;
}

// The inside of the tube (and bulb): the liquid pixels of a full gauge
QVector<QPoint> liquidArea(LinearGauge &gauge)
{
    const double held = gauge.value();
    gauge.setValue(gauge.maximum());
    const QVector<QPoint> area = pixelsWhere(renderGauge(gauge), isLiquidPixel);
    gauge.setValue(held);
    return area;
}

void addTubeLayouts()
{
    QTest::addColumn<Qt::Orientation>("orientation");
    QTest::addColumn<bool>("thermometer");
    QTest::addColumn<QSize>("size");
    QTest::newRow("vertical-thermometer") << Qt::Vertical << true << QSize(120, 320);
    QTest::newRow("vertical-bar") << Qt::Vertical << false << QSize(120, 320);
    QTest::newRow("horizontal-thermometer") << Qt::Horizontal << true << QSize(420, 110);
    QTest::newRow("horizontal-bar") << Qt::Horizontal << false << QSize(420, 110);
}

// A gauge whose readout can be read in a render: drawn in the near-white liquid colour (dynamic colour off),
// in the test font, without a unit
void prepareForReadout(LinearGauge &gauge, Qt::Orientation orientation, const QFont &font)
{
    const bool vertical = orientation == Qt::Vertical;
    gauge.setOrientation(orientation);
    gauge.setThermometerMode(vertical);
    gauge.setRange(0.0, 100.0);
    gauge.setUnit(QString());
    gauge.setDynamicLiquidColor(false);
    gauge.setLiquidColor(QColor(250, 250, 250));
    gauge.setFont(font);
    gauge.resize(vertical ? QSize(120, 320) : QSize(420, 110));
}

// The test font at twice the size of the application font: the readout (12 px at the application font) is
// drawn at 24 px, so that its dashes are wide enough to be measured at DPR 1
QFont largeReadoutFont(const QFont &testFont)
{
    QFont f = FontTest::doubledFont();
    f.setFamily(testFont.family());
    f.setStyleStrategy(QFont::NoFontMerging);
    return f;
}

// Device-pixel box of the digital display
QRect podBox(LinearGauge &gauge, const QImage &image)
{
    const internal::GaugeRect pod =
        internal::linearGaugeDisplayRect(gauge.orientation() == Qt::Vertical, gauge.width(), gauge.height());
    const double dpr = image.devicePixelRatio();
    return QRectF(pod.x * dpr, pod.y * dpr, pod.w * dpr, pod.h * dpr).toAlignedRect() & image.rect();
}

// Pixels outside \a box that differ between two renders of the same size
int differingPixelsOutside(const QImage &a, const QImage &b, const QRect &box)
{
    int n = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            n += (!box.contains(x, y) && a.pixel(x, y) != b.pixel(x, y)) ? 1 : 0;
        }
    }
    return n;
}

void addReadoutLayouts()
{
    QTest::addColumn<Qt::Orientation>("orientation");
    QTest::newRow("vertical") << Qt::Vertical;
    QTest::newRow("horizontal") << Qt::Horizontal;
}

} // namespace

void tst_LinearGauge::initTestCase()
{
    // QIW_TEST_FONT=<family> runs the suite with another application font, to check the
    // pixel tests against font metrics other than the platform default
    const QString family = qEnvironmentVariable("QIW_TEST_FONT");
    if (!family.isEmpty()) {
        QApplication::setFont(QFont(family));
        qInfo("Application font: %s", qPrintable(QFontInfo(QApplication::font()).family()));
    }
}

void tst_LinearGauge::defaultValues()
{
    LinearGauge gauge;
    QCOMPARE(gauge.minimum(), 0.0);
    QCOMPARE(gauge.maximum(), 100.0);
    QCOMPARE(gauge.value(), 0.0);
    QCOMPARE(gauge.orientation(), Qt::Vertical);
}

void tst_LinearGauge::rangeAndClamping()
{
    LinearGauge gauge;
    gauge.setRange(-20.0, 80.0);
    QCOMPARE(gauge.minimum(), -20.0);
    QCOMPARE(gauge.maximum(), 80.0);

    // Below min
    gauge.setValue(-50.0);
    QCOMPARE(gauge.value(), -20.0);

    // Above max
    gauge.setValue(120.0);
    QCOMPARE(gauge.value(), 80.0);

    // Inside range
    gauge.setValue(25.0);
    QCOMPARE(gauge.value(), 25.0);
}

void tst_LinearGauge::orientationSwitching()
{
    LinearGauge gauge;
    gauge.setOrientation(Qt::Horizontal);
    QCOMPARE(gauge.orientation(), Qt::Horizontal);

    gauge.setOrientation(Qt::Vertical);
    QCOMPARE(gauge.orientation(), Qt::Vertical);
}

void tst_LinearGauge::thermometerMode()
{
    LinearGauge gauge;
    gauge.setThermometerMode(true);
    QVERIFY(gauge.isThermometerMode());

    gauge.setThermometerMode(false);
    QVERIFY(!gauge.isThermometerMode());
}

void tst_LinearGauge::signalEmission()
{
    LinearGauge gauge;
    QSignalSpy spy(&gauge, &LinearGauge::valueChanged);

    gauge.setValue(35.0);
    QCOMPARE(spy.count(), 1);

    // Duplicate value
    gauge.setValue(35.0);
    QCOMPARE(spy.count(), 1);
}

// #204: setRange() emits valueChanged() only when the value shown changes, as CircularBargraph and TankDisplay do; a
// range that keeps it emits rangeChanged() alone
void tst_LinearGauge::setRangeEmitsValueChangedOnlyWhenTheValueChanges()
{
    LinearGauge gauge;
    gauge.setRange(0.0, 100.0);
    gauge.setValue(50.0);
    QSignalSpy changed(&gauge, &LinearGauge::valueChanged);
    QSignalSpy ranges(&gauge, &LinearGauge::rangeChanged);

    gauge.setRange(0.0, 200.0);
    QCOMPARE(gauge.value(), 50.0);
    QCOMPARE(ranges.count(), 1);
    QCOMPARE(changed.count(), 0);

    gauge.setRange(0.0, 40.0); // The input 50 is shown at 40
    QCOMPARE(gauge.value(), 40.0);
    QCOMPARE(ranges.count(), 2);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.last().at(0).toDouble(), 40.0);

    gauge.setRange(0.0, 200.0); // And at 50 again
    QCOMPARE(gauge.value(), 50.0);
    QCOMPARE(changed.count(), 2);
    QCOMPARE(changed.last().at(0).toDouble(), 50.0);
}

// #204 item 1: the precision is clamped to 0 before the comparison, so setPrecision(-1) at precision 0 is no change
// (LinearGauge does not ask the layout for a new minimum on a precision change; not checked here)
void tst_LinearGauge::negativePrecisionAtZeroChangesNothing()
{
    PrecisionTest::checkNegativePrecisionAtZero<LinearGauge>(false);
}

void tst_LinearGauge::renderOffscreen()
{
    LinearGauge gauge;
    gauge.setRange(0.0, 100.0);
    gauge.setValue(72.0);
    gauge.setOrientation(Qt::Vertical);
    gauge.setThermometerMode(true);
    gauge.resize(80, 220);

    QPixmap pix(gauge.size());
    gauge.render(&pix);
    QVERIFY(!pix.isNull());

    // Horizontal test
    gauge.setOrientation(Qt::Horizontal);
    gauge.resize(220, 80);
    QPixmap pixH(gauge.size());
    gauge.render(&pixH);
    QVERIFY(!pixH.isNull());
}

void tst_LinearGauge::extremeResizeNoCrash()
{
    LinearGauge gauge;
    gauge.resize(1, 1);
    QPixmap pixSmall(gauge.size());
    gauge.render(&pixSmall);

    gauge.resize(2560, 1440);
    QPixmap pixLarge(gauge.size());
    gauge.render(&pixLarge);
    QVERIFY(!pixLarge.isNull());
}

void tst_LinearGauge::nanAndInfinityResilience()
{
    LinearGauge gauge;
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

    // Render offscreen in both orientations
    gauge.resize(80, 250);
    QPixmap pixV(gauge.size());
    gauge.render(&pixV);
    QVERIFY(!pixV.isNull());

    gauge.setOrientation(Qt::Horizontal);
    gauge.resize(250, 80);
    QPixmap pixH(gauge.size());
    gauge.render(&pixH);
    QVERIFY(!pixH.isNull());
}

void tst_LinearGauge::scaleLabelLayout_data()
{
    QTest::addColumn<QVector<double>>("extents"); // size of each major label along the scale
    QTest::addColumn<double>("length");
    QTest::addColumn<double>("minGap");
    QTest::addColumn<int>("step");
    QTest::addColumn<QList<int>>("indices");      // drawn labels

    QTest::newRow("ample space: every label") << QVector<double>(11, 10.0) << 500.0 << 5.0 << 1
                                              << QList<int>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    // Horizontal 0-250 at its 280x100 size hint, extents and scale length measured from a render:
    // pushing "250" inside the scale leaves 4.3 px after "200" with k = 2, so k = 5
    QTest::newRow("280x100: end push rejects k = 2")
        << QVector<double>{8, 17, 17, 17, 24, 24, 24, 24, 25, 25, 25} << 209.0 << 7.0 << 5 << QList<int>{0, 5, 10};
    // k = 3 or 4 would keep the gap here, but only divisors of 10 are allowed
    QTest::newRow("divisors only: 2 too tight, 5 chosen") << QVector<double>(11, 10.0) << 100.0 << 12.0 << 5
                                                          << QList<int>{0, 5, 10};
    QTest::newRow("prime majorTicks: first and last") << QVector<double>(8, 10.0) << 70.0 << 12.0 << 7
                                                      << QList<int>{0, 7};
    QTest::newRow("prime majorTicks: every label") << QVector<double>(8, 10.0) << 700.0 << 12.0 << 1
                                                   << QList<int>{0, 1, 2, 3, 4, 5, 6, 7};
    QTest::newRow("majorTicks 0: single label") << QVector<double>{10.0} << 100.0 << 5.0 << 1 << QList<int>{0};
    QTest::newRow("majorTicks 1: both labels") << QVector<double>{10.0, 10.0} << 100.0 << 5.0 << 1 << QList<int>{0, 1};
    // Even first and last do not keep the gap: they are drawn anyway (decided in #31)
    QTest::newRow("degenerate: first and last anyway") << QVector<double>(11, 30.0) << 40.0 << 5.0 << 10
                                                       << QList<int>{0, 10};
    QTest::newRow("no labels") << QVector<double>() << 100.0 << 5.0 << 0 << QList<int>();
}

void tst_LinearGauge::scaleLabelLayout()
{
    QFETCH(QVector<double>, extents);
    QFETCH(double, length);
    QFETCH(double, minGap);
    QFETCH(int, step);
    QFETCH(QList<int>, indices);

    const std::vector<double> ext(extents.cbegin(), extents.cend());
    const internal::ScaleLabelLayout layout = internal::layoutScaleLabels(ext, length, minGap);

    QCOMPARE(layout.step, step);
    QList<int> drawn;
    for (const internal::ScaleLabelSlot &slot : layout.labels) {
        drawn.append(slot.index);
        QCOMPARE(slot.end - slot.start, ext[static_cast<size_t>(slot.index)]); // a label keeps its size
    }
    QCOMPARE(drawn, indices);
    if (layout.labels.empty()) {
        return;
    }

    const int n = static_cast<int>(ext.size()) - 1;
    if (n > 0) {
        QCOMPARE(n % layout.step, 0); // the step is a divisor of majorTicks
    }
    const internal::ScaleLabelSlot &first = layout.labels.front();
    const internal::ScaleLabelSlot &last = layout.labels.back();
    QCOMPARE(first.index, 0);
    QCOMPARE(last.index, n);
    if (ext.front() <= length && ext.back() <= length) { // the end labels stay inside the scale
        QVERIFY(first.start >= 0.0);
        QVERIFY(last.end <= length);
    }
    // Interior labels stay centred on their tick
    for (const internal::ScaleLabelSlot &slot : layout.labels) {
        if (slot.index > 0 && slot.index < n) {
            QCOMPARE((slot.start + slot.end) * 0.5, length * slot.index / n);
        }
    }
    // The gap holds between drawn neighbours, except in the degenerate first/last case
    if (layout.step < n || n <= 1) {
        for (size_t i = 1; i < layout.labels.size(); ++i) {
            QVERIFY2(layout.labels[i].start - layout.labels[i - 1].end >= minGap,
                     qPrintable(QStringLiteral("labels %1 and %2").arg(layout.labels[i - 1].index).arg(layout.labels[i].index)));
        }
    }
}

void tst_LinearGauge::scaleLabelLayoutNonFinite()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    // Non-finite extents count as 0: on a finite scale every label fits
    const internal::ScaleLabelLayout finiteScale = internal::layoutScaleLabels({10.0, nan, inf, 10.0}, 300.0, nan);
    QCOMPARE(finiteScale.step, 1);
    QCOMPARE(static_cast<int>(finiteScale.labels.size()), 4);

    // A non-finite scale length counts as 0: all ticks coincide, so only first and last are drawn
    const internal::ScaleLabelLayout zeroScale = internal::layoutScaleLabels({10.0, nan, inf, 10.0}, inf, 5.0);
    QCOMPARE(zeroScale.step, 3);
    QCOMPARE(static_cast<int>(zeroScale.labels.size()), 2);

    for (const internal::ScaleLabelLayout *layout : {&finiteScale, &zeroScale}) {
        for (const internal::ScaleLabelSlot &slot : layout->labels) {
            QVERIFY(std::isfinite(slot.start));
            QVERIFY(std::isfinite(slot.end));
        }
    }
}

void tst_LinearGauge::scaleLabelMinGap()
{
    QCOMPARE(internal::scaleLabelMinGap(13.5), 6.75);
    QCOMPARE(internal::scaleLabelMinGap(8.0), 4.0);
    QCOMPARE(internal::scaleLabelMinGap(6.0), 4.0);
    QCOMPARE(internal::scaleLabelMinGap(std::numeric_limits<double>::quiet_NaN()), 4.0);
}

void tst_LinearGauge::scaleLabelsFollowThePrecision_data()
{
    ScaleLabelCases::addRows();
}

// #208: the labels drawn are those of the precision, with more decimals only to keep adjacent labels distinct. A
// horizontal gauge wide enough to draw every label: the length of each label run along the scale is that of its
// expected text drawn alone (four sub-pixel phases), one device pixel either way for the anti-aliased edges
void tst_LinearGauge::scaleLabelsFollowThePrecision()
{
    QFETCH(double, minimum);
    QFETCH(double, maximum);
    QFETCH(int, majorTicks);
    QFETCH(int, precision);
    QFETCH(QStringList, expected);

    LinearGauge gauge;
    gauge.setOrientation(Qt::Horizontal);
    gauge.setRange(minimum, maximum);
    gauge.setValue((minimum + maximum) * 0.5);
    gauge.setPrecision(precision);
    gauge.setMajorTicks(majorTicks);
    gauge.setMinorTicks(0);
    gauge.setDigitalDisplayVisible(false);
    gauge.setTextColor(QColor::fromRgb(kLabelColor));
    gauge.setScaleColor(QColor::fromRgb(kTickColor));
    const QSize size(900, 100);
    gauge.resize(size);
    const QImage img = gauge.grab().toImage();

    // The ink of each label, grouped by the boxes of the labels the gauge drew (#274), one label per major tick
    QString grouping;
    const QVector<Run> labels = labelsOfLayout(runsAlong(img, Qt::Horizontal, -1.0, isLabelPixel),
                                               internal::LinearGaugeTestAccess::lastScaleLabels(gauge), &grouping);
    QVERIFY2(grouping.isEmpty(), qPrintable(grouping));
    QStringList runs;
    for (const Run &r : labels) runs << QStringLiteral("%1").arg(r.end - r.start, 0, 'f', 2);
    QVERIFY2(labels.size() == expected.size(), qPrintable(QStringLiteral("runs %1").arg(runs.join(QLatin1Char(' ')))));
    // The texts drawn (LinearGaugeTestAccess) are those of scaleLabelTexts() for the values of the major ticks and
    // the precision, and those expected (#274: not the lengths of the ink against a reference image, which full
    // hinting rasterizes differently from one process to another)
    std::vector<double> values;
    for (int i = 0; i <= majorTicks; ++i) values.push_back(minimum + static_cast<double>(i) / majorTicks * (maximum - minimum));
    const QStringList formatted = internal::scaleLabelTexts(values, precision);
    QStringList drawnTexts;
    for (const auto &label : internal::LinearGaugeTestAccess::lastScaleLabels(gauge)) drawnTexts << label.text;
    QCOMPARE(formatted, expected);
    QCOMPARE(drawnTexts, formatted);
}

void tst_LinearGauge::scaleLabelsReadable_data()
{
    QTest::addColumn<Qt::Orientation>("orientation");
    QTest::addColumn<bool>("thermometer");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("precision");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("expectedLabels"); // -1: not checked

    // Configurations and sizes from the gallery Dashboard (#31)
    QTest::newRow("horizontal 0-250 at size hint") << Qt::Horizontal << false << 250.0 << 0 << QSize(280, 100) << -1;
    QTest::newRow("horizontal 0-250 at 219x55") << Qt::Horizontal << false << 250.0 << 0 << QSize(219, 55) << -1;
    QTest::newRow("vertical thermometer 0-120 at 103x166") << Qt::Vertical << true << 120.0 << 1 << QSize(103, 166) << -1;
    QTest::newRow("vertical 0-100 at 102x166") << Qt::Vertical << false << 100.0 << 0 << QSize(102, 166) << -1;
    // Ample space: nothing to thin out
    QTest::newRow("vertical 0-100 at 100x400: all labels") << Qt::Vertical << false << 100.0 << 0 << QSize(100, 400) << 11;
}

void tst_LinearGauge::scaleLabelsReadable()
{
    QFETCH(Qt::Orientation, orientation);
    QFETCH(bool, thermometer);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(QSize, size);
    QFETCH(int, expectedLabels);

    LinearGauge gauge;
    gauge.setOrientation(orientation);
    gauge.setThermometerMode(thermometer);
    gauge.setRange(0.0, maximum);
    gauge.setValue(maximum * 0.5);
    gauge.setPrecision(precision);
    gauge.setMinorTicks(0);
    gauge.setTextColor(QColor::fromRgb(kLabelColor));
    gauge.setScaleColor(QColor::fromRgb(kTickColor));
    gauge.resize(size);
    const QImage img = gauge.grab().toImage();
    const qreal dpr = img.devicePixelRatio();
    const bool horizontal = orientation == Qt::Horizontal;

    // Label font and minimum gap as decided in #31, #37 and #51, from the helpers the widget uses
    const QStringList texts = [&] {
        QStringList t;
        t = majorLabelTexts(maximum, gauge.majorTicks(), precision);
        return t;
    }();
    auto fontAt = [&](int px) {
        QFont f = gauge.font();
        f.setPixelSize(px);
        f.setBold(true);
        return f;
    };
    const double scale = internal::fontScale(gauge.font(), QApplication::font(), &gauge);
    const int fontPx = !horizontal ? verticalLabels(gauge, maximum, precision).font.pixelSize() : internal::chooseLabelPixelSize(
        internal::scalePixelSize(internal::linearGaugeBaseLabelPixelSize(false, size.height()), scale),
        internal::scalePixelSize(8, scale),
        internal::linearGaugeScaleLength(false, size.width(), size.height(), gauge.isThermometerMode(), gauge.digitalDisplayVisible()),
        [&](int px) {
            const QFontMetricsF m(fontAt(px));
            std::vector<double> e;
            for (const QString &t : texts) e.push_back(m.boundingRect(t).width());
            return e;
        },
        [&](int px) { return internal::scaleLabelMinGap(QFontMetricsF(fontAt(px)).height()); });
    const QFont font = fontAt(fontPx);
    const double minGap = internal::scaleLabelMinGap(QFontMetricsF(font).height());
    const int majorTicks = gauge.majorTicks();

    // Reference: every label text rendered alone (same font, DPR and background)
    const QRgb background = labelBackground(img);
    QVector<LabelInk> ink;
    double widest = 0.0;
    double innerGap = 0.0;
    for (int i = 0; i <= majorTicks; ++i) {
        ink.append(referenceInk(texts.at(i), font, orientation, dpr, background));
        widest = std::max(widest, ink.last().maxLength);
        innerGap = std::max(innerGap, ink.last().maxInnerGap);
    }

    // Along the scale axis: labels (pixel runs grouped by the boxes of the labels the gauge drew, #274) and major
    // ticks, ordered from the minimum end
    QString grouping;
    QVector<Run> labels = labelsOfLayout(runsAlong(img, orientation, -1.0, isLabelPixel),
                                         internal::LinearGaugeTestAccess::lastScaleLabels(gauge), &grouping);
    QVERIFY2(grouping.isEmpty(), qPrintable(grouping));
    QVector<Run> ticks = runsAlong(img, orientation, 0.0, isTickPixel);
    if (!horizontal) { // rows grow downwards, the scale grows upwards
        std::reverse(labels.begin(), labels.end());
        std::reverse(ticks.begin(), ticks.end());
    }
    QCOMPARE(ticks.size(), majorTicks + 1);
    QVERIFY(labels.size() >= 2);
    const auto describe = [&labels]() {
        QStringList parts;
        for (const Run &r : labels) parts << QStringLiteral("%1-%2").arg(r.start, 0, 'f', 1).arg(r.end, 0, 'f', 1);
        return parts.join(QLatin1Char(' '));
    };

    // (a) no label run longer than the largest label: longer runs are merged labels
    for (const Run &r : labels) {
        QVERIFY2(r.end - r.start <= widest + 1.0,
                 qPrintable(QStringLiteral("run %1-%2 longer than the widest label (%3 px): labels merged [%4]")
                                .arg(r.start, 0, 'f', 1).arg(r.end, 0, 'f', 1).arg(widest, 0, 'f', 1).arg(describe())));
    }
    // (b) the decided minimum gap between the ink of drawn labels (1 px for anti-aliasing)
    for (int i = 1; i < labels.size(); ++i) {
        const double gap = horizontal ? labels[i].start - labels[i - 1].end : labels[i - 1].start - labels[i].end;
        QVERIFY2(gap >= minGap - 1.0, qPrintable(QStringLiteral("gap %1 px < minimum %2 px [%3]")
                                                     .arg(gap, 0, 'f', 1).arg(minGap, 0, 'f', 1).arg(describe())));
    }
    // (c) first and last labels drawn. Horizontal: inside the scale (between the end ticks), the
    // last one whole. Vertical (#37): past the end ticks by at most half the digit height, inside
    // the widget (1 px for anti-aliasing). The ticks are shifted by the offset of the interior
    // labels: on a platform without fonts the box glyphs lie above the middle of the line
    const double scaleMin = (ticks.first().start + ticks.first().end) * 0.5;
    const double scaleMax = (ticks.last().start + ticks.last().end) * 0.5;
    const Run &first = labels.first();
    const Run &last = labels.last();
    if (horizontal) {
        QVERIFY2(first.start >= scaleMin - 1.0 && first.start <= scaleMin + ink.first().maxLength + 1.0,
                 qPrintable(QStringLiteral("first label %1-%2, scale starts at %3").arg(first.start).arg(first.end).arg(scaleMin)));
        QVERIFY2(last.end <= scaleMax + 1.0 && last.end >= scaleMax - ink.last().maxLength - 1.0,
                 qPrintable(QStringLiteral("last label %1-%2, scale ends at %3").arg(last.start).arg(last.end).arg(scaleMax)));
    } else {
        QVERIFY(labels.size() >= 3);
        double interior = 0.0;
        for (int i = 1; i + 1 < labels.size(); ++i) {
            interior += offsetFromNearestTick(labels[i], ticks);
        }
        interior /= labels.size() - 2;
        const VerticalLabels metrics = verticalLabels(gauge, maximum, precision);
        const internal::VerticalLabelMetrics &bottomDigits = metrics.metrics.front();
        const internal::VerticalLabelMetrics &topDigits = metrics.metrics.back();
        const double bottomLimit = scaleMin - interior + (bottomDigits.inkAbove + bottomDigits.inkBelow) * 0.5 + 1.0;
        const double topLimit = scaleMax - interior - (topDigits.inkAbove + topDigits.inkBelow) * 0.5 - 1.0;
        QVERIFY2(first.end <= bottomLimit && first.end <= size.height(),
                 qPrintable(QStringLiteral("bottom label %1-%2, limit %3, scale bottom at %4").arg(first.start).arg(first.end).arg(bottomLimit).arg(scaleMin)));
        QVERIFY2(last.start >= topLimit && last.start >= 0.0,
                 qPrintable(QStringLiteral("top label %1-%2, limit %3, scale top at %4").arg(last.start).arg(last.end).arg(topLimit).arg(scaleMax)));
    }
    // The digital display pod (LinearGauge::paintEvent() geometry), border included
    const internal::GaugeRect podRect = internal::linearGaugeDisplayRect(!horizontal, size.width(), size.height());
    const QRectF pod = QRectF(podRect.x, podRect.y, podRect.w, podRect.h).adjusted(-0.5, -0.5, 0.5, 0.5);
    // whole (#274): the last label is not cut. Not against the ink of the label drawn alone on an image: on the
    // Windows job (FreeType, full hinting) that reference came out 1 px longer in some processes than in others, for
    // the same pixels on the widget.
    // (i) The box the layout keeps for it (LinearGaugeTestAccess) is inside the widget, clear of the digital display,
    // and not past the end of the scale: the end of the trough (horizontal), or the room above it (vertical, #37)
    const auto drawn = internal::LinearGaugeTestAccess::lastScaleLabels(gauge);
    QVERIFY(!drawn.empty());
    QCOMPARE(drawn.back().slot.index, gauge.majorTicks());
    const QRectF box = drawn.back().box;
    const QRectF tube = internal::LinearGaugeTestAccess::tubeRect(gauge);
    const auto boxText = [&box]() {
        return QStringLiteral("%1,%2 %3x%4").arg(box.x(), 0, 'f', 2).arg(box.y(), 0, 'f', 2).arg(box.width(), 0, 'f', 2)
            .arg(box.height(), 0, 'f', 2);
    };
    QVERIFY2(box.left() >= 0.0 && box.top() >= 0.0 && box.right() <= size.width() && box.bottom() <= size.height(),
             qPrintable(QStringLiteral("last label box %1 outside the widget %2x%3").arg(boxText()).arg(size.width())
                            .arg(size.height())));
    if (gauge.digitalDisplayVisible()) {
        QVERIFY2(!box.intersects(pod), qPrintable(QStringLiteral("last label box %1 on the digital display").arg(boxText())));
    }
    if (horizontal) {
        QVERIFY2(box.right() <= tube.right() + 1e-9, // 1e-9: the sums of the layout
                 qPrintable(QStringLiteral("last label box %1 past the end of the scale at %2").arg(boxText())
                                .arg(tube.right(), 0, 'f', 2)));
    } else {
        const double above = verticalLabels(gauge, maximum, precision).room.above;
        QVERIFY2(box.top() >= tube.top() - above - 1e-9,
                 qPrintable(QStringLiteral("last label box %1 past the room above the scale, from %2")
                                .arg(boxText()).arg(tube.top() - above, 0, 'f', 2)));
    }
    // (ii) Its ink touches neither the edge of the image nor a clipping line: the border of the digital display, drawn
    // over the scale (a label pixel next to it). The pixels of the last label: those of its run along the scale
    const QRect podDevice(QPoint(qFloor(pod.left() * dpr), qFloor(pod.top() * dpr)),
                          QPoint(qCeil(pod.right() * dpr) - 1, qCeil(pod.bottom() * dpr) - 1));
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            const double along = (horizontal ? x : y) / dpr;
            if (along < last.start || along >= last.end || !isLabelPixel(img.pixel(x, y))) continue;
            QVERIFY2(x > 0 && y > 0 && x + 1 < img.width() && y + 1 < img.height(),
                     qPrintable(QStringLiteral("last label pixel %1,%2 on the edge of the image: cut").arg(x).arg(y)));
            const bool nextToPod = gauge.digitalDisplayVisible()
                && (podDevice.contains(x - 1, y) || podDevice.contains(x + 1, y) || podDevice.contains(x, y - 1)
                    || podDevice.contains(x, y + 1));
            QVERIFY2(!nextToPod, qPrintable(QStringLiteral("last label pixel %1,%2 next to the digital display: cut")
                                                .arg(x).arg(y)));
        }
    }
    // (iii) Its ink is where the text is: the centre of the ink along the scale is within kRasterMargin of the centre of
    // tightBoundingRect() of the text at its origin (LinearGaugeTestAccess), so a part of the label cut off inside the
    // widget moves it. Not the centre of the box of the layout: boundingRect() has asymmetric side bearings. Measured
    // in the CI probe of #274, largest distance of the centres: Linux 0.70 px, macOS 0.60 px, Windows 0.50 px
    const QRectF tight = QFontMetricsF(font).tightBoundingRect(drawn.back().text).translated(drawn.back().origin);
    const double tightCentre = horizontal ? tight.center().x() : tight.center().y();
    const double inkCentre = (last.start + last.end) * 0.5;
    QVERIFY2(std::abs(inkCentre - tightCentre) <= kRasterMargin,
             qPrintable(QStringLiteral("last label '%1': ink %2-%3 px, its text %4-%5 px: cut")
                            .arg(drawn.back().text).arg(last.start, 0, 'f', 2).arg(last.end, 0, 'f', 2)
                            .arg(horizontal ? tight.left() : tight.top(), 0, 'f', 2)
                            .arg(horizontal ? tight.right() : tight.bottom(), 0, 'f', 2)));
    qInfo("%d labels; last label ink %.1f px, box %s; ink centre %.2f px from the text centre", int(labels.size()),
          last.end - last.start, qPrintable(boxText()), inkCentre - tightCentre);
    // (d) no label pixel on the digital display pod, border included
    for (int y = qFloor(pod.top() * dpr); y < qCeil(pod.bottom() * dpr); ++y) {
        for (int x = qFloor(pod.left() * dpr); x < qCeil(pod.right() * dpr); ++x) {
            if (isLabelPixel(img.pixel(x, y))) {
                QFAIL(qPrintable(QStringLiteral("label pixel inside the digital display at %1,%2").arg(x / dpr).arg(y / dpr)));
            }
        }
    }
    // (e) with ample space every label is drawn
    if (expectedLabels >= 0) {
        QCOMPARE(labels.size(), expectedLabels);
    }
}

void tst_LinearGauge::verticalEndLabelsCentredOnTicks_data()
{
    QTest::addColumn<bool>("thermometer");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("precision");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("display");

    // The vertical rows of #37, and the same gauges without the digital display
    for (bool display : {true, false}) {
        const char *suffix = display ? "display" : "no display";
        QTest::addRow("0-100 at 100x280, %s", suffix) << false << 100.0 << 0 << QSize(100, 280) << display;
        QTest::addRow("0-100 at 100x400, %s", suffix) << false << 100.0 << 0 << QSize(100, 400) << display;
        QTest::addRow("0-100 at 102x166, %s", suffix) << false << 100.0 << 0 << QSize(102, 166) << display;
        QTest::addRow("thermometer 0-120 at 103x166, %s", suffix) << true << 120.0 << 1 << QSize(103, 166) << display;
        QTest::addRow("thermometer 0-120 at 100x280, %s", suffix) << true << 120.0 << 1 << QSize(100, 280) << display;
    }
}

// #37: the digits of the end labels sit on their ticks like those of the interior labels. The
// offset of a label from its tick is compared with those of the interior labels, not with zero,
// since the ink is not centred on the line box (and differs without fonts); one device pixel
// allows for the rounding of the text position.
void tst_LinearGauge::verticalEndLabelsCentredOnTicks()
{
    QFETCH(bool, thermometer);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(QSize, size);
    QFETCH(bool, display);

    LinearGauge gauge;
    gauge.setThermometerMode(thermometer);
    gauge.setRange(0.0, maximum);
    gauge.setValue(maximum * 0.5);
    gauge.setPrecision(precision);
    gauge.setDigitalDisplayVisible(display);
    gauge.setMinorTicks(0);
    gauge.setTextColor(QColor::fromRgb(kLabelColor));
    gauge.setScaleColor(QColor::fromRgb(kTickColor));
    gauge.resize(size);
    const QImage img = gauge.grab().toImage();
    const double devicePixel = 1.0 / img.devicePixelRatio();

    // The ink of each label, grouped by the boxes of the labels the gauge drew (#274)
    QString grouping;
    QVector<Run> labels = labelsOfLayout(runsAlong(img, Qt::Vertical, -1.0, isLabelPixel),
                                         internal::LinearGaugeTestAccess::lastScaleLabels(gauge), &grouping);
    QVERIFY2(grouping.isEmpty(), qPrintable(grouping));
    QVector<Run> ticks = runsAlong(img, Qt::Vertical, 0.0, isTickPixel);
    QCOMPARE(ticks.size(), gauge.majorTicks() + 1);
    QVERIFY2(labels.size() >= 3, qPrintable(QStringLiteral("%1 labels").arg(labels.size())));

    double lowest = std::numeric_limits<double>::infinity();
    double highest = -std::numeric_limits<double>::infinity();
    for (int i = 1; i + 1 < labels.size(); ++i) {
        lowest = std::min(lowest, offsetFromNearestTick(labels[i], ticks));
        highest = std::max(highest, offsetFromNearestTick(labels[i], ticks));
    }
    // The guard against the display can move the top label down (a platform without fonts has
    // taller ink); the layout says by how much, and verticalScaleRoom() pins the guard itself
    const VerticalLabels expected = verticalLabels(gauge, maximum, precision);
    const internal::ScaleLabelSlot &topSlot = expected.layout.labels.back();
    const double guard = expected.scaleLength - (topSlot.start + topSlot.end) * 0.5;
    const double top = offsetFromTick(ticks.first(), labels.first()) + guard;
    const double bottom = offsetFromTick(ticks.last(), labels.last());
    qInfo("interior %.2f .. %.2f px, top %.2f px (guard %.2f px), bottom %.2f px", lowest, highest, top, guard, bottom);
    QVERIFY2(top >= lowest - devicePixel && top <= highest + devicePixel,
             qPrintable(QStringLiteral("top label %1 px from its tick, interior labels %2 .. %3 px")
                            .arg(top, 0, 'f', 2).arg(lowest, 0, 'f', 2).arg(highest, 0, 'f', 2)));
    QVERIFY2(bottom >= lowest - devicePixel && bottom <= highest + devicePixel,
             qPrintable(QStringLiteral("bottom label %1 px from its tick, interior labels %2 .. %3 px")
                            .arg(bottom, 0, 'f', 2).arg(lowest, 0, 'f', 2).arg(highest, 0, 'f', 2)));
}

// #37: the room past the end ticks: 2 px from the display (whose bottom is at 30 px), or up to the widget edge
void tst_LinearGauge::verticalScaleRoom()
{
    const internal::VerticalScaleRoom display = internal::linearGaugeVerticalRoom(100.0, 280.0, false, true);
    QCOMPARE(display.above, 4.0);
    QCOMPARE(display.below, 16.0);
    const internal::VerticalScaleRoom noDisplay = internal::linearGaugeVerticalRoom(100.0, 280.0, false, false);
    QCOMPARE(noDisplay.above, 16.0);
    QCOMPARE(noDisplay.below, 16.0);
    // Thermometer: the bulb of a 16 px tube takes 2 * 21.6 + 12 px below the scale
    QCOMPARE(internal::linearGaugeVerticalRoom(100.0, 280.0, true, true).below, 55.2);

    // Line box 14 px, ascent 11, digit ink 9 px above the baseline: the box centre is 4 px above
    // the baseline, so the ink is 5 px above and 4 px below it
    const internal::VerticalLabelMetrics m = internal::verticalLabelMetrics(14.0, 11.0, -9.0, 0.0);
    QCOMPARE(m.extent, 14.0);
    QCOMPARE(m.inkAbove, 5.0);
    QCOMPARE(m.inkBelow, 4.0);
}

// #37: the end labels stay centred while their ink fits in the room, and move only as far as needed
void tst_LinearGauge::verticalLabelLayout()
{
    const std::vector<internal::VerticalLabelMetrics> labels(11, {14.0, 5.0, 4.0});
    auto centre = [](const internal::ScaleLabelSlot &slot) { return (slot.start + slot.end) * 0.5; };

    const internal::ScaleLabelLayout centred = internal::layoutVerticalScaleLabels(labels, 228.0, 7.0, {5.0, 4.0});
    QCOMPARE(centred.step, 1);
    QCOMPARE(centre(centred.labels.front()), 0.0);
    QCOMPARE(centre(centred.labels.back()), 228.0);
    QCOMPARE(centre(centred.labels[5]), 114.0);

    const internal::ScaleLabelLayout moved = internal::layoutVerticalScaleLabels(labels, 228.0, 5.0, {3.0, 1.0});
    QCOMPARE(centre(moved.labels.front()), 3.0); // 4 px of ink, 1 px of room
    QCOMPARE(centre(moved.labels.back()), 226.0); // 5 px of ink, 3 px of room
    QCOMPARE(centre(moved.labels[5]), 114.0);

    // Labels of 14 px, ticks 9 px apart: only every other label keeps the gap
    const internal::ScaleLabelLayout thinned = internal::layoutVerticalScaleLabels(labels, 90.0, 4.0, {5.0, 4.0});
    QCOMPARE(thinned.step, 2);
    QCOMPARE(static_cast<int>(thinned.labels.size()), 6);

    // #276: the step depends on the gap. Ticks 20 px apart leave 6 px between neighbouring 14 px labels: a minimum gap
    // of 6 px keeps every label, one of 7 px only every other one
    const internal::ScaleLabelLayout everyLabel = internal::layoutVerticalScaleLabels(labels, 200.0, 6.0, {5.0, 4.0});
    QCOMPARE(everyLabel.step, 1);
    const internal::ScaleLabelLayout everyOther = internal::layoutVerticalScaleLabels(labels, 200.0, 7.0, {5.0, 4.0});
    QCOMPARE(everyOther.step, 2);
    for (size_t i = 1; i < everyOther.labels.size(); ++i) {
        QVERIFY(everyOther.labels[i].start - everyOther.labels[i - 1].end >= 7.0);
    }

    // Non-finite values count as 0
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const internal::ScaleLabelLayout finite = internal::layoutVerticalScaleLabels({{nan, nan, nan}, {nan, nan, nan}}, nan, nan, {nan, nan});
    for (const internal::ScaleLabelSlot &slot : finite.labels) {
        QVERIFY(std::isfinite(slot.start));
        QVERIFY(std::isfinite(slot.end));
    }
    QVERIFY(internal::layoutVerticalScaleLabels({}, 100.0, 4.0, {}).labels.empty());
}

void tst_LinearGauge::verticalLabelsKeepTheMinimumGap_data()
{
    QTest::addColumn<bool>("thermometer");
    QTest::addColumn<bool>("display");
    QTest::addColumn<int>("width");

    // From the minimum width (minimumSizeHint() 50x120) to a wide and low gauge
    for (const int width : {50, 100, 400}) {
        for (const bool thermometer : {false, true}) {
            for (const bool display : {true, false}) {
                QTest::addRow("%s%s, width %d", thermometer ? "thermometer" : "bar", display ? "" : ", no display", width)
                    << thermometer << display << width;
            }
        }
    }
}

// #276: the labels a vertical gauge draws keep the decided minimum gap between their line boxes (#37: the step is chosen
// on the line boxes, as on a horizontal scale), at every height from minimumSizeHint() up. From the slots the gauge laid
// out (LinearGaugeTestAccess): the extent of a slot is the height of the line box of the label font, so the minimum gap
// is scaleLabelMinGap() of that extent, not of a font the test would choose with the helpers of the layout under test
void tst_LinearGauge::verticalLabelsKeepTheMinimumGap()
{
    QFETCH(bool, thermometer);
    QFETCH(bool, display);
    QFETCH(int, width);

    LinearGauge gauge;
    gauge.setThermometerMode(thermometer);
    gauge.setDigitalDisplayVisible(display);
    gauge.setRange(0.0, 100.0);
    gauge.setValue(50.0);
    const int minimumHeight = gauge.minimumSizeHint().height();
    QVERIFY(width >= gauge.minimumSizeHint().width());
    QMap<int, int> heightsPerStep; // heights checked, per step
    for (int height = minimumHeight; height <= 600; ++height) {
        gauge.resize(width, height);
        (void)gauge.grab();
        const auto drawn = internal::LinearGaugeTestAccess::lastScaleLabels(gauge);
        QVERIFY2(drawn.size() >= 2, qPrintable(QStringLiteral("height %1: %2 labels").arg(height).arg(drawn.size())));
        const int step = drawn[1].slot.index - drawn[0].slot.index;
        ++heightsPerStep[step];
        if (step == gauge.majorTicks()) {
            continue; // first and last only: drawn even when they do not keep the gap (#31)
        }
        for (size_t i = 1; i < drawn.size(); ++i) {
            const internal::ScaleLabelSlot &below = drawn[i - 1].slot; // widget coordinates: y grows downwards
            const internal::ScaleLabelSlot &above = drawn[i].slot;
            const double minGap = internal::scaleLabelMinGap(above.end - above.start);
            const double gap = below.start - above.end;
            QVERIFY2(gap >= minGap - 1e-9, // 1e-9: the slots are moved to widget coordinates by a subtraction
                     qPrintable(QStringLiteral("%1x%2, step %3: labels %4 and %5 %6 px apart, minimum gap %7 px")
                                    .arg(width).arg(height).arg(step).arg(drawn[i - 1].slot.index).arg(above.index)
                                    .arg(gap, 0, 'f', 2).arg(minGap, 0, 'f', 2)));
        }
    }
    QStringList steps;
    for (auto it = heightsPerStep.cbegin(); it != heightsPerStep.cend(); ++it) {
        steps << QStringLiteral("step %1: %2").arg(it.key()).arg(it.value());
    }
    qInfo("heights %d-600: %s", minimumHeight, qPrintable(steps.join(QStringLiteral(", "))));
}

void tst_LinearGauge::verticalEndLabelStopsAtTheDisplay_data()
{
    QTest::addColumn<bool>("thermometer");
    QTest::addColumn<QSize>("size");

    QTest::newRow("100x280") << false << QSize(100, 280);
    QTest::newRow("100x400") << false << QSize(100, 400);
    QTest::newRow("thermometer 100x280") << true << QSize(100, 280);
}

// #37: with a font twice as large a centred top label would reach the display. Its ink stops clear
// of the display border, and the label moves only as far as its ink needs, plus the 2 px clearance
void tst_LinearGauge::verticalEndLabelStopsAtTheDisplay()
{
    QFETCH(bool, thermometer);
    QFETCH(QSize, size);

    LinearGauge gauge;
    gauge.setFont(FontTest::doubledFont());
    gauge.setThermometerMode(thermometer);
    gauge.setRange(0.0, 100.0);
    gauge.setValue(50.0);
    gauge.setMinorTicks(0);
    gauge.setTextColor(QColor::fromRgb(kLabelColor));
    gauge.setScaleColor(QColor::fromRgb(kTickColor));
    gauge.resize(size);
    // All the ink, also the faintest rows: the pixels that change with textColor
    const QImage magenta = gauge.grab().toImage().convertToFormat(QImage::Format_ARGB32);
    gauge.setTextColor(Qt::yellow);
    const QImage yellow = gauge.grab().toImage().convertToFormat(QImage::Format_ARGB32);
    QImage ink(magenta.size(), QImage::Format_ARGB32);
    ink.setDevicePixelRatio(magenta.devicePixelRatio());
    ink.fill(Qt::black);
    for (int y = 0; y < ink.height(); ++y) {
        for (int x = 0; x < ink.width(); ++x) {
            if (magenta.pixel(x, y) != yellow.pixel(x, y)) {
                ink.setPixel(x, y, kLabelColor);
            }
        }
    }

    const VerticalLabels expected = verticalLabels(gauge, 100.0, 0);
    const internal::VerticalLabelMetrics &topMetrics = expected.metrics.back();
    QVERIFY2(topMetrics.inkAbove > expected.room.above,
             qPrintable(QStringLiteral("%1 px of ink above the centre, %2 px of room: the guard is not exercised")
                            .arg(topMetrics.inkAbove).arg(expected.room.above)));
    const internal::ScaleLabelSlot &topSlot = expected.layout.labels.back();
    QCOMPARE((topSlot.start + topSlot.end) * 0.5, expected.scaleLength + expected.room.above - topMetrics.inkAbove);

    const internal::GaugeRect pod = internal::linearGaugeDisplayRect(true, size.width(), size.height());
    const double border = pod.y + pod.h + 0.5;
    const QVector<Run> labels = groupIntoLabels(runsAlong(ink, Qt::Vertical, -1.0, isLabelPixel), 1.0);
    QVERIFY(!labels.isEmpty());
    qInfo("label ink from %.2f px, display border at %.2f px", labels.first().start, border);
    QVERIFY2(labels.first().start >= border,
             qPrintable(QStringLiteral("top label ink at %1 px, display border at %2 px").arg(labels.first().start).arg(border)));

    // The guard is at work: the ink stops at the clearance, 2 px from the display rectangle
    const double clearance = labels.first().start - (pod.y + pod.h);
    QVERIFY2(std::abs(clearance - 2.0) < 0.01, qPrintable(QStringLiteral("ink %1 px from the display").arg(clearance, 0, 'f', 2)));

    // Only as far as needed: the shift of the label from its place on the tick, measured against
    // the interior labels, is at most what its ink needs to clear the border, plus 2 px
    const QVector<Run> ticks = runsAlong(magenta, Qt::Vertical, 0.0, isTickPixel);
    QCOMPARE(ticks.size(), gauge.majorTicks() + 1);
    QVERIFY(labels.size() >= 3);
    double interior = 0.0;
    for (int i = 1; i + 1 < labels.size(); ++i) {
        interior += offsetFromNearestTick(labels[i], ticks);
    }
    interior /= labels.size() - 2;
    const Run &topInk = labels.first();
    const double centredTop = (ticks.first().start + ticks.first().end) * 0.5 - interior - (topInk.end - topInk.start) * 0.5;
    const double shift = interior - offsetFromTick(ticks.first(), topInk);
    const double needed = std::max(0.0, border - centredTop);
    qInfo("top label moved %.2f px, its ink needs %.2f px", shift, needed);
    QVERIFY2(shift <= needed + 2.0,
             qPrintable(QStringLiteral("top label moved %1 px, its ink needs %2 px").arg(shift, 0, 'f', 2).arg(needed, 0, 'f', 2)));
}

// #51: the scale labels (horizontal, digital display hidden) are drawn into the static cache with the widget font (family, style, spacing),
// not with the application font: a widget created with another font of the same size draws other
// text pixels. Before #51 the cached text used painter.font() (the application font on a pixmap)
void tst_LinearGauge::labelsFollowWidgetFont()
{
    auto make = [](const QFont *font) {
        auto g = std::make_unique<LinearGauge>();
        if (font) g->setFont(*font);
        g->setOrientation(Qt::Horizontal);
        g->setDigitalDisplayVisible(false);
        g->resize(420, 110);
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
void tst_LinearGauge::fontChangeRefreshesCache()
{
    auto make = [](const QFont *font) {
        auto g = std::make_unique<LinearGauge>();
        if (font) g->setFont(*font);
        g->setOrientation(Qt::Horizontal);
        g->resize(420, 110);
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

// #51 (size rule (b)): texts whose size comes from the widget geometry are scaled by the ratio
// between the effective pixel sizes of the widget font and of the application font: with a widget
// font twice as large, the tallest glyph drawn in textColor is at least 1.5 times as tall
void tst_LinearGauge::textFollowsWidgetFontSize()
{
    auto make = [](const QFont *font) {
        auto g = std::make_unique<LinearGauge>();
        if (font) g->setFont(*font);
        g->setOrientation(Qt::Horizontal);
        g->setDigitalDisplayVisible(false);
        g->resize(420, 110);
        return g;
    };
    auto standard = make(nullptr);
    const QFont doubled = FontTest::doubledFont();
    auto large = make(&doubled);
    const int base = FontTest::textGlyphHeight(*standard);
    const int grown = FontTest::textGlyphHeight(*large);
    QVERIFY2(base > 0, "no text drawn in textColor");
    QVERIFY2(grown >= 1.5 * base, qPrintable(QStringLiteral("glyphs %1 px high with the default font, %2 px with a font twice as large").arg(base).arg(grown)));
}

// #37 point 1 / #51 (rule R1b): the horizontal label font is the largest pixel size between 8 px and
// the height-derived one with which at least every other label is drawn. At its size hint, 280x100,
// a horizontal 0-250 gauge drew 12 px labels and only 0 / 125 / 250 (#37); with DejaVu Sans it must
// draw 6 labels (0 / 50 / ... / 250). Labels are counted as clusters of label-coloured pixels.
void tst_LinearGauge::sizeHintShowsEveryOtherLabel()
{
    QFont font = QApplication::font();
    font.setFamily(QStringLiteral("DejaVu Sans"));
    LinearGauge gauge;
    gauge.setFont(font);
    gauge.setOrientation(Qt::Horizontal);
    gauge.setRange(0.0, 250.0);
    gauge.setPrecision(0);
    gauge.setValue(125.0);
    gauge.setMinorTicks(0);
    gauge.setTextColor(QColor::fromRgb(kLabelColor));
    gauge.setScaleColor(QColor::fromRgb(kTickColor));
    gauge.resize(280, 100);
    const QImage img = gauge.grab().toImage().convertToFormat(QImage::Format_ARGB32);
    const qreal dpr = img.devicePixelRatio();
    // Labels counted as 2D clusters of label-coloured pixels (the #50 criterion): two pixels belong
    // to the same label when fewer than (4 - 1) x DPR free device pixels separate them (4 px is the
    // smallest scaleLabelMinGap(), at the 8 px floor). A 1D projection does not work without fonts:
    // the boxes drawn for missing glyphs are hollow, so the gap inside a box is as wide as the box.
    std::vector<QPoint> ink;
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            if (isLabelPixel(img.pixel(x, y))) ink.push_back(QPoint(x, y));
        }
    }
    const double threshold = 3.0 * dpr;
    const int reach = static_cast<int>(std::ceil(threshold));
    std::vector<int> parent(ink.size());
    for (size_t i = 0; i < parent.size(); ++i) parent[i] = static_cast<int>(i);
    std::function<int(int)> root = [&](int i) { return parent[static_cast<size_t>(i)] == i ? i : (parent[static_cast<size_t>(i)] = root(parent[static_cast<size_t>(i)])); };
    QHash<qint64, int> at;
    for (size_t i = 0; i < ink.size(); ++i) at.insert((static_cast<qint64>(ink[i].y()) << 32) | static_cast<quint32>(ink[i].x()), static_cast<int>(i));
    for (size_t i = 0; i < ink.size(); ++i) {
        for (int dy = -reach; dy <= reach; ++dy) {
            for (int dx = -reach; dx <= reach; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) - 1 >= threshold) continue;
                const auto it = at.constFind((static_cast<qint64>(ink[i].y() + dy) << 32) | static_cast<quint32>(ink[i].x() + dx));
                if (it != at.constEnd()) parent[static_cast<size_t>(root(static_cast<int>(i)))] = root(it.value());
            }
        }
    }
    QSet<int> roots;
    for (size_t i = 0; i < ink.size(); ++i) roots.insert(root(static_cast<int>(i)));
    struct { qsizetype size() const { return n; } qsizetype n; } labels{roots.size()};
    // With DejaVu Sans resolved: 6 labels (#37). With another real font: the count R1b predicts from
    // its metrics. Without any installed font (Windows offscreen CI): see below
    int expected = 6;
    if (QFontInfo(font).family() != QStringLiteral("DejaVu Sans")) {
        auto fontAt = [&](int px) { QFont f = font; f.setPixelSize(px); f.setBold(true); return f; };
        QStringList texts;
        texts = majorLabelTexts(250.0, gauge.majorTicks(), 0);
        auto extentsAt = [&](int px) {
            const QFontMetricsF m(fontAt(px));
            std::vector<double> e;
            for (const QString &t : texts) e.push_back(m.boundingRect(t).width());
            return e;
        };
        auto gapAt = [&](int px) { return internal::scaleLabelMinGap(QFontMetricsF(fontAt(px)).height()); };
        const double length = internal::linearGaugeScaleLength(false, 280.0, 100.0, false, true);
        const int px = internal::chooseLabelPixelSize(internal::linearGaugeBaseLabelPixelSize(false, 100.0), 8, length, extentsAt, gapAt);
        const internal::ScaleLabelLayout predicted = internal::layoutScaleLabels(extentsAt(px), length, gapAt(px));
        if (QFontInfo(font).family().isEmpty()) {
            // No installed font at all: glyphs are hollow boxes that do not follow the metrics and can
            // split a label into several clusters, so the pixels cannot be counted; check the rule on
            // the real metrics instead (every other label at the size it picks)
            QVERIFY2(predicted.step <= 2, qPrintable(QStringLiteral("R1b picked %1 px with step %2").arg(px).arg(predicted.step)));
            return;
        }
        expected = static_cast<int>(predicted.labels.size());
    }
    QVERIFY2(labels.size() == expected, qPrintable(QStringLiteral("%1 labels drawn at the size hint 280x100, %2 expected (font %3)")
                                                      .arg(labels.size()).arg(expected).arg(QFontInfo(font).family())));
}

// #37 point 1 / #51 rule R1b: the largest size between the minimum and the preferred one at which
// at least every other label is drawn (step <= 2); the preferred size when none reaches it.
// Synthetic labels: 11 labels, each 2 x px wide, minimum gap 4 px; checked over many scale lengths
// against layoutScaleLabels(), with at least one case that shrinks and one that cannot reach step 2.
void tst_LinearGauge::labelPixelSizeRule()
{
    auto extents = [](int px) { return std::vector<double>(11, px * 2.0); };
    auto gap = [](int) { return 4.0; };
    auto stepAt = [&](int px, double length) { return internal::layoutScaleLabels(extents(px), length, 4.0).step; };
    bool shrank = false;
    bool unreachable = false;
    for (double length = 40.0; length <= 400.0; length += 5.0) {
        const int px = internal::chooseLabelPixelSize(12, 8, length, extents, gap);
        QVERIFY(px >= 8 && px <= 12);
        if (stepAt(px, length) <= 2) {
            // the largest such size: every larger one up to the preferred has step > 2
            for (int larger = px + 1; larger <= 12; ++larger) QVERIFY2(stepAt(larger, length) > 2, qPrintable(QString::number(length)));
            shrank = shrank || px < 12;
        } else {
            // unreachable: no size in [8, 12] has step <= 2, and the preferred size is kept
            for (int p = 8; p <= 12; ++p) QVERIFY2(stepAt(p, length) > 2, qPrintable(QString::number(length)));
            QCOMPARE(px, 12);
            unreachable = true;
        }
    }
    QVERIFY2(shrank, "no scale length made the rule shrink the font");
    QVERIFY2(unreachable, "no scale length was too short for step 2");
    // Missing callbacks: the preferred size
    QCOMPARE(internal::chooseLabelPixelSize(12, 8, 200.0, {}, gap), 12);
}

// #51 rule (b): the scale is the ratio of the effective pixel sizes (QFontInfo), so fonts set with
// setPixelSize() (pointSize() == -1) work; the application font gives exactly 1.0
void tst_LinearGauge::fontScaleFromEffectiveSize()
{
    const QFont app = QApplication::font();
    const QWidget widget; // #227: sizes at the logical DPI of the widget
    QCOMPARE(internal::fontScale(app, app, &widget), 1.0);
    const double appPx = internal::effectivePixelSize(app, &widget);
    QVERIFY(appPx > 0.0);
    // A font set by pixel size (pointSize() == -1) at twice the application font's effective size
    QFont pixel = app;
    pixel.setPixelSize(static_cast<int>(std::lround(2.0 * appPx)));
    QCOMPARE(pixel.pointSize(), -1);
    QVERIFY(std::abs(internal::fontScale(pixel, app, &widget) - 2.0) < 0.1);
    // A font set by point size, 1.5 times the application's
    QFont point = app;
    point.setPointSizeF(app.pointSizeF() * 1.5);
    QVERIFY(std::abs(internal::fontScale(point, app, &widget) - 1.5) < 0.1);
    QCOMPARE(internal::scalePixelSize(9, 1.0), 9);
    QCOMPARE(internal::scalePixelSize(9, 2.0), 18);
    QCOMPARE(internal::scalePixelSize(9, 0.05), 1);
    QCOMPARE(internal::scalePixelSize(9, std::numeric_limits<double>::quiet_NaN()), 9);
    QCOMPARE(internal::scalePointSize(7.5, 1.0), 7.5);
    QCOMPARE(internal::scalePointSize(7.5, 2.0), 15.0);
}

// #227: the ratio is measured at the logical DPI of the widget, never at the primary screen's. A QWidget stores its
// font at its DPI (when the font is set, and again on a screen change), while the application font has no device:
// on a screen of another logical DPI than the primary, the application font must still give 1.0, and a font set by
// pixel size must give its ratio to the application font at that DPI. The primary screen of the test is at 96 DPI
void tst_LinearGauge::fontScaleAtTheWidgetDpi_data()
{
    QTest::addColumn<int>("dpi");
    QTest::addRow("DPI 96") << 96;
    QTest::addRow("DPI 120") << 120;
    QTest::addRow("DPI 144") << 144;
}

void tst_LinearGauge::fontScaleAtTheWidgetDpi()
{
    QFETCH(int, dpi);
    const QFont app = QApplication::font();
    QVERIFY2(app.pointSizeF() > 0.0, "the application font of the test is set in points");
    // The application font set on a widget of that DPI (stored at the widget's DPI), and inherited by a widget
    // created before the DPI changed (stored at the DPI of its creation)
    ScreenChange::FakeScreen<QWidget> set;
    set.fakeDpi = dpi;
    QCOMPARE(set.logicalDpiY(), dpi);
    set.setFont(app);
    QCOMPARE(internal::fontScale(set.font(), app, &set), 1.0);
    ScreenChange::FakeScreen<QWidget> inherited;
    inherited.fakeDpi = dpi;
    QCOMPARE(internal::fontScale(inherited.font(), app, &inherited), 1.0);
    // A font of 12 px against the application font at that DPI (9 pt: 12, 15 and 18 px at 96, 120 and 144 DPI)
    QFont pixel = app;
    pixel.setPixelSize(12);
    const double applicationPx = app.pointSizeF() * dpi / 72.0;
    QCOMPARE(internal::fontScale(pixel, app, &set), 12.0 / applicationPx);
}

// #151: a NaN input empties the tube and bulb and hatches them, so the last valid value is never shown
void tst_LinearGauge::nanHidesLiquidAndShowsHatch_data()
{
    addTubeLayouts();
}

void tst_LinearGauge::nanHidesLiquidAndShowsHatch()
{
    QFETCH(Qt::Orientation, orientation);
    QFETCH(bool, thermometer);
    QFETCH(QSize, size);
    LinearGauge gauge;
    prepareForTube(gauge, orientation, thermometer, size);
    const QVector<QPoint> area = liquidArea(gauge);
    QVERIFY(!area.isEmpty());

    gauge.setValue(50.0);
    QVERIFY(!pixelsWhere(renderGauge(gauge), isLiquidPixel).isEmpty());
    // Before the input: no hatch
    QVERIFY2(!hatchError(renderGauge(gauge), area).isEmpty(), "a valid value is hatched");

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QVERIFY2(std::isnan(gauge.value()), qPrintable(QStringLiteral("value() = %1").arg(gauge.value())));
    const QImage invalid = renderGauge(gauge);
    QCOMPARE(pixelsWhere(invalid, isLiquidPixel).size(), 0);
    const QString hatch = hatchError(invalid, area);
    QVERIFY2(hatch.isEmpty(), qPrintable(hatch));
}

// #151: the hatch stays a visible pattern at the minimum size of the gauge
void tst_LinearGauge::hatchVisibleAtSmallSizes_data()
{
    QTest::addColumn<Qt::Orientation>("orientation");
    QTest::addColumn<bool>("thermometer");
    for (const Qt::Orientation o : {Qt::Vertical, Qt::Horizontal}) {
        for (const bool thermometer : {true, false}) {
            QTest::newRow(qPrintable(QStringLiteral("%1-%2").arg(o == Qt::Vertical ? "vertical" : "horizontal",
                                                                 thermometer ? "thermometer" : "bar")))
                << o << thermometer;
        }
    }
}

void tst_LinearGauge::hatchVisibleAtSmallSizes()
{
    QFETCH(Qt::Orientation, orientation);
    QFETCH(bool, thermometer);
    LinearGauge gauge;
    prepareForTube(gauge, orientation, thermometer, QSize(1, 1));
    gauge.resize(gauge.minimumSizeHint());
    const QVector<QPoint> area = liquidArea(gauge);
    QVERIFY(!area.isEmpty());
    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    const QString hatch = hatchError(renderGauge(gauge), area);
    QVERIFY2(hatch.isEmpty(), qPrintable(QStringLiteral("%1x%2: ").arg(gauge.width()).arg(gauge.height()) + hatch));
}

// #151: a NaN input reads "---", not the held value
void tst_LinearGauge::nanReadoutShowsDashes_data()
{
    addReadoutLayouts();
}

void tst_LinearGauge::nanReadoutShowsDashes()
{
    QFETCH(Qt::Orientation, orientation);
    QString error;
    const QFont font = readoutTestFont(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    LinearGauge gauge;
    prepareForReadout(gauge, orientation, largeReadoutFont(font));
    gauge.setValue(50.0);
    const QImage valid = renderGauge(gauge);
    const QRect box = podBox(gauge, valid);
    // The held "50.0" does not pass as "---" (it may not fit the narrow horizontal display, so its ink groups
    // are not counted)
    QVERIFY2(!dashesError(readoutInkGroups(valid, box)).isEmpty(), "\"50.0\" reads as \"---\"");

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QVERIFY2(std::isnan(gauge.value()), qPrintable(QStringLiteral("value() = %1").arg(gauge.value())));
    const QString dashes = dashesError(readoutInkGroups(renderGauge(gauge), box));
    QVERIFY2(dashes.isEmpty(), qPrintable(dashes));
}

// #151: entering the invalid state emits valueChanged(NaN) once; a repeated NaN emits nothing
void tst_LinearGauge::nanEmitsValueChangedOnce()
{
    LinearGauge gauge;
    gauge.setValue(50.0);
    QSignalSpy spy(&gauge, &LinearGauge::valueChanged);

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QCOMPARE(spy.count(), 1);
    QVERIFY(std::isnan(spy.at(0).at(0).toDouble()));

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    QCOMPARE(spy.count(), 1);

    gauge.setValue(50.0);
    QCOMPARE(spy.count(), 2);
    QCOMPARE(spy.at(1).at(0).toDouble(), 50.0);
}

// #151: a finite value above (below) the range fills the tube as the maximum (minimum) does, but the readout
// is not the one of the bound: it shows the true value
void tst_LinearGauge::outOfRangeReadoutShowsTheTrueValue_data()
{
    addReadoutLayouts();
}

void tst_LinearGauge::outOfRangeReadoutShowsTheTrueValue()
{
    QFETCH(Qt::Orientation, orientation);
    QString error;
    const QFont font = readoutTestFont(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    LinearGauge gauge;
    prepareForReadout(gauge, orientation, font);

    gauge.setValue(100.0);
    const QImage atMaximum = renderGauge(gauge);
    const QRect box = podBox(gauge, atMaximum);
    gauge.setValue(150.0);
    QCOMPARE(gauge.value(), 100.0);
    const QImage above = renderGauge(gauge);
    QCOMPARE(differingPixelsOutside(above, atMaximum, box), 0);
    QVERIFY2(above.copy(box) != atMaximum.copy(box), "the readout of 150 equals the readout of the maximum");

    gauge.setValue(0.0);
    const QImage atMinimum = renderGauge(gauge);
    gauge.setValue(-20.0);
    QCOMPARE(gauge.value(), 0.0);
    const QImage below = renderGauge(gauge);
    QCOMPARE(differingPixelsOutside(below, atMinimum, box), 0);
    QVERIFY2(below.copy(box) != atMinimum.copy(box), "the readout of -20 equals the readout of the minimum");
}

// #151: +Inf (-Inf) fills the tube as the maximum (minimum) does, with a readout that is not the bound's
void tst_LinearGauge::infiniteReadoutDiffersFromTheBound_data()
{
    addReadoutLayouts();
}

void tst_LinearGauge::infiniteReadoutDiffersFromTheBound()
{
    QFETCH(Qt::Orientation, orientation);
    QString error;
    const QFont font = readoutTestFont(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    LinearGauge gauge;
    prepareForReadout(gauge, orientation, font);

    gauge.setValue(100.0);
    const QImage atMaximum = renderGauge(gauge);
    const QRect box = podBox(gauge, atMaximum);
    gauge.setValue(std::numeric_limits<double>::infinity());
    QCOMPARE(gauge.value(), 100.0);
    const QImage plusInf = renderGauge(gauge);
    QCOMPARE(differingPixelsOutside(plusInf, atMaximum, box), 0);
    QVERIFY2(plusInf.copy(box) != atMaximum.copy(box), "the readout of +Inf equals the readout of the maximum");

    gauge.setValue(0.0);
    const QImage atMinimum = renderGauge(gauge);
    gauge.setValue(-std::numeric_limits<double>::infinity());
    QCOMPARE(gauge.value(), 0.0);
    const QImage minusInf = renderGauge(gauge);
    QCOMPARE(differingPixelsOutside(minusInf, atMinimum, box), 0);
    QVERIFY2(minusInf.copy(box) != atMinimum.copy(box), "the readout of -Inf equals the readout of the minimum");
}

// #151: a range change classifies the last input again instead of keeping the clamped value
void tst_LinearGauge::rangeChangeReclassifiesTheLastInput()
{
    LinearGauge gauge;
    gauge.setRange(0.0, 100.0);
    gauge.setValue(150.0);
    QCOMPARE(gauge.value(), 100.0);
    gauge.setRange(0.0, 200.0);
    QCOMPARE(gauge.value(), 150.0);

    gauge.setValue(std::numeric_limits<double>::quiet_NaN());
    gauge.setRange(0.0, 300.0);
    QVERIFY(std::isnan(gauge.value()));
}

// #151: the readout of an out-of-range input holds one more ink group than the same text read as a valid
// value: a triangle with one flat side and the other narrowing to the apex, painted as a shape (the test font
// has no glyph for it). One digit without decimals, so that the text is not made smaller in the narrow
// horizontal display and the ink groups of both readouts can be compared
void tst_LinearGauge::outOfRangeMarkIsAShape_data()
{
    addReadoutLayouts();
}

void tst_LinearGauge::outOfRangeMarkIsAShape()
{
    QFETCH(Qt::Orientation, orientation);
    QString error;
    const QFont font = readoutTestFont(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    struct Case {
        double input;
        bool up;
    };
    for (const Case &c : {Case{5.0, true}, Case{-5.0, false}}) {
        LinearGauge outOfRange;
        prepareForReadout(outOfRange, orientation, font);
        outOfRange.setRange(0.0, 1.0);
        outOfRange.setPrecision(0);
        outOfRange.setValue(c.input);
        const QImage marked = renderGauge(outOfRange);

        // The same text read as a valid value, on a range that holds it
        LinearGauge valid;
        prepareForReadout(valid, orientation, font);
        valid.setRange(std::min(0.0, c.input), std::max(1.0, c.input));
        valid.setPrecision(0);
        valid.setValue(c.input);
        const QImage plain = renderGauge(valid);

        const QVector<InkGroup> markedInk = readoutInkGroups(marked, podBox(outOfRange, marked));
        const QVector<InkGroup> plainInk = readoutInkGroups(plain, podBox(valid, plain));
        const QString where = QStringLiteral("input %1").arg(c.input);
        const QString triangle = triangleError(markedInk, plainInk, 1, c.up);
        QVERIFY2(triangle.isEmpty(), qPrintable(where + QStringLiteral(": ") + triangle));
    }
}

// #151
void tst_LinearGauge::valueStateAndRawValue()
{
    ValueStateTest::checkStateAndRawValue<LinearGauge>();
}

void tst_LinearGauge::valueStateSignalOrder()
{
    ValueStateTest::checkSignalOrder<LinearGauge>();
}

// #151: an out-of-range value wider than the display is drawn smaller, inside it
void tst_LinearGauge::longOutOfRangeReadoutStaysInThePod_data()
{
    addReadoutLayouts();
}

void tst_LinearGauge::longOutOfRangeReadoutStaysInThePod()
{
    QFETCH(Qt::Orientation, orientation);
    QString error;
    const QFont font = readoutTestFont(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    LinearGauge gauge;
    prepareForReadout(gauge, orientation, font);
    gauge.setPrecision(0);
    gauge.setValue(100.0);
    const QImage atMaximum = renderGauge(gauge);
    const QRect box = podBox(gauge, atMaximum);
    gauge.setValue(123456789.0);
    QCOMPARE(gauge.valueState(), ValueState::Overrange);
    const QImage image = renderGauge(gauge);

    // Same fill as the maximum, so the pixels that differ are those of the two readouts (the valid "100" fits)
    QRect drawn;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixel(x, y) != atMaximum.pixel(x, y)) {
                drawn |= QRect(x, y, 1, 1);
            }
        }
    }
    QVERIFY(!drawn.isEmpty());
    QVERIFY2(box.contains(drawn),
             qPrintable(QStringLiteral("readouts %1,%2 %3x%4 outside the display %5,%6 %7x%8")
                            .arg(drawn.x()).arg(drawn.y()).arg(drawn.width()).arg(drawn.height())
                            .arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height())));
}

// #151: the vertical display keeps the unit after "---", as after a valid value
void tst_LinearGauge::unitShownForAnInvalidInput()
{
    QString error;
    const QFont font = largeReadoutFont(readoutTestFont(&error));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVector<int> groups;
    for (const QString &unit : {QString(), QStringLiteral("88")}) {
        LinearGauge gauge;
        prepareForReadout(gauge, Qt::Vertical, font);
        gauge.setUnit(unit);
        gauge.setValue(std::numeric_limits<double>::quiet_NaN());
        const QImage image = renderGauge(gauge);
        groups << readoutInkGroups(image, podBox(gauge, image)).size();
    }
    QVERIFY2(groups.at(0) == 3 && groups.at(1) == 5,
             qPrintable(QStringLiteral("%1 ink groups without the unit, %2 with the unit \"88\"")
                            .arg(groups.at(0)).arg(groups.at(1))));
}

// #151: before the first setValue() there is no input to classify: the initial value follows the range, as
// before #151, so that configuring a range that does not hold it shows the minimum, not an out-of-range readout
void tst_LinearGauge::initialValueFollowsTheRange()
{
    LinearGauge fresh;
    fresh.resize(QSize(120, 320));
    QSignalSpy states(&fresh, &LinearGauge::valueStateChanged);
    fresh.setRange(10.0, 100.0);
    QCOMPARE(fresh.valueState(), ValueState::Valid);
    QCOMPARE(fresh.value(), 10.0);
    QCOMPARE(fresh.rawValue(), 10.0);
    QCOMPARE(states.count(), 0);

    // Drawn as the minimum given as an input
    LinearGauge given;
    given.resize(QSize(120, 320));
    given.setRange(10.0, 100.0);
    given.setValue(10.0);
    QVERIFY(renderGauge(fresh) == renderGauge(given));

    fresh.setRange(-50.0, -10.0);
    QCOMPARE(fresh.valueState(), ValueState::Valid);
    QCOMPARE(fresh.value(), -10.0);
    QCOMPARE(states.count(), 0);

    // An input given with setValue() is classified, even if it is the initial value
    LinearGauge explicitZero;
    explicitZero.setValue(0.0);
    explicitZero.setRange(10.0, 100.0);
    QCOMPARE(explicitZero.valueState(), ValueState::Underrange);
    QCOMPARE(explicitZero.rawValue(), 0.0);
    QCOMPARE(explicitZero.value(), 10.0);
}

// #227: the font ratio of rule (b) at the logical DPI of the widget (tests/FontDpiTestUtils.h)
static std::vector<FontDpi::Case<LinearGauge>> fontDpiCases()
{
    return {
        {"horizontal, 0-8000", QSize(360, 110), [](LinearGauge &g) { g.setRange(0.0, 8000.0); g.setValue(2400.0); }},
        {"vertical, 0-100", QSize(110, 300), [](LinearGauge &g) { g.setOrientation(Qt::Vertical); g.setValue(40.0); }},
    };
}

void tst_LinearGauge::applicationFontAtAnotherDpi_data()
{
    FontDpi::addScreens();
}

// #227: on a screen of another logical DPI than the primary, the application font set on the widget, or set as the
// pixel size it has at that DPI, draws and sizes it as the inherited application font
void tst_LinearGauge::applicationFontAtAnotherDpi()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    FontDpi::checkApplicationFontAtDpi(fontDpiCases(), dpr, dpi);
}

void tst_LinearGauge::widgetFontAcrossADpiChange_data()
{
    FontDpi::addScreens();
}

// #227: another font given before a change of logical DPI draws and sizes the widget as that font given after it
void tst_LinearGauge::widgetFontAcrossADpiChange()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    FontDpi::checkWidgetFontAcrossDpiChange(fontDpiCases(), dpr, dpi);
}

// #204 item 4: setMinimum() and setMaximum() give the same range in either order: a bound past the other moves it,
// keeping the span, with the effects of setRange(); a range that is not finite or has lost its span is ignored
void tst_LinearGauge::rangeOrder_data()
{
    RangeOrderTest::addRows();
}

void tst_LinearGauge::rangeOrder()
{
    const auto make = [] {
        auto w = std::make_unique<LinearGauge>();
        w->setRange(0, 100);
        w->setValue(50);
        return w;
    };
    RangeOrderTest::check<LinearGauge>(make, RangeOrderTest::Accessors<LinearGauge>{&LinearGauge::setMinimum, &LinearGauge::setMaximum, &LinearGauge::setRange, &LinearGauge::minimum, &LinearGauge::maximum, "rangeChanged"});
}

QTEST_MAIN(tst_LinearGauge)
#include "tst_LinearGauge.moc"
