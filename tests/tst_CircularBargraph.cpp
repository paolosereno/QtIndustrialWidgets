// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include <QtTest/QtTest>
#include <QtIndustrialWidgets/CircularBargraph.h>

#include "FontDpiTestUtils.h"
#include "FontTestUtils.h"
#include "ReadoutInkTestUtils.h"
#include "ScreenChangeTestUtils.h"
#include "internal/CircularBargraphTestAccess.h"
#include "internal/RasterMargin.h"

#include <memory>
#include "internal/CircularBargraphSegments.h"
#include <QtCore/QHash>
#include <QtGui/QFontMetricsF>
#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPixmap>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <vector>

using namespace QtIndustrialWidgets;
using internal::kRasterMargin; // the rasterization margin of the widgets (#226, docs/widgets.md)

namespace {

// Encodes segment states as a string ('.' Off, 'L' Lit, 'P' Peak, 'G' Ghost), index 0 first,
// so that QCOMPARE prints the whole arc on failure.
QString encodeStates(const std::vector<internal::SegmentState> &states)
{
    QString out;
    for (const internal::SegmentState st : states) {
        switch (st) {
        case internal::SegmentState::Off: out += QLatin1Char('.'); break;
        case internal::SegmentState::Lit: out += QLatin1Char('L'); break;
        case internal::SegmentState::Peak: out += QLatin1Char('P'); break;
        case internal::SegmentState::Ghost: out += QLatin1Char('G'); break;
        }
    }
    return out;
}

QString statesFor(double value, double peak, int n, bool dot, bool peakHold = true,
                  double minimum = 0.0, double maximum = 100.0,
                  internal::InputState state = internal::InputState::Valid, bool blinkOn = true)
{
    internal::SegmentInput in;
    in.state = state;
    in.blinkOn = blinkOn;
    in.value = value;
    in.minimum = minimum;
    in.maximum = maximum;
    in.peakValue = peak;
    in.segmentCount = n;
    in.dotMode = dot;
    in.peakHoldEnabled = peakHold;
    return encodeStates(internal::computeSegmentStates(in));
}

// Expected arc: `lit` Lit segments starting at `litFrom`, an optional Peak at `peakAt`.
QString arc(int n, int litFrom, int lit, int peakAt = -1)
{
    QString out(n, QLatin1Char('.'));
    for (int i = litFrom; i < litFrom + lit; ++i) {
        out[i] = QLatin1Char('L');
    }
    if (peakAt >= 0) {
        out[peakAt] = QLatin1Char('P');
    }
    return out;
}

// Counts pixels exactly equal to `color` (antialiased edges are blends, never exact).
int countExact(const QImage &img, const QColor &color)
{
    const QRgb target = color.rgb();
    int count = 0;
    for (int y = 0; y < img.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if ((line[x] | 0xff000000u) == target && qAlpha(line[x]) == 255) {
                ++count;
            }
        }
    }
    return count;
}

QImage grabImage(CircularBargraph &w)
{
    return w.grab().toImage().convertToFormat(QImage::Format_ARGB32);
}

// Distinct, fully opaque colors so that a sampled pixel identifies its segment state.
const QColor kNormal(0, 200, 0);
const QColor kWarning(230, 180, 0);
const QColor kError(220, 0, 0);
const QColor kPeak(255, 0, 255);
const QColor kGhost(40, 40, 40);
const QColor kDial(10, 10, 60);
const QColor kSentinel(1, 2, 3); // image background: "nothing painted here"

void applyTestColors(CircularBargraph &w)
{
    w.setNormalColor(kNormal);
    w.setWarningColor(kWarning);
    w.setErrorColor(kError);
    w.setPeakColor(kPeak);
    w.setGhostColor(kGhost);
    w.setDialColor(kDial);
    w.setDigitalDisplayVisible(false);
    w.setPeakHoldTimeMs(1000000); // no decay while a test runs
}

// Renders the widget alone (no background) into an image of the given device pixel ratio.
QImage renderAt(CircularBargraph &w, qreal dpr)
{
    QImage img((QSizeF(w.size()) * dpr).toSize(), QImage::Format_ARGB32);
    img.setDevicePixelRatio(dpr);
    img.fill(kSentinel);
    w.render(&img, QPoint(), QRegion(), QWidget::DrawChildren);
    return img;
}

// Expected dimmed tint of an unlit segment, recomputed here: 25 % zone color over ghost.
QColor expectedTint(const QColor &zone)
{
    const auto mix = [](int z, int g) { return qRound(0.25 * z + 0.75 * g); };
    return QColor(mix(zone.red(), kGhost.red()), mix(zone.green(), kGhost.green()),
                  mix(zone.blue(), kGhost.blue()));
}

bool near(const QColor &a, const QColor &b)
{
    return std::abs(a.red() - b.red()) <= 1 && std::abs(a.green() - b.green()) <= 1
        && std::abs(a.blue() - b.blue()) <= 1 && a.alpha() == 255;
}

// 'N'/'W'/'E' lit zone color, 'n'/'w'/'e' dimmed tint of that zone, 'P' peak,
// 'G' plain ghost (Invalid), '?' anything else.
QChar classify(const QColor &c)
{
    if (c == kPeak) return QLatin1Char('P');
    if (c == kNormal) return QLatin1Char('N');
    if (c == kWarning) return QLatin1Char('W');
    if (c == kError) return QLatin1Char('E');
    if (c == kGhost) return QLatin1Char('G');
    if (near(c, expectedTint(kNormal))) return QLatin1Char('n');
    if (near(c, expectedTint(kWarning))) return QLatin1Char('w');
    if (near(c, expectedTint(kError))) return QLatin1Char('e');
    return QLatin1Char('?');
}

// Samples the color at the centre of every segment and classifies it. The geometry is
// recomputed here from the documented layout (0 deg = 12 o'clock, clockwise; segment i spans
// [start + i*step, start + (i+1)*step]; ring between 0.66 and 0.90 of radius = side/2 - 4),
// independently of the painting code.
QString sampleSegments(const QImage &img, const CircularBargraph &w)
{
    const double dpr = img.devicePixelRatio();
    const double side = std::min(w.width(), w.height());
    const double cx = w.width() * 0.5;
    const double cy = w.height() * 0.5;
    const double rMid = (side * 0.5 - 4.0) * (0.90 + 0.66) * 0.5;
    const int n = w.segmentCount();
    const double step = w.spanAngle() / n;

    QString out;
    for (int i = 0; i < n; ++i) {
        const double ang = w.startAngle() + (i + 0.5) * step;
        const double rad = (ang - 90.0) * 3.14159265358979323846 / 180.0;
        const int px = static_cast<int>(std::floor((cx + rMid * std::cos(rad)) * dpr));
        const int py = static_cast<int>(std::floor((cy + rMid * std::sin(rad)) * dpr));
        out += classify(img.pixelColor(px, py));
    }
    return out;
}

// Zone letter of every segment of `w`, recomputed here from the documented rule: the zone
// containing the segment centre (>= threshold belongs to the upper zone).
QString expectedZones(const CircularBargraph &w)
{
    QString out;
    const int n = w.segmentCount();
    for (int i = 0; i < n; ++i) {
        const double c = w.minimum() + (i + 0.5) * (w.maximum() - w.minimum()) / n;
        out += (c >= w.errorThreshold()) ? QLatin1Char('E')
             : (c >= w.warningThreshold()) ? QLatin1Char('W') : QLatin1Char('N');
    }
    return out;
}

// Turns a state arc ('.', 'L', 'P', 'G') into the expected pixel classification of `w`.
QString expectedPixels(const CircularBargraph &w, const QString &stateArc)
{
    const QString zones = expectedZones(w);
    QString out = stateArc;
    for (int i = 0; i < out.size(); ++i) {
        if (out[i] == QLatin1Char('L')) {
            out[i] = zones[i];
        } else if (out[i] == QLatin1Char('.')) {
            out[i] = zones[i].toLower();
        }
    }
    return out;
}

// True if every pixel outside the logical rectangle `inside` still holds the sentinel.
bool untouchedOutside(const QImage &img, const QRectF &inside)
{
    const double dpr = img.devicePixelRatio();
    const QRectF dev(inside.topLeft() * dpr, inside.size() * dpr);
    const QRgb sentinel = kSentinel.rgb();
    for (int y = 0; y < img.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (dev.contains(QPointF(x + 0.5, y + 0.5))) {
                continue;
            }
            if (line[x] != sentinel) {
                return false;
            }
        }
    }
    return true;
}


// #167: the readout ink (value, state indicator and unit): the pixels that change when textColor() goes from
// transparent to pure magenta. The two renders are taken without running the event loop, so a blinking end
// segment cannot change between them
QVector<QPoint> readoutInk(CircularBargraph &b)
{
    b.setTextColor(QColor(255, 0, 255, 0));
    const QImage without = b.grab().toImage().convertToFormat(QImage::Format_ARGB32);
    b.setTextColor(QColor(255, 0, 255));
    const QImage with = b.grab().toImage().convertToFormat(QImage::Format_ARGB32);
    QVector<QPoint> ink;
    for (int y = 0; y < with.height(); ++y) {
        for (int x = 0; x < with.width(); ++x) {
            if (with.pixel(x, y) != without.pixel(x, y)) {
                ink.push_back(QPoint(x, y));
            }
        }
    }
    return ink;
}

// As in CircularBargraph::paintEvent(): the pod well is a circle of 0.9 x the inner radius of the segments, which
// start at 0.66 x the radius; ink inside it covers no segment
struct Pod {
    QPointF centre; // device px
    double radius;  // device px
};

Pod podOf(CircularBargraph &b)
{
    const qreal dpr = b.grab().devicePixelRatio();
    const double radius = std::min(b.width(), b.height()) / 2.0 - 4.0;
    return {QPointF(b.width() * 0.5 * dpr, b.height() * 0.5 * dpr), radius * 0.66 * 0.90 * dpr};
}

// Empty when every ink pixel lies inside the pod
QString inkOutsidePod(const QVector<QPoint> &ink, const Pod &pod)
{
    int outside = 0;
    double farthest = 0.0;
    for (const QPoint &p : ink) {
        const double r = std::hypot(p.x() + 0.5 - pod.centre.x(), p.y() + 0.5 - pod.centre.y());
        farthest = std::max(farthest, r);
        outside += r > pod.radius ? 1 : 0;
    }
    if (outside == 0) {
        return {};
    }
    return QStringLiteral("%1 of %2 readout pixels outside the pod (radius %3 px), the farthest at %4 px")
        .arg(outside).arg(ink.size()).arg(pod.radius, 0, 'f', 1).arg(farthest, 0, 'f', 1);
}

// #64: the widget font of a row: the application font, or the application font 1.5 or 2 times larger (rule (b))
QFont rowFont(const QString &fontName)
{
    if (fontName == QLatin1String("1.5x font")) return FontTest::scaledFont(1.5);
    if (fontName == QLatin1String("2x font")) return FontTest::scaledFont(2.0);
    return QApplication::font();
}

// The sizes from the smallest supported one, minimumSizeHint() (from the widget font), up. #64: also with the
// application font 1.5 and 2 times larger, on square widgets and, at some of the sizes, on wide and tall ones (the
// dial takes the shorter side)
void addReadoutRows(bool stateOnly)
{
    QTest::addColumn<QString>("fontName");
    QTest::addColumn<QString>("shape");
    QTest::addColumn<int>("side");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("precision");
    QTest::addColumn<double>("value");
    QTest::addColumn<QString>("unit");
    constexpr double inf = std::numeric_limits<double>::infinity();
    struct Case {
        const char *name;
        double maximum;
        int precision;
        double value;
    };
    const Case states[] = {{"invalid", 100.0, 1, std::numeric_limits<double>::quiet_NaN()},
                           {"overrange", 100.0, 1, 120.0},
                           {"overrange +inf", 100.0, 1, inf},
                           {"underrange", 100.0, 1, -10.0},
                           {"underrange -inf", 100.0, 1, -inf},
                           {"overrange wide", 10000.0, 2, 12000.0}};
    const Case valid[] = {{"valid", 100.0, 1, 50.0}, {"valid wide", 10000.0, 2, 10000.0}};
    for (const char *font : {"application", "1.5x font", "2x font"}) {
        CircularBargraph probe;
        probe.setFont(rowFont(QString::fromLatin1(font)));
        const int minimum = probe.minimumSizeHint().width();
        for (const char *shape : {"square", "wide", "tall"}) {
            const bool square = qstrcmp(shape, "square") == 0;
            if (!square && qstrcmp(font, "application") == 0) {
                continue;
            }
            QVector<int> sides;
            const std::vector<int> grid = square ? std::vector<int>{minimum, minimum + 1, minimum + 2, minimum + 4,
                                                                    minimum + 6, 60, 80, 120, 260, 400}
                                                 : std::vector<int>{minimum, minimum + 5, 120, 400};
            for (const int side : grid) {
                if (side >= minimum && !sides.contains(side)) {
                    sides.push_back(side);
                }
            }
            const QString prefix = qstrcmp(font, "application") == 0
                ? QString()
                : QStringLiteral("%1, %2, ").arg(QLatin1String(font), QLatin1String(shape));
            for (const int side : sides) {
                // A long unit does not fit in the smaller pods and is left out there
                for (const QString &unit : {QString(), QStringLiteral("%"), QStringLiteral("rpm x1000")}) {
                    const char *u = unit.isEmpty() ? "no unit" : (unit.size() == 1 ? "unit" : "long unit");
                    const auto addRow = [&](const Case &c) {
                        QTest::newRow(qPrintable(QStringLiteral("%1%2 px, %3, %4").arg(prefix).arg(side)
                                                     .arg(QLatin1String(u), QLatin1String(c.name))))
                            << QString::fromLatin1(font) << QString::fromLatin1(shape) << side << c.maximum
                            << c.precision << c.value << unit;
                    };
                    for (const Case &c : states) {
                        addRow(c);
                    }
                    if (!stateOnly) {
                        for (const Case &c : valid) {
                            addRow(c);
                        }
                    }
                }
            }
        }
    }
}

// The bargraph of a readout row: \a side x \a side, or (#64) twice as wide or twice as tall, with the font of the row
void prepareReadout(CircularBargraph &b, int side, double maximum, int precision, double value, const QString &unit,
                    const QString &fontName = QStringLiteral("application"), const QString &shape = QStringLiteral("square"))
{
    if (fontName != QLatin1String("application")) {
        b.setFont(rowFont(fontName));
    }
    b.setRange(0.0, maximum);
    b.setPrecision(precision);
    b.setUnit(unit);
    b.setValue(value);
    if (shape == QLatin1String("wide")) {
        b.resize(2 * side, side);
    } else if (shape == QLatin1String("tall")) {
        b.resize(side, 2 * side);
    } else {
        b.resize(side, side);
    }
}

// The ink rows split at their largest vertical gap (more than one row): the value line above, the unit below
struct Bands {
    QRect value;
    QRect unit;
};
Bands splitBands(const QVector<QPoint> &ink)
{
    QVector<int> rows;
    for (const QPoint &p : ink) {
        rows.push_back(p.y());
    }
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    int split = rows.last() + 1;
    int gap = 1;
    for (int i = 1; i < rows.size(); ++i) {
        if (rows[i] - rows[i - 1] > gap) {
            gap = rows[i] - rows[i - 1];
            split = rows[i];
        }
    }
    Bands bands;
    for (const QPoint &p : ink) {
        QRect &box = p.y() < split ? bands.value : bands.unit;
        box |= QRect(p, QSize(1, 1));
    }
    return bands;
}

// The value font of the readout at 7 pt, the floor (#167)
QFont sevenPointValueFont(const QWidget &w)
{
    QFont f = w.font();
    f.setBold(true);
    f.setPointSizeF(7.0);
    return f;
}

// The ink box, in device px, of a readout line drawn at 7 pt on the dial colour of the tests (subpixel antialiasing
// at DPR 1, as the bargraph draws it): see ReadoutInk::smallestLineInk(). The reference the readout is measured
// against, without any slack
QSize sevenPointLineInk(const QString &text, bool triangle, const QWidget &w, qreal dpr)
{
    return ReadoutInk::smallestLineInk(text, triangle, sevenPointValueFont(w), w, dpr, QColor(28, 32, 40));
}


// #64: the readout of \a b as its paint at \a side x \a side lays it out (test hook)
CircularBargraphReadout readoutAtSide(CircularBargraph &b, int side)
{
    b.resize(side, side);
    (void)b.grab();
    return internal::CircularBargraphTestAccess::readout(b);
}

// #64: the sides from \a from up: every side to 400 px, then every 5 px to 700
std::vector<int> sidesFrom(int from)
{
    std::vector<int> sides;
    for (int side = from; side <= 700; side += side < 400 ? 1 : 5) sides.push_back(side);
    return sides;
}

// #64: the ink boxes of a line of the readout as laid out (test hook), in logical px of the widget: its text, from the
// metrics of its font on \a device (tightBoundingRect()), and its triangle
std::vector<QRectF> lineInk(const CircularBargraphReadoutLine &line, const QPaintDevice *device)
{
    std::vector<QRectF> boxes;
    if (!line.triangle.isEmpty()) boxes.push_back(line.triangle);
    if (!line.text.isEmpty()) {
        boxes.push_back(QFontMetricsF(line.font, device).tightBoundingRect(line.text).translated(line.origin));
    }
    return boxes;
}

// #64: the height of the glyphs of a line of the readout (tightBoundingRect() of its text, logical px)
double glyphHeight(const CircularBargraphReadoutLine &line, const QPaintDevice *device)
{
    return line.text.isEmpty() ? 0.0 : QFontMetricsF(line.font, device).tightBoundingRect(line.text).height();
}

// #64: the configurations of the tests against the application font
struct FontCase {
    const char *name;
    double maximum;
    int precision;
    double value;
    const char *unit;
};

void addLargerFontRows()
{
    QTest::addColumn<double>("factor");
    QTest::addColumn<double>("maximum");
    QTest::addColumn<int>("precision");
    QTest::addColumn<double>("value");
    QTest::addColumn<QString>("unit");
    const FontCase cases[] = {{"default", 100.0, 1, 0.0, "%"},
                              {"50.0 %", 100.0, 1, 50.0, "%"},
                              {"0-10000, 2 decimals", 10000.0, 2, 10000.0, "%"},
                              {"0-8000 RPM", 8000.0, 0, 2400.0, "RPM"},
                              {"long unit", 100.0, 1, 50.0, "rpm x1000"},
                              {"invalid", 100.0, 1, std::numeric_limits<double>::quiet_NaN(), "%"},
                              {"overrange", 100.0, 1, 120.0, "%"},
                              {"overrange wide", 10000.0, 2, 12000.0, "%"},
                              {"underrange -inf", 100.0, 1, -std::numeric_limits<double>::infinity(), "%"}};
    for (const double factor : {1.5, 2.0}) {
        for (const FontCase &c : cases) {
            QTest::addRow("%gx font, %s", factor, c.name)
                << factor << c.maximum << c.precision << c.value << QString::fromLatin1(c.unit);
        }
    }
}

} // namespace

class tst_CircularBargraph : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void screenChangeOfAVisibleCircularBargraph_data();
    void screenChangeOfAVisibleCircularBargraph();
    void readoutFollowsTheWidgetFont();
    void textsNeverSmallerWithALargerFont_data();
    void textsNeverSmallerWithALargerFont();
    void readoutLaidOutInsideThePod_data();
    void readoutLaidOutInsideThePod();
    void applicationFontAtAnotherDpi_data();
    void applicationFontAtAnotherDpi();
    void widgetFontAcrossADpiChange_data();
    void widgetFontAcrossADpiChange();
    void defaultValues();
    void settersAndClamping();
    void signalEmission();
    void nanAndInfinityResilience();
    void displayModes();
    void peakHoldAndDecay();
    void digitalDisplay();
    void extremeResizing();
    void offscreenRendering();
    void segmentStatesAtMinimum();
    void segmentStatesAtMaximum();
    void segmentStatesIntermediate();
    void segmentStatesPeak();
    void noPeakSegmentAtMinimum();
    void peakFollowsValueWhenHoldDisabled();
    void peakHoldThenMonotonicDecay();
    void peakDecayStartsAtHoldEndWithoutJump();
    void valueStateTransitions();
    void rawValueAndRangeRecompute();
    void peakInInvalidState();
    void segmentStatesOutOfRangeAndInvalid();
    void readoutText();
    void invalidStatePixels();
    void outOfRangeEndSegmentBlinks_data();
    void outOfRangeEndSegmentBlinks();
    void segmentZonesByPosition();
    void unlitTintColor();
    void zoneColorsByPositionPixels();
    void peakDecayStepIndependentOfFma();
    void thresholdsStayOrdered();
    void thresholdsOrderIndependent();
    void pixelColorAtSegmentCenters_data();
    void pixelColorAtSegmentCenters();
    void stateIndicatorInsideThePod_data();
    void stateIndicatorInsideThePod();
    void readoutNeverCoversTheSegments_data();
    void readoutNeverCoversTheSegments();
    void readoutNeverBelowSevenPoints_data();
    void readoutNeverBelowSevenPoints();
    void minimumSizeHintFitsTheStateIndicators();
    void outOfRangeReadoutShowsTheInput();
    void podDrawnAtEverySize_data();
    void podDrawnAtEverySize();
};

void tst_CircularBargraph::defaultValues()
{
    CircularBargraph bargraph;
    QCOMPARE(bargraph.minimum(), 0.0);
    QCOMPARE(bargraph.maximum(), 100.0);
    QCOMPARE(bargraph.value(), 0.0);
    QCOMPARE(bargraph.segmentCount(), 24);
    QCOMPARE(bargraph.startAngle(), -135.0);
    QCOMPARE(bargraph.spanAngle(), 270.0);
    QCOMPARE(bargraph.displayMode(), CircularBargraph::DisplayMode::Bar);
    QCOMPARE(bargraph.warningThreshold(), 70.0);
    QCOMPARE(bargraph.errorThreshold(), 85.0);
    QCOMPARE(bargraph.isPeakHoldEnabled(), true);
    QCOMPARE(bargraph.peakHoldTimeMs(), 1200);
    QCOMPARE(bargraph.isDigitalDisplayVisible(), true);
    QCOMPARE(bargraph.precision(), 1);
    QCOMPARE(bargraph.unit(), QStringLiteral("%"));
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Valid);
    QCOMPARE(bargraph.rawValue(), 0.0);
}

void tst_CircularBargraph::settersAndClamping()
{
    CircularBargraph bargraph;
    bargraph.setRange(10.0, 50.0);
    QCOMPARE(bargraph.minimum(), 10.0);
    QCOMPARE(bargraph.maximum(), 50.0);

    // Below minimum clamp
    bargraph.setValue(5.0);
    QCOMPARE(bargraph.value(), 10.0);

    // Above maximum clamp
    bargraph.setValue(60.0);
    QCOMPARE(bargraph.value(), 50.0);

    // Valid intermediate value
    bargraph.setValue(30.0);
    QCOMPARE(bargraph.value(), 30.0);

    // Inverted range rejection
    bargraph.setRange(80.0, 20.0);
    QCOMPARE(bargraph.minimum(), 10.0);
    QCOMPARE(bargraph.maximum(), 50.0);

    // Segment count
    bargraph.setSegmentCount(32);
    QCOMPARE(bargraph.segmentCount(), 32);
    bargraph.setSegmentCount(2); // Too small (< 4), must be rejected
    QCOMPARE(bargraph.segmentCount(), 32);

    // Span angle
    bargraph.setSpanAngle(180.0);
    QCOMPARE(bargraph.spanAngle(), 180.0);
    bargraph.setSpanAngle(-10.0); // Invalid <= 0
    QCOMPARE(bargraph.spanAngle(), 180.0);
    bargraph.setSpanAngle(400.0); // Invalid > 360
    QCOMPARE(bargraph.spanAngle(), 180.0);
}

void tst_CircularBargraph::signalEmission()
{
    CircularBargraph bargraph;
    QSignalSpy spyValue(&bargraph, &CircularBargraph::valueChanged);
    QSignalSpy spyRange(&bargraph, &CircularBargraph::rangeChanged);
    QSignalSpy spyThreshold(&bargraph, &CircularBargraph::thresholdChanged);
    QSignalSpy spyAppearance(&bargraph, &CircularBargraph::appearanceChanged);

    // 1. Value change
    bargraph.setValue(45.0);
    QCOMPARE(spyValue.count(), 1);
    QCOMPARE(spyValue.takeFirst().at(0).toDouble(), 45.0);

    // Duplicate value must not emit signal
    bargraph.setValue(45.0);
    QCOMPARE(spyValue.count(), 0);

    // 2. Range change
    bargraph.setRange(0.0, 200.0);
    QCOMPARE(spyRange.count(), 1);
    auto rangeArgs = spyRange.takeFirst();
    QCOMPARE(rangeArgs.at(0).toDouble(), 0.0);
    QCOMPARE(rangeArgs.at(1).toDouble(), 200.0);

    // 3. Threshold change
    bargraph.setWarningThreshold(140.0);
    QCOMPARE(spyThreshold.count(), 1);
    bargraph.setErrorThreshold(180.0);
    QCOMPARE(spyThreshold.count(), 2);

    // 4. Appearance change on visual setters
    spyAppearance.clear();
    bargraph.setSegmentCount(48);
    QCOMPARE(spyAppearance.count(), 1);
    bargraph.setDisplayMode(CircularBargraph::DisplayMode::Dot);
    QCOMPARE(spyAppearance.count(), 2);
}

void tst_CircularBargraph::nanAndInfinityResilience()
{
    CircularBargraph bargraph;
    bargraph.setRange(0.0, 100.0);
    bargraph.setValue(42.0);
    QCOMPARE(bargraph.value(), 42.0);

    // NaN: Invalid, value() is NaN
    bargraph.setValue(std::numeric_limits<double>::quiet_NaN());
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Invalid);
    QVERIFY(std::isnan(bargraph.value()));

    // Positive infinity saturates to maximum (Overrange)
    bargraph.setValue(std::numeric_limits<double>::infinity());
    QCOMPARE(bargraph.value(), 100.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Overrange);

    // Negative infinity saturates to minimum (Underrange)
    bargraph.setValue(-std::numeric_limits<double>::infinity());
    QCOMPARE(bargraph.value(), 0.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Underrange);

    // Non-finite range bounds rejected
    bargraph.setRange(std::numeric_limits<double>::quiet_NaN(), 100.0);
    QCOMPARE(bargraph.minimum(), 0.0);
    bargraph.setRange(0.0, std::numeric_limits<double>::infinity());
    QCOMPARE(bargraph.maximum(), 100.0);
}

void tst_CircularBargraph::displayModes()
{
    CircularBargraph bargraph;
    applyTestColors(bargraph);
    bargraph.resize(220, 220);
    bargraph.setValue(50.0); // n = 12 of 24
    QCOMPARE(bargraph.displayMode(), CircularBargraph::DisplayMode::Bar);
    QCOMPARE(sampleSegments(renderAt(bargraph, 1.0), bargraph), expectedPixels(bargraph, arc(24, 0, 12)));

    // Dot: a single cursor segment, the last one the bar would light.
    bargraph.setDisplayMode(CircularBargraph::DisplayMode::Dot);
    QCOMPARE(bargraph.displayMode(), CircularBargraph::DisplayMode::Dot);
    QCOMPARE(sampleSegments(renderAt(bargraph, 1.0), bargraph), expectedPixels(bargraph, arc(24, 11, 1)));

    // Dot at the minimum still shows the cursor (zone color, not peak color).
    bargraph.setValue(0.0);
    bargraph.resetPeak();
    QCOMPARE(sampleSegments(renderAt(bargraph, 1.0), bargraph), expectedPixels(bargraph, arc(24, 0, 1)));

    bargraph.setDisplayMode(CircularBargraph::DisplayMode::Bar);
    QCOMPARE(bargraph.displayMode(), CircularBargraph::DisplayMode::Bar);
    QCOMPARE(sampleSegments(renderAt(bargraph, 1.0), bargraph), expectedPixels(bargraph, arc(24, 0, 0)));
}

void tst_CircularBargraph::peakHoldAndDecay()
{
    CircularBargraph bargraph;
    bargraph.setRange(0.0, 100.0);
    bargraph.setPeakHoldEnabled(true);

    bargraph.setValue(80.0);
    QCOMPARE(bargraph.peakValue(), 80.0);

    // Value drops, peak stays at 80.0
    bargraph.setValue(30.0);
    QCOMPARE(bargraph.value(), 30.0);
    QCOMPARE(bargraph.peakValue(), 80.0);

    // Manual reset returns peak to current value
    bargraph.resetPeak();
    QCOMPARE(bargraph.peakValue(), 30.0);

    // Disabling peak hold resets peak value
    bargraph.setValue(90.0);
    QCOMPARE(bargraph.peakValue(), 90.0);
    bargraph.setValue(50.0);
    bargraph.setPeakHoldEnabled(false);
    QCOMPARE(bargraph.peakValue(), 50.0);
}

void tst_CircularBargraph::digitalDisplay()
{
    CircularBargraph bargraph;
    bargraph.setPrecision(2);
    QCOMPARE(bargraph.precision(), 2);

    bargraph.setUnit(QStringLiteral("bar"));
    QCOMPARE(bargraph.unit(), QStringLiteral("bar"));

    bargraph.setDigitalDisplayVisible(false);
    QCOMPARE(bargraph.isDigitalDisplayVisible(), false);
}

void tst_CircularBargraph::extremeResizing()
{
    CircularBargraph bargraph;
    applyTestColors(bargraph);
    bargraph.setValue(50.0); // n = 12 of 24
    const qreal dpr = bargraph.devicePixelRatioF();

    // Too small to hold the ring (radius = side/2 - 4 <= 6): nothing is painted.
    const QList<QSize> tooSmall = {QSize(0, 0), QSize(1, 1), QSize(2, 2), QSize(4, 4),
                                   QSize(20, 20), QSize(10, 1000), QSize(1000, 10)};
    for (const QSize &sz : tooSmall) {
        bargraph.resize(sz);
        QCOMPARE(bargraph.size(), sz);
        const QImage img = renderAt(bargraph, dpr);
        QVERIFY2(untouchedOutside(img, QRectF()),
                 qPrintable(QStringLiteral("painted at %1x%2").arg(sz.width()).arg(sz.height())));
    }

    // Drawable sizes: the dial is painted, and only inside the centred square. Above 100 px
    // the segments are large enough for their centre pixel to be solid: check every state.
    const QList<QSize> drawable = {QSize(40, 1000), QSize(1000, 40), QSize(120, 1000),
                                   QSize(1000, 120), QSize(200, 200), QSize(3840, 2160)};
    for (const QSize &sz : drawable) {
        bargraph.resize(sz);
        QCOMPARE(bargraph.size(), sz);
        const QImage img = renderAt(bargraph, dpr);
        const double side = std::min(sz.width(), sz.height());
        const QRectF square((sz.width() - side) * 0.5, (sz.height() - side) * 0.5, side, side);
        const QString where = QStringLiteral("%1x%2").arg(sz.width()).arg(sz.height());
        QVERIFY2(!untouchedOutside(img, QRectF()), qPrintable(QStringLiteral("nothing painted at ") + where));
        QVERIFY2(untouchedOutside(img, square), qPrintable(QStringLiteral("painted outside the dial at ") + where));
        if (side >= 100) {
            QCOMPARE(sampleSegments(img, bargraph), expectedPixels(bargraph, arc(24, 0, 12)));
        }
    }
}

void tst_CircularBargraph::offscreenRendering()
{
    CircularBargraph bargraph;
    applyTestColors(bargraph);
    bargraph.setRange(0.0, 100.0);
    bargraph.setWarningThreshold(60.0);
    bargraph.setErrorThreshold(80.0);
    bargraph.resize(200, 200);

    for (const qreal dpr : {1.0, 2.0}) {
        bargraph.resetPeak();
        bargraph.setValue(75.0); // warning zone, n = 18 of 24
        QImage img = renderAt(bargraph, dpr);
        QCOMPARE(img.size(), QSize(200, 200) * dpr);
        QCOMPARE(sampleSegments(img, bargraph), expectedPixels(bargraph, arc(24, 0, 18)));

        bargraph.setValue(85.0); // error zone, n = round(20.4) = 20
        img = renderAt(bargraph, dpr);
        QCOMPARE(sampleSegments(img, bargraph), expectedPixels(bargraph, arc(24, 0, 20)));

        bargraph.setValue(40.0); // normal zone, n = round(9.6) = 10, held peak at 85 -> idx 19
        img = renderAt(bargraph, dpr);
        QCOMPARE(sampleSegments(img, bargraph), expectedPixels(bargraph, arc(24, 0, 10, 19)));
    }
}

void tst_CircularBargraph::pixelColorAtSegmentCenters_data()
{
    QTest::addColumn<int>("segments");
    QTest::addColumn<double>("startAngle");
    QTest::addColumn<double>("spanAngle");
    QTest::addColumn<bool>("dot");
    QTest::addColumn<double>("peak");
    QTest::addColumn<double>("value");
    QTest::addColumn<QString>("expected");

    QTest::newRow("bar24-270-normal-peak") << 24 << -135.0 << 270.0 << false << 80.0 << 50.0
        << arc(24, 0, 12, 18);
    QTest::newRow("bar16-180-warning") << 16 << -90.0 << 180.0 << false << 75.0 << 75.0
        << arc(16, 0, 12);
    QTest::newRow("bar32-360-error-peak") << 32 << 0.0 << 360.0 << false << 100.0 << 90.0
        << arc(32, 0, 29, 31);
    QTest::newRow("bar24-full-error") << 24 << -135.0 << 270.0 << false << 100.0 << 100.0
        << arc(24, 0, 24);
    QTest::newRow("bar48-minimum") << 48 << -135.0 << 270.0 << false << 0.0 << 0.0
        << arc(48, 0, 0);
    QTest::newRow("dot24-270-peak") << 24 << -135.0 << 270.0 << true << 50.0 << 30.0
        << arc(24, 6, 1, 11);
    QTest::newRow("dot48-minimum") << 48 << -135.0 << 270.0 << true << 0.0 << 0.0
        << arc(48, 0, 1);
    QTest::newRow("dot16-180-error") << 16 << -90.0 << 180.0 << true << 95.0 << 95.0
        << arc(16, 14, 1); // n = round(15.2) = 15
}

void tst_CircularBargraph::pixelColorAtSegmentCenters()
{
    QFETCH(int, segments);
    QFETCH(double, startAngle);
    QFETCH(double, spanAngle);
    QFETCH(bool, dot);
    QFETCH(double, peak);
    QFETCH(double, value);
    QFETCH(QString, expected);

    CircularBargraph bargraph; // thresholds 70 / 85
    applyTestColors(bargraph);
    bargraph.setSegmentCount(segments);
    bargraph.setStartAngle(startAngle);
    bargraph.setSpanAngle(spanAngle);
    bargraph.setDisplayMode(dot ? CircularBargraph::DisplayMode::Dot : CircularBargraph::DisplayMode::Bar);
    bargraph.resize(240, 240);
    bargraph.setValue(peak);
    bargraph.setValue(value);

    QCOMPARE(sampleSegments(renderAt(bargraph, bargraph.devicePixelRatioF()), bargraph),
             expectedPixels(bargraph, expected));
}

void tst_CircularBargraph::segmentStatesAtMinimum()
{
    // Bar: value and peak at minimum -> nothing lit, no peak segment.
    QCOMPARE(statesFor(0.0, 0.0, 24, false), arc(24, 0, 0));
    QCOMPARE(statesFor(0.0, 0.0, 24, false, false), arc(24, 0, 0));
    QCOMPARE(statesFor(-5.0, -5.0, 16, false, true, -5.0, 5.0), arc(16, 0, 0));

    // Dot: a valid value always lights one segment, in the zone color (Lit, not Peak).
    QCOMPARE(statesFor(0.0, 0.0, 24, true), arc(24, 0, 1));
    QCOMPARE(statesFor(0.0, 0.0, 24, true, false), arc(24, 0, 1));
}

void tst_CircularBargraph::segmentStatesAtMaximum()
{
    QCOMPARE(statesFor(100.0, 100.0, 24, false), arc(24, 0, 24));
    QCOMPARE(statesFor(100.0, 100.0, 24, true), arc(24, 23, 1));
    QCOMPARE(statesFor(5.0, 5.0, 16, false, true, -5.0, 5.0), arc(16, 0, 16));
}

void tst_CircularBargraph::segmentStatesIntermediate()
{
    // Bar: n = round(f * N) lit segments.
    QCOMPARE(statesFor(50.0, 50.0, 24, false), arc(24, 0, 12));
    QCOMPARE(statesFor(10.0, 10.0, 24, false), arc(24, 0, 2));   // 2.4
    QCOMPARE(statesFor(2.5, 2.5, 24, false), arc(24, 0, 1));     // 0.6
    QCOMPARE(statesFor(1.0, 1.0, 24, false), arc(24, 0, 0));     // 0.24
    QCOMPARE(statesFor(75.0, 75.0, 16, false), arc(16, 0, 12));

    // Dot: the last segment the bar would light, max(n - 1, 0).
    QCOMPARE(statesFor(50.0, 50.0, 24, true), arc(24, 11, 1));
    QCOMPARE(statesFor(30.0, 30.0, 24, true), arc(24, 6, 1));    // n = round(7.2) = 7
    QCOMPARE(statesFor(1.0, 1.0, 24, true), arc(24, 0, 1));      // n = 0
    QCOMPARE(statesFor(75.0, 75.0, 16, true), arc(16, 11, 1));
}

void tst_CircularBargraph::segmentStatesPeak()
{
    // Peak segment = last segment the bar would light for the peak value: 50% -> 12/24.
    QCOMPARE(statesFor(30.0, 50.0, 24, false), arc(24, 0, 7, 11));
    QCOMPARE(statesFor(50.0, 80.0, 24, false), arc(24, 0, 12, 18)); // round(19.2) = 19
    QCOMPARE(statesFor(0.0, 100.0, 24, false), arc(24, 0, 0, 23));

    // Peak at or below the bar top is not drawn.
    QCOMPARE(statesFor(50.0, 50.0, 24, false), arc(24, 0, 12));
    QCOMPARE(statesFor(50.0, 51.0, 24, false), arc(24, 0, 12));     // round(12.24) = 12

    // Peak hold disabled: never a peak segment.
    QCOMPARE(statesFor(30.0, 50.0, 24, false, false), arc(24, 0, 7));

    // Dot: peak drawn only above the dot; the dot keeps its zone color.
    QCOMPARE(statesFor(30.0, 50.0, 24, true), arc(24, 6, 1, 11));
    QCOMPARE(statesFor(0.0, 3.0, 24, true), arc(24, 0, 1));         // round(0.72) = 1 -> idx 0 == dot
    QCOMPARE(statesFor(0.0, 10.0, 24, true), arc(24, 0, 1, 1));     // round(2.4) = 2 -> idx 1
}

void tst_CircularBargraph::noPeakSegmentAtMinimum()
{
    CircularBargraph bargraph;
    bargraph.setDigitalDisplayVisible(false);
    bargraph.setPeakColor(QColor(255, 0, 255));
    bargraph.setPeakHoldEnabled(true);
    bargraph.resize(200, 200);
    bargraph.setValue(0.0);

    QCOMPARE(bargraph.peakValue(), 0.0);
    QCOMPARE(countExact(grabImage(bargraph), QColor(255, 0, 255)), 0);

    // Control: a held peak above the bar is painted with the peak color.
    bargraph.setValue(60.0);
    bargraph.setValue(10.0);
    QVERIFY(countExact(grabImage(bargraph), QColor(255, 0, 255)) > 50);
}

void tst_CircularBargraph::peakFollowsValueWhenHoldDisabled()
{
    CircularBargraph bargraph;
    bargraph.setDigitalDisplayVisible(false);
    bargraph.setPeakColor(QColor(255, 0, 255));
    bargraph.resize(200, 200);
    bargraph.setPeakHoldEnabled(false);

    const double values[] = {80.0, 30.0, 55.0, 0.0, 100.0, 12.5};
    for (const double v : values) {
        bargraph.setValue(v);
        QCOMPARE(bargraph.peakValue(), bargraph.value());
    }

    // Falling value, then re-enabling peak hold: no phantom peak.
    bargraph.setValue(90.0);
    bargraph.setValue(20.0);
    QCOMPARE(bargraph.peakValue(), 20.0);
    bargraph.setPeakHoldEnabled(true);
    QCOMPARE(bargraph.peakValue(), 20.0);
    QCOMPARE(countExact(grabImage(bargraph), QColor(255, 0, 255)), 0);

    // With hold enabled again, a new fall is held as usual.
    bargraph.setValue(70.0);
    bargraph.setValue(40.0);
    QCOMPARE(bargraph.peakValue(), 70.0);
}

void tst_CircularBargraph::peakHoldThenMonotonicDecay()
{
    constexpr int holdMs = 1000;
    CircularBargraph bargraph;
    bargraph.setPeakHoldTimeMs(holdMs);
    bargraph.setPeakDecayRate(200.0); // 60 units -> ~0.3 s of decay

    QElapsedTimer clock;
    clock.start(); // started before the peak is set: clock.elapsed() >= widget hold time
    bargraph.setValue(80.0);
    bargraph.setValue(20.0);
    QCOMPARE(bargraph.peakValue(), 80.0);

    qint64 firstDropMs = -1;
    double previous = bargraph.peakValue();
    while (clock.elapsed() < holdMs + 5000 && bargraph.peakValue() > bargraph.value()) {
        QTest::qWait(10);
        const double peak = bargraph.peakValue();
        QVERIFY2(peak <= previous, "peak must never rise while decaying");
        QVERIFY2(peak >= bargraph.value(), "peak must never fall below the value");
        if (firstDropMs < 0 && peak < 80.0) {
            firstDropMs = clock.elapsed();
        }
        previous = peak;
    }

    QVERIFY2(firstDropMs >= holdMs, qPrintable(QStringLiteral("decay began after %1 ms").arg(firstDropMs)));
    QCOMPARE(bargraph.peakValue(), 20.0);
}

void tst_CircularBargraph::thresholdsStayOrdered()
{
    CircularBargraph bargraph; // warning 70, error 85
    QSignalSpy spy(&bargraph, &CircularBargraph::thresholdChanged);

    // Raising warning above error drags error up with it (one signal, both values).
    bargraph.setWarningThreshold(90.0);
    QCOMPARE(bargraph.warningThreshold(), 90.0);
    QCOMPARE(bargraph.errorThreshold(), 90.0);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toDouble(), 90.0);
    QCOMPARE(spy.at(0).at(1).toDouble(), 90.0);
    spy.clear();

    // Lowering error below warning drags warning down with it.
    bargraph.setErrorThreshold(50.0);
    QCOMPARE(bargraph.warningThreshold(), 50.0);
    QCOMPARE(bargraph.errorThreshold(), 50.0);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toDouble(), 50.0);
    QCOMPARE(spy.at(0).at(1).toDouble(), 50.0);
    spy.clear();

    // A consistent change moves only its own threshold.
    bargraph.setErrorThreshold(80.0);
    QCOMPARE(bargraph.warningThreshold(), 50.0);
    QCOMPARE(bargraph.errorThreshold(), 80.0);
    bargraph.setWarningThreshold(80.0); // equal is allowed
    QCOMPARE(bargraph.warningThreshold(), 80.0);
    QCOMPARE(bargraph.errorThreshold(), 80.0);
    QCOMPARE(spy.count(), 2);
}

void tst_CircularBargraph::thresholdsOrderIndependent()
{
    struct Pair { double warning; double error; };
    const Pair targets[] = {{90.0, 95.0}, {40.0, 50.0}, {10.0, 99.0}, {80.0, 80.0}, {-20.0, -10.0}};

    for (const Pair &t : targets) {
        CircularBargraph warningFirst; // starts at 70 / 85
        warningFirst.setWarningThreshold(t.warning);
        warningFirst.setErrorThreshold(t.error);
        QCOMPARE(warningFirst.warningThreshold(), t.warning);
        QCOMPARE(warningFirst.errorThreshold(), t.error);

        CircularBargraph errorFirst;
        errorFirst.setErrorThreshold(t.error);
        errorFirst.setWarningThreshold(t.warning);
        QCOMPARE(errorFirst.warningThreshold(), t.warning);
        QCOMPARE(errorFirst.errorThreshold(), t.error);

        // Same through the property system (the path used by Designer .ui files).
        CircularBargraph viaProperties;
        QVERIFY(viaProperties.setProperty("errorThreshold", t.error));
        QVERIFY(viaProperties.setProperty("warningThreshold", t.warning));
        QCOMPARE(viaProperties.warningThreshold(), t.warning);
        QCOMPARE(viaProperties.errorThreshold(), t.error);
    }
}

void tst_CircularBargraph::peakDecayStartsAtHoldEndWithoutJump()
{
    // Hold shorter than 1 s: the first decay step must not cover the hold period.
    constexpr int holdMs = 300;
    constexpr double rate = 100.0; // units per second
    CircularBargraph bargraph;
    bargraph.setPeakHoldTimeMs(holdMs);
    bargraph.setPeakDecayRate(rate);

    QElapsedTimer clock;
    clock.start(); // started first: clock.elapsed() >= the widget's time since the peak
    bargraph.setValue(80.0);
    bargraph.setValue(20.0);

    // The ideal peak is 80 - rate * (t - hold) after the hold; the widget's own time is
    // never ahead of `clock`, so its peak can never be below that line.
    while (clock.elapsed() < holdMs + 3000 && bargraph.peakValue() > bargraph.value()) {
        QTest::qWait(5);
        const double peak = bargraph.peakValue();
        const double t = static_cast<double>(clock.elapsed());
        const double lowest = 80.0 - rate * std::max(0.0, t - holdMs) / 1000.0;
        QVERIFY2(peak >= lowest - 1e-9,
                 qPrintable(QStringLiteral("t = %1 ms: peak %2 below the decay line %3")
                                .arg(t).arg(peak).arg(lowest)));
    }
    QCOMPARE(bargraph.peakValue(), 20.0);
}

void tst_CircularBargraph::valueStateTransitions()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    CircularBargraph bargraph; // range 0..100, value 0, Valid
    QSignalSpy spyValue(&bargraph, &CircularBargraph::valueChanged);
    QSignalSpy spyState(&bargraph, &CircularBargraph::valueStateChanged);

    // Entering Invalid: valueChanged(NaN) once, state signal once.
    bargraph.setValue(nan);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Invalid);
    QVERIFY(std::isnan(bargraph.value()));
    QVERIFY(std::isnan(bargraph.rawValue()));
    QCOMPARE(spyValue.count(), 1);
    QVERIFY(std::isnan(spyValue.takeFirst().at(0).toDouble()));
    QCOMPARE(spyState.count(), 1);
    QCOMPARE(spyState.takeFirst().at(0).value<CircularBargraph::ValueState>(),
             CircularBargraph::ValueState::Invalid);

    // Repeated NaN: no signal.
    bargraph.setValue(nan);
    QCOMPARE(spyValue.count(), 0);
    QCOMPARE(spyState.count(), 0);

    // Leaving Invalid: the valid value is emitted.
    bargraph.setValue(50.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Valid);
    QCOMPARE(spyValue.count(), 1);
    QCOMPARE(spyValue.takeFirst().at(0).toDouble(), 50.0);
    QCOMPARE(spyState.count(), 1);
    QCOMPARE(spyState.takeFirst().at(0).value<CircularBargraph::ValueState>(),
             CircularBargraph::ValueState::Valid);

    // Overrange: value() at maximum, raw kept.
    bargraph.setValue(120.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Overrange);
    QCOMPARE(bargraph.value(), 100.0);
    QCOMPARE(bargraph.rawValue(), 120.0);
    QCOMPARE(spyState.count(), 1);
    spyState.clear();
    spyValue.clear();
    bargraph.setValue(inf); // still Overrange, value() unchanged: no signal
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Overrange);
    QCOMPARE(bargraph.rawValue(), inf);
    QCOMPARE(spyState.count(), 0);
    QCOMPARE(spyValue.count(), 0);

    // Underrange.
    bargraph.setValue(-5.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Underrange);
    QCOMPARE(bargraph.value(), 0.0);
    QCOMPARE(bargraph.rawValue(), -5.0);
    bargraph.setValue(-inf);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Underrange);

    // Bounds themselves are Valid.
    bargraph.setValue(100.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Valid);
    bargraph.setValue(0.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Valid);
}

void tst_CircularBargraph::rawValueAndRangeRecompute()
{
    CircularBargraph bargraph; // 0..100
    QSignalSpy spyState(&bargraph, &CircularBargraph::valueStateChanged);
    QSignalSpy spyValue(&bargraph, &CircularBargraph::valueChanged);

    bargraph.setValue(120.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Overrange);
    QCOMPARE(bargraph.value(), 100.0);
    spyState.clear();
    spyValue.clear();

    // Widening the range brings the raw input back into range.
    bargraph.setRange(0.0, 200.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Valid);
    QCOMPARE(bargraph.value(), 120.0);
    QCOMPARE(bargraph.rawValue(), 120.0);
    QCOMPARE(spyState.count(), 1);
    QCOMPARE(spyValue.count(), 1);
    QCOMPARE(spyValue.takeFirst().at(0).toDouble(), 120.0);

    // Narrowing it puts it out of range again, on either side.
    bargraph.setRange(0.0, 50.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Overrange);
    QCOMPARE(bargraph.value(), 50.0);
    bargraph.setRange(130.0, 150.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Underrange);
    QCOMPARE(bargraph.value(), 130.0);

    // ±Inf stay out of range whatever the range.
    bargraph.setValue(std::numeric_limits<double>::infinity());
    bargraph.setRange(-1e300, 1e300);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Overrange);
    QCOMPARE(bargraph.value(), 1e300);

    // NaN stays Invalid across range changes, and does not re-emit valueChanged.
    bargraph.setValue(std::numeric_limits<double>::quiet_NaN());
    spyValue.clear();
    bargraph.setRange(0.0, 10.0);
    QCOMPARE(bargraph.valueState(), CircularBargraph::ValueState::Invalid);
    QVERIFY(std::isnan(bargraph.value()));
    QCOMPARE(spyValue.count(), 0);
}

void tst_CircularBargraph::peakInInvalidState()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CircularBargraph bargraph;
    bargraph.setPeakHoldTimeMs(1000000);
    bargraph.setValue(80.0);
    bargraph.setValue(30.0);
    QCOMPARE(bargraph.peakValue(), 80.0);

    bargraph.setValue(nan);
    QVERIFY(std::isnan(bargraph.peakValue()));

    // The first valid value resets the peak, which is then held as usual.
    bargraph.setValue(40.0);
    QCOMPARE(bargraph.peakValue(), 40.0);
    bargraph.setValue(20.0);
    QCOMPARE(bargraph.peakValue(), 40.0);

    // Peak hold disabled: the peak is the value, NaN included.
    bargraph.setPeakHoldEnabled(false);
    bargraph.setValue(nan);
    QVERIFY(std::isnan(bargraph.peakValue()));
    bargraph.setValue(10.0);
    QCOMPARE(bargraph.peakValue(), 10.0);
}

void tst_CircularBargraph::segmentStatesOutOfRangeAndInvalid()
{
    using IS = internal::InputState;
    const double nan = std::numeric_limits<double>::quiet_NaN();

    // Invalid: all ghost, in both modes, whatever the peak.
    QCOMPARE(statesFor(nan, nan, 24, false, true, 0.0, 100.0, IS::Invalid), QString(24, QLatin1Char('G')));
    QCOMPARE(statesFor(nan, 50.0, 16, true, true, 0.0, 100.0, IS::Invalid), QString(16, QLatin1Char('G')));

    // Overrange: full bar, last segment blinking; never shown as Peak.
    QCOMPARE(statesFor(100.0, 100.0, 24, false, true, 0.0, 100.0, IS::Overrange, true), arc(24, 0, 24));
    QCOMPARE(statesFor(100.0, 100.0, 24, false, true, 0.0, 100.0, IS::Overrange, false), arc(24, 0, 23));
    QCOMPARE(statesFor(100.0, 100.0, 24, true, true, 0.0, 100.0, IS::Overrange, true), arc(24, 23, 1));
    QCOMPARE(statesFor(100.0, 100.0, 24, true, true, 0.0, 100.0, IS::Overrange, false), arc(24, 0, 0));

    // Underrange: only the first segment, blinking; a held peak above is still shown.
    QCOMPARE(statesFor(0.0, 0.0, 24, false, true, 0.0, 100.0, IS::Underrange, true), arc(24, 0, 1));
    QCOMPARE(statesFor(0.0, 0.0, 24, false, true, 0.0, 100.0, IS::Underrange, false), arc(24, 0, 0));
    QCOMPARE(statesFor(0.0, 0.0, 24, true, true, 0.0, 100.0, IS::Underrange, true), arc(24, 0, 1));
    QCOMPARE(statesFor(0.0, 0.0, 24, true, true, 0.0, 100.0, IS::Underrange, false), arc(24, 0, 0));
    QCOMPARE(statesFor(0.0, 50.0, 24, false, true, 0.0, 100.0, IS::Underrange, false), arc(24, 0, 0, 11));
    QCOMPARE(statesFor(0.0, 3.0, 24, false, true, 0.0, 100.0, IS::Underrange, false), arc(24, 0, 0)); // peak idx 0 = blink
}

void tst_CircularBargraph::readoutText()
{
    using IS = internal::InputState;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    // #167: the readout text is the gauges' one (the ▲ / ▼ mark is a polygon, drawn apart): the true input when
    // out of range, the bound with '>' / '<' only for ±Inf
    const double inf = std::numeric_limits<double>::infinity();
    QCOMPARE(internal::gaugeReadoutText(IS::Overrange, 120.0, 0.0, 100.0, 1), QStringLiteral("120.0"));
    QCOMPARE(internal::gaugeReadoutText(IS::Underrange, -25.0, -20.0, 80.0, 2), QStringLiteral("-25.00"));
    QCOMPARE(internal::gaugeReadoutText(IS::Overrange, inf, 0.0, 100.0, 1), QStringLiteral(">100.0"));
    QCOMPARE(internal::gaugeReadoutText(IS::Underrange, -inf, -20.0, 80.0, 2), QStringLiteral("<-20.00"));
    QCOMPARE(internal::gaugeReadoutText(IS::Invalid, nan, 0.0, 100.0, 1), QStringLiteral("---"));
    // #46: no negative zero in the readout, also for the out-of-range forms
    QCOMPARE(internal::gaugeReadoutText(IS::Underrange, -inf, -0.04, 1.0, 1), QStringLiteral("<0.0"));
    QCOMPARE(internal::gaugeReadoutText(IS::Overrange, inf, -1.0, -0.04, 1), QStringLiteral(">0.0"));

    QCOMPARE(internal::classifyInput(nan, 0.0, 100.0), IS::Invalid);
    QCOMPARE(internal::classifyInput(100.0, 0.0, 100.0), IS::Valid);
    QCOMPARE(internal::classifyInput(0.0, 0.0, 100.0), IS::Valid);
    QCOMPARE(internal::classifyInput(100.5, 0.0, 100.0), IS::Overrange);
    QCOMPARE(internal::classifyInput(-0.5, 0.0, 100.0), IS::Underrange);
    QCOMPARE(internal::classifyInput(std::numeric_limits<double>::infinity(), 0.0, 100.0), IS::Overrange);
    QCOMPARE(internal::classifyInput(-std::numeric_limits<double>::infinity(), 0.0, 100.0), IS::Underrange);
}

void tst_CircularBargraph::invalidStatePixels()
{
    CircularBargraph bargraph;
    applyTestColors(bargraph);
    bargraph.resize(220, 220);
    bargraph.setValue(90.0);
    bargraph.setValue(50.0); // held peak at 90
    bargraph.setValue(std::numeric_limits<double>::quiet_NaN());

    for (const auto mode : {CircularBargraph::DisplayMode::Bar, CircularBargraph::DisplayMode::Dot}) {
        bargraph.setDisplayMode(mode);
        const QImage img = renderAt(bargraph, bargraph.devicePixelRatioF());
        QCOMPARE(sampleSegments(img, bargraph), QString(24, QLatin1Char('G')));
        QCOMPARE(countExact(img, kPeak), 0);
    }
}

void tst_CircularBargraph::outOfRangeEndSegmentBlinks_data()
{
    QTest::addColumn<double>("input");
    QTest::addColumn<bool>("dot");
    QTest::addColumn<int>("blinkIndex");
    QTest::addColumn<QString>("onPhase");
    QTest::addColumn<QString>("offPhase");

    QTest::newRow("over-bar") << 150.0 << false << 23
        << arc(24, 0, 24) << arc(24, 0, 23);
    QTest::newRow("over-dot") << std::numeric_limits<double>::infinity() << true << 23
        << arc(24, 23, 1) << arc(24, 0, 0);
    QTest::newRow("under-bar") << -10.0 << false << 0
        << arc(24, 0, 1) << arc(24, 0, 0);
    QTest::newRow("under-dot") << -std::numeric_limits<double>::infinity() << true << 0
        << arc(24, 0, 1) << arc(24, 0, 0);
}

void tst_CircularBargraph::outOfRangeEndSegmentBlinks()
{
    QFETCH(double, input);
    QFETCH(bool, dot);
    QFETCH(int, blinkIndex);
    QFETCH(QString, onPhase);
    QFETCH(QString, offPhase);

    CircularBargraph bargraph;
    applyTestColors(bargraph);
    bargraph.setDisplayMode(dot ? CircularBargraph::DisplayMode::Dot : CircularBargraph::DisplayMode::Bar);
    bargraph.resize(220, 220);
    const qreal dpr = bargraph.devicePixelRatioF();
    onPhase = expectedPixels(bargraph, onPhase);
    offPhase = expectedPixels(bargraph, offPhase);

    QElapsedTimer clock;
    clock.start(); // before entering the state: clock.elapsed() >= time in the state
    bargraph.setValue(input);
    QCOMPARE(sampleSegments(renderAt(bargraph, dpr), bargraph), onPhase); // starts lit

    // Toggles at ~2 Hz (250 ms half period): never before 200 ms, and both phases are seen.
    qint64 firstToggleMs = -1;
    bool sawOff = false;
    bool sawOnAgain = false;
    while (clock.elapsed() < 3000 && !(sawOff && sawOnAgain)) {
        QTest::qWait(10);
        const QString states = sampleSegments(renderAt(bargraph, dpr), bargraph);
        QVERIFY2(states == onPhase || states == offPhase, qPrintable(states));
        if (states == offPhase && !sawOff) {
            sawOff = true;
            firstToggleMs = clock.elapsed();
        } else if (states == onPhase && sawOff) {
            sawOnAgain = true;
        }
    }
    QVERIFY2(sawOff && sawOnAgain, "the end segment did not blink");
    QVERIFY2(firstToggleMs >= 200, qPrintable(QStringLiteral("first toggle after %1 ms").arg(firstToggleMs)));
    QCOMPARE(onPhase.at(blinkIndex) != offPhase.at(blinkIndex), true);
}

void tst_CircularBargraph::segmentZonesByPosition()
{
    const auto zonesOf = [](double mn, double mx, double w, double e, int n) {
        QString out;
        for (const internal::Zone z : internal::computeSegmentZones(mn, mx, w, e, n)) {
            out += (z == internal::Zone::Error) ? QLatin1Char('E')
                 : (z == internal::Zone::Warning) ? QLatin1Char('W') : QLatin1Char('N');
        }
        return out;
    };
    // Centres 5, 15, ..., 95: a centre on a threshold belongs to the upper zone.
    QCOMPARE(zonesOf(0.0, 100.0, 35.0, 75.0, 10), QStringLiteral("NNNWWWWEEE"));
    QCOMPARE(zonesOf(0.0, 100.0, 36.0, 76.0, 10), QStringLiteral("NNNNWWWWEE"));
    // Thresholds outside the range, equal thresholds, offset range.
    QCOMPARE(zonesOf(0.0, 100.0, -10.0, 200.0, 10), QStringLiteral("WWWWWWWWWW"));
    QCOMPARE(zonesOf(0.0, 100.0, 200.0, 300.0, 10), QStringLiteral("NNNNNNNNNN"));
    QCOMPARE(zonesOf(0.0, 100.0, 50.0, 50.0, 10), QStringLiteral("NNNNNEEEEE"));
    QCOMPARE(zonesOf(-50.0, 50.0, -15.0, 25.0, 10), QStringLiteral("NNNWWWWEEE"));
    QCOMPARE(zonesOf(0.0, 100.0, 70.0, 85.0, 4), QStringLiteral("NNNE")); // 12.5 37.5 62.5 87.5
}

void tst_CircularBargraph::unlitTintColor()
{
    QCOMPARE(internal::unlitTint(QColor(200, 100, 0), QColor(40, 40, 40)), QColor(80, 55, 30));
    QCOMPARE(internal::unlitTint(QColor(255, 255, 255), QColor(0, 0, 0)), QColor(64, 64, 64));
    QCOMPARE(internal::unlitTint(QColor(10, 20, 30), QColor(10, 20, 30)), QColor(10, 20, 30));
}

void tst_CircularBargraph::zoneColorsByPositionPixels()
{
    // 10 segments, centres 5..95; warning 35, error 75 -> zones NNNWWWWEEE.
    CircularBargraph bargraph;
    applyTestColors(bargraph);
    bargraph.setSegmentCount(10);
    bargraph.setWarningThreshold(35.0);
    bargraph.setErrorThreshold(75.0);
    bargraph.resize(240, 240);
    const qreal dpr = bargraph.devicePixelRatioF();

    bargraph.setValue(60.0); // 6 lit: lit segments keep their own zone, unlit show the tint
    QCOMPARE(sampleSegments(renderAt(bargraph, dpr), bargraph), QStringLiteral("NNNWWWweee"));

    bargraph.setValue(100.0);
    QCOMPARE(sampleSegments(renderAt(bargraph, dpr), bargraph), QStringLiteral("NNNWWWWEEE"));

    bargraph.setValue(0.0);
    bargraph.resetPeak();
    QCOMPARE(sampleSegments(renderAt(bargraph, dpr), bargraph), QStringLiteral("nnnwwwweee"));

    // Dot: the dot takes the zone of its own position.
    bargraph.setDisplayMode(CircularBargraph::DisplayMode::Dot);
    bargraph.setValue(40.0); // n = 4 -> segment 3
    QCOMPARE(sampleSegments(renderAt(bargraph, dpr), bargraph), QStringLiteral("nnnWwwweee"));
    bargraph.setValue(20.0); // n = 2 -> segment 1
    bargraph.resetPeak();
    QCOMPARE(sampleSegments(renderAt(bargraph, dpr), bargraph), QStringLiteral("nNnwwwweee"));
}

void tst_CircularBargraph::peakDecayStepIndependentOfFma()
{
    // Exact steps.
    internal::PeakDecayStep s = internal::decayPeakStep(30.0, 20.0, 25.0, 0.2); // drop 5
    QCOMPARE(s.finished, false);
    QCOMPARE(s.peak, 25.0);
    s = internal::decayPeakStep(25.0, 20.0, 25.0, 0.2);
    QCOMPARE(s.finished, true);
    QCOMPARE(s.peak, 20.0);
    s = internal::decayPeakStep(21.0, 20.0, 25.0, 0.2); // overshoot clamps to the value
    QCOMPARE(s.finished, true);
    QCOMPARE(s.peak, 20.0);

    // 25 * 0.161 is not exact in binary. With the old form peak - rate * dt <= value, a build
    // that rounds the product first (no FMA) says decay has finished, a fused multiply-add says
    // it has not. The decision must not depend on how the compiler contracts the expression:
    // peak - value <= rate * dt gives the same answer in both builds (here: not finished, which
    // is also the exact-arithmetic answer for these inputs, though not for every input).
    s = internal::decayPeakStep(24.025000000000002, 20.0, 25.0, 0.161);
    QCOMPARE(s.finished, false);
    QVERIFY(s.peak >= 20.0);
}

// #64 (decision of the maintainer): the readout follows the widget font, within its pod. The pod and the preferred size of
// the readout both scale with the inner radius of the segment ring, which is the main indication and does not get
// thinner, so the readout grows until it fills the pod (docs/widgets.md). From sizeHint() up to 700 px (sidesFrom()),
// with the application font 2 times larger, against the same bargraph with the application font at the same side (test
// hook), in the configuration of the widget as created ("0.0" and "%"): the value and the unit are never smaller and
// larger at some side; where the font has the glyphs of the readout, the glyphs of the value and of the unit are at
// least 1.25 times as tall at every side (tightBoundingRect() of the texts in the fonts drawn). Where it has not, Qt
// draws boxes wider than the glyphs, which fill the pod already with the application font: there only the weaker
// property is required (option (i) of #64)
void tst_CircularBargraph::readoutFollowsTheWidgetFont()
{
    CircularBargraph one;
    CircularBargraph larger;
    larger.setFont(FontTest::scaledFont(2.0));
    const bool glyphs = FontTest::glyphsInFont(larger.font(), {QStringLiteral("0123456789.%")});
    bool grows = false;
    for (const int side : sidesFrom(one.sizeHint().width())) {
        const CircularBargraphReadout base = readoutAtSide(one, side);
        const CircularBargraphReadout grown = readoutAtSide(larger, side);
        QVERIFY2(base.visible && !base.value.text.isEmpty() && !base.unit.text.isEmpty(),
                 qPrintable(QStringLiteral("side %1: no value or no unit with the application font").arg(side)));
        const double valueRatio = glyphHeight(grown.value, &larger) / glyphHeight(base.value, &one);
        const double unitRatio = glyphHeight(grown.unit, &larger) / glyphHeight(base.unit, &one);
        const QString where = QStringLiteral("side %1 (DPR %2): value %3 / %4 pt, unit %5 / %6 pt with the font at 1x "
                                             "/ 2x; glyphs %7 and %8 times as tall")
                                  .arg(side).arg(one.devicePixelRatioF()).arg(base.valuePt, 0, 'f', 2)
                                  .arg(grown.valuePt, 0, 'f', 2).arg(base.unitPt, 0, 'f', 2).arg(grown.unitPt, 0, 'f', 2)
                                  .arg(valueRatio, 0, 'f', 3).arg(unitRatio, 0, 'f', 3);
        QVERIFY2(grown.valuePt >= base.valuePt && grown.unitPt >= base.unitPt, qPrintable(where));
        grows = grows || grown.valuePt > base.valuePt;
        if (glyphs) {
            QVERIFY2(valueRatio >= 1.25 && unitRatio >= 1.25, qPrintable(where));
        }
    }
    QVERIFY2(grows, "the readout is nowhere larger with the 2x font");
}

void tst_CircularBargraph::textsNeverSmallerWithALargerFont_data()
{
    addLargerFontRows();
}

// #64: a larger widget font never makes a text smaller and never leaves one out (decisions of the maintainer). From
// minimumSizeHint() up (sidesFrom()), with the application font 1.5 and 2 times larger, against the same bargraph with
// the application font at the same side (test hook): what the application font shows (the readout, the number, the
// unit) is shown, the value and the unit at a point size at least as large. In the configuration of the widget as
// created the readout is larger at some side
void tst_CircularBargraph::textsNeverSmallerWithALargerFont()
{
    QFETCH(double, factor);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, value);
    QFETCH(QString, unit);
    CircularBargraph one;
    CircularBargraph larger;
    larger.setFont(FontTest::scaledFont(factor));
    for (CircularBargraph *b : {&one, &larger}) {
        b->setRange(0.0, maximum);
        b->setPrecision(precision);
        b->setUnit(unit);
        b->setValue(value);
    }
    bool grows = false;
    const int from = std::max(one.minimumSizeHint().width(), larger.minimumSizeHint().width());
    for (const int side : sidesFrom(from)) {
        const CircularBargraphReadout base = readoutAtSide(one, side);
        const CircularBargraphReadout grown = readoutAtSide(larger, side);
        const QString where = QStringLiteral("side %1: \"%2\" + \"%3\" at %4 / %5 pt with the font at 1x, \"%6\" + \"%7\" "
                                             "at %8 / %9 pt with the larger one")
                                  .arg(side).arg(base.value.text, base.unit.text).arg(base.valuePt).arg(base.unitPt)
                                  .arg(grown.value.text, grown.unit.text).arg(grown.valuePt).arg(grown.unitPt);
        if (!base.visible) {
            continue;
        }
        QVERIFY2(grown.visible, qPrintable(where));
        QVERIFY2(base.value.text.isEmpty() || !grown.value.text.isEmpty(), qPrintable(where));
        QVERIFY2(base.unit.text.isEmpty() || !grown.unit.text.isEmpty(), qPrintable(where));
        QVERIFY2(grown.valuePt >= base.valuePt, qPrintable(where));
        QVERIFY2(base.unit.text.isEmpty() || grown.unitPt >= base.unitPt, qPrintable(where));
        grows = grows || grown.valuePt > base.valuePt;
    }
    if (std::isfinite(value) && value == 0.0 && maximum == 100.0) {
        QVERIFY2(grows, "the readout is nowhere larger with the larger font");
    }
}

void tst_CircularBargraph::readoutLaidOutInsideThePod_data()
{
    addReadoutRows(false);
}

// #167, #64: the readout as laid out (test hook), from the metrics of its fonts (tightBoundingRect()): every corner of
// each ink box of each line (text, triangle) lies inside the pod, kRasterMargin from its rim, and the value line and the unit line do not
// overlap. In the rows of addReadoutRows(), with the application font and with fonts 1.5 and 2 times larger
void tst_CircularBargraph::readoutLaidOutInsideThePod()
{
    QFETCH(QString, fontName);
    QFETCH(QString, shape);
    QFETCH(int, side);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, value);
    QFETCH(QString, unit);
    CircularBargraph b;
    prepareReadout(b, side, maximum, precision, value, unit, fontName, shape);
    (void)b.grab();
    const CircularBargraphReadout r = internal::CircularBargraphTestAccess::readout(b);
    if (!r.visible) {
        QVERIFY2(b.valueState() == CircularBargraph::ValueState::Valid, "only a valid readout may be left out");
        return;
    }
    const std::vector<QRectF> valueInk = lineInk(r.value, &b);
    const std::vector<QRectF> unitInk = lineInk(r.unit, &b);
    std::vector<QRectF> all = valueInk;
    all.insert(all.end(), unitInk.begin(), unitInk.end());
    for (const QRectF &box : all) {
        for (const QPointF &p : {box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight()}) {
            const double reach = std::hypot(p.x() - r.podCentre.x(), p.y() - r.podCentre.y());
            QVERIFY2(reach <= r.podRadius - kRasterMargin,
                     qPrintable(QStringLiteral("\"%1\" / \"%2\": a corner of an ink box at %3 px from the centre, pod "
                                               "radius %4 px")
                                    .arg(r.value.text, r.unit.text).arg(reach).arg(r.podRadius)));
        }
    }
    for (const QRectF &v : valueInk) {
        for (const QRectF &u : unitInk) {
            QVERIFY2(!v.intersects(u), qPrintable(QStringLiteral("the value line (bottom %1) overlaps the unit line "
                                                                 "(top %2)").arg(v.bottom()).arg(u.top())));
        }
    }
}

void tst_CircularBargraph::stateIndicatorInsideThePod_data()
{
    addReadoutRows(true);
}

// #167: Invalid ("---"), Overrange and Underrange (the triangle) always show their indicator, inside the pod
// well, at every size from the smallest supported one up: the segments alone do not tell an invalid input from a
// valid one at the minimum
// #64: also with the application font 1.5 and 2 times larger, on square, wide and tall widgets (addReadoutRows())
void tst_CircularBargraph::stateIndicatorInsideThePod()
{
    QFETCH(QString, fontName);
    QFETCH(QString, shape);
    QFETCH(int, side);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, value);
    QFETCH(QString, unit);
    CircularBargraph b;
    prepareReadout(b, side, maximum, precision, value, unit, fontName, shape);
    const QVector<QPoint> ink = readoutInk(b);
    QVERIFY2(!ink.isEmpty(), "no state indicator drawn");
    const QString outside = inkOutsidePod(ink, podOf(b));
    QVERIFY2(outside.isEmpty(), qPrintable(outside));
}

void tst_CircularBargraph::readoutNeverCoversTheSegments_data()
{
    addReadoutRows(false);
}

// #167: in every state and at every size from the smallest supported one up, no readout pixel lies outside the
// pod well (only a valid value may be left out entirely)
// #64: also with the application font 1.5 and 2 times larger, on square, wide and tall widgets (addReadoutRows())
void tst_CircularBargraph::readoutNeverCoversTheSegments()
{
    QFETCH(QString, fontName);
    QFETCH(QString, shape);
    QFETCH(int, side);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, value);
    QFETCH(QString, unit);
    CircularBargraph b;
    prepareReadout(b, side, maximum, precision, value, unit, fontName, shape);
    const QString outside = inkOutsidePod(readoutInk(b), podOf(b));
    QVERIFY2(outside.isEmpty(), qPrintable(outside));
}

void tst_CircularBargraph::readoutNeverBelowSevenPoints_data()
{
    addReadoutRows(false);
}

// #167: the value line is never drawn below 7 pt nor cut: when the number is shown, its line (triangle included) is
// at least as wide as the whole text at 7 pt, so a smaller font, a truncated value or fewer decimals fail. When
// the number is left out (out of range, little room) the triangle alone is still at least the 7 pt one, 0.9 x the
// cap height wide. Invalid always shows the whole "---". The 7 pt references are the same lines drawn at 7 pt
// (sevenPointLineInk())
// #64: also with the application font 1.5 and 2 times larger, on square, wide and tall widgets (addReadoutRows())
void tst_CircularBargraph::readoutNeverBelowSevenPoints()
{
    QFETCH(QString, fontName);
    QFETCH(QString, shape);
    QFETCH(int, side);
    QFETCH(double, maximum);
    QFETCH(int, precision);
    QFETCH(double, value);
    QFETCH(QString, unit);
    CircularBargraph b;
    prepareReadout(b, side, maximum, precision, value, unit, fontName, shape);
    const QVector<QPoint> ink = readoutInk(b);
    const auto state = b.valueState();
    if (ink.isEmpty()) {
        QVERIFY2(state == CircularBargraph::ValueState::Valid, "only a valid readout may be left out");
        return;
    }
    const qreal dpr = b.grab().devicePixelRatio();
    const bool outOfRange =
        state == CircularBargraph::ValueState::Overrange || state == CircularBargraph::ValueState::Underrange;
    const QString text = state == CircularBargraph::ValueState::Invalid
        ? QStringLiteral("---")
        : (std::isinf(value) ? (value > 0 ? QLatin1Char('>') + QString::number(maximum, 'f', precision)
                                          : QLatin1Char('<') + QString::number(0.0, 'f', precision))
                             : QString::number(value, 'f', precision));
    const QSize full = sevenPointLineInk(text, outOfRange, b, dpr);
    const QRect line = splitBands(ink).value;
    if (line.width() >= full.width()) {
        return; // the whole value line, at 7 pt or more
    }
    QVERIFY2(outOfRange, qPrintable(QStringLiteral("value line %1 px wide, \"%2\" at 7 pt is %3 px wide")
                                        .arg(line.width()).arg(text).arg(full.width())));
    // The number is left out: the triangle alone, not smaller than at 7 pt and narrower than the whole line
    const QSize tri = sevenPointLineInk(QString(), true, b, dpr);
    QVERIFY2(line.width() >= tri.width() && line.height() >= tri.height() && line.width() < full.width(),
             qPrintable(QStringLiteral("value line %1 x %2 px: neither the whole line at 7 pt (%3 px wide) nor the "
                                       "7 pt triangle (%4 x %5 px)")
                            .arg(line.width()).arg(line.height()).arg(full.width()).arg(tri.width())
                            .arg(tri.height())));
}

// #167: minimumSizeHint() is the smallest size at which "---" and the triangle fit in the pod at 7 pt, from the
// widget font (as #44 does for IndustrialSwitch), never below the 50 x 50 of the widget without a readout
void tst_CircularBargraph::minimumSizeHintFitsTheStateIndicators()
{
    CircularBargraph b;
    const QSize visible = b.minimumSizeHint();
    QVERIFY(visible.width() >= 50);
    QCOMPARE(visible.height(), visible.width());
    b.setDigitalDisplayVisible(false);
    QCOMPARE(b.minimumSizeHint(), QSize(50, 50));
    b.setDigitalDisplayVisible(true);
    QCOMPARE(b.minimumSizeHint(), visible);

    // A wider font needs a larger widget: "---" with 6 px between the dashes
    QFont spaced = b.font();
    spaced.setLetterSpacing(QFont::AbsoluteSpacing, 6.0);
    b.setFont(spaced);
    const int side = b.minimumSizeHint().width();
    QVERIFY2(side > visible.width(), qPrintable(QStringLiteral("minimumSizeHint() %1 with the spaced font, %2 without")
                                                    .arg(side).arg(visible.width())));
    // The hint keeps "---" 1 px inside the rim: the ink can pass the metrics by a fraction of a pixel on some platforms
    const QFontMetricsF fm(sevenPointValueFont(b), &b);
    const QString dashes = QStringLiteral("---");
    const QRectF box = fm.tightBoundingRect(dashes).translated(-fm.horizontalAdvance(dashes) * 0.5,
                                                               fm.ascent() - fm.height() * 0.5);
    double farthest = 0.0;
    for (const QPointF &p : {box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight()}) {
        farthest = std::max(farthest, std::hypot(p.x(), p.y()));
    }
    const double podRadius = (side / 2.0 - 4.0) * 0.66 * 0.90;
    QVERIFY2(farthest <= podRadius - 1.0, qPrintable(QStringLiteral("\"---\" reaches %1 px at %2 px, pod radius %3 px")
                                                         .arg(farthest).arg(side).arg(podRadius)));
    for (const double v : {std::numeric_limits<double>::quiet_NaN(), 150.0, -50.0}) {
        b.setValue(v);
        b.resize(side, side);
        const QVector<QPoint> ink = readoutInk(b);
        QVERIFY2(!ink.isEmpty(), qPrintable(QStringLiteral("no state indicator at %1 px, value %2").arg(side).arg(v)));
        const QString outside = inkOutsidePod(ink, podOf(b));
        QVERIFY2(outside.isEmpty(), qPrintable(outside));
    }
}

// #167: out of range the readout shows the input itself, as in the gauges, not the bound: two inputs above the
// range (or two below it) read differently, and +Inf ('>' + maximum) differs from a finite input. The inputs differ
// in length, so that the readouts differ also without fonts, where every glyph is the same box
void tst_CircularBargraph::outOfRangeReadoutShowsTheInput()
{
    const auto inkOf = [](double v) {
        CircularBargraph b;
        prepareReadout(b, 200, 100.0, 1, v, QString());
        return readoutInk(b);
    };
    QVERIFY2(inkOf(120.0) != inkOf(1200.0), "Overrange 120 and 1200 give the same readout");
    QVERIFY2(inkOf(-10.0) != inkOf(-300.0), "Underrange -10 and -300 give the same readout");
    QVERIFY2(inkOf(120.0) != inkOf(std::numeric_limits<double>::infinity()), "Overrange 120 and +Inf read the same");
}

void tst_CircularBargraph::podDrawnAtEverySize_data()
{
    QTest::addColumn<int>("side");
    for (const int side : {50, 51, 52, 53, 54, 55, 56, 58, 60, 80, 200}) {
        QTest::addRow("%d px", side) << side;
    }
}

// #167: the pod well is drawn whenever the digital display is on, also below minimumSizeHint() (before, pod and
// readout were left out below 54 x 54). A point of the pod, between the readout and its rim, has the pod colour,
// which is not there with the display off
void tst_CircularBargraph::podDrawnAtEverySize()
{
    QFETCH(int, side);
    CircularBargraph b;
    b.setValue(std::numeric_limits<double>::quiet_NaN()); // "---", the smallest readout
    b.resize(side, side);
    const Pod pod = podOf(b);
    const QPoint probe = (pod.centre + QPointF(0.0, pod.radius * 0.8)).toPoint();
    const QColor podColor = b.dialColor().darker(130);
    const QImage on = b.grab().toImage().convertToFormat(QImage::Format_RGB32);
    b.setDigitalDisplayVisible(false);
    const QImage off = b.grab().toImage().convertToFormat(QImage::Format_RGB32);
    QCOMPARE(QColor(on.pixel(probe)).name(), podColor.name());
    QVERIFY2(off.pixel(probe) != on.pixel(probe), "the probe has the pod colour also without the pod");
}

void tst_CircularBargraph::screenChangeOfAVisibleCircularBargraph_data()
{
    ScreenChange::addScreens();
}

// #177: a window moved to a screen of another DPR or logical DPI. From its next repaint the CircularBargraph draws and
// sizes itself as a new one on that screen, and the layout that holds it gets the new minimum, once
void tst_CircularBargraph::screenChangeOfAVisibleCircularBargraph()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    const std::vector<std::pair<const char *, std::function<void(CircularBargraph &)>>> configurations = {
        {"default", [](CircularBargraph &) {}},
        {"0-8000 RPM", [](CircularBargraph &b) { b.setRange(0.0, 8000.0); b.setUnit(QStringLiteral("RPM")); }},
        {"invalid", [](CircularBargraph &b) { b.setValue(std::numeric_limits<double>::quiet_NaN()); }},
        // Wider than the default font: its minimum leaves the floor of 50 x 50, so it depends on the screen
        {"wide font", [](CircularBargraph &b) { b.setFont(FontTest::otherFont(b.font())); }},
    };
    int changed = 0;
    for (const auto &configuration : configurations) {
        bool minimumChanged = false;
        ScreenChange::checkScreenChange<CircularBargraph>(configuration.second, dpr, dpi, &minimumChanged);
        if (QTest::currentTestFailed()) {
            qWarning("configuration: %s", configuration.first);
            return;
        }
        changed += minimumChanged ? 1 : 0;
    }
    // The test must test something: at DPI 144 the minimum of some configuration changes. At DPI 120 it may not: with
    // a scale factor other than 1 even the wide font still fits at the floor of 50 x 50, so only layout and pixels
    // are checked there
    if (dpi == 144) {
        QVERIFY2(changed > 0, "the minimum is the same on both screens for every configuration");
    }
}

// #227, #64: the bargraph sizes its readout by the ratio of its font to the application font at its own logical DPI:
// at sizeHint() and at 400 px, in the configuration of the widget as created and with "---"
static std::vector<FontDpi::Case<CircularBargraph>> fontDpiCases()
{
    return {
        {"180 px", QSize(180, 180), [](CircularBargraph &) {}},
        {"400 px, invalid", QSize(400, 400),
         [](CircularBargraph &b) { b.setValue(std::numeric_limits<double>::quiet_NaN()); }},
    };
}

void tst_CircularBargraph::applicationFontAtAnotherDpi_data()
{
    FontDpi::addScreens();
}

void tst_CircularBargraph::applicationFontAtAnotherDpi()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    FontDpi::checkApplicationFontAtDpi(fontDpiCases(), dpr, dpi);
}

void tst_CircularBargraph::widgetFontAcrossADpiChange_data()
{
    QTest::addColumn<double>("dpr");
    QTest::addColumn<int>("dpi");
    QTest::addColumn<double>("factor"); // 0: FontTest::otherFont(), else the application font that many times larger
    struct Screen {
        const char *name;
        double dpr;
        int dpi;
    };
    // The screens of FontDpi::addScreens(), with each font
    const Screen screens[] = {{"DPI 120", 1.0, 120}, {"DPI 144", 1.0, 144}, {"DPR 1.5, DPI 144", 1.5, 144}};
    for (const double factor : {0.0, 2.0}) {
        for (const Screen &screen : screens) {
            QTest::addRow("%s, %s", screen.name, factor == 0.0 ? "other font" : "2x font")
                << screen.dpr << screen.dpi << factor;
        }
    }
}

// FontDpi::checkWidgetFontAcrossDpiChange(), with a drawing of each widget discarded before the exact comparison, as for
// the Compass (decision of the maintainer, #64: the first drawing of a glyph at a size not drawn before in the process
// can differ from the later ones in its antialiasing)
void tst_CircularBargraph::widgetFontAcrossADpiChange()
{
    QFETCH(double, dpr);
    QFETCH(int, dpi);
    QFETCH(double, factor);
    const QFont font = factor == 0.0 ? FontTest::otherFont(QApplication::font()) : FontTest::scaledFont(factor);
    for (const FontDpi::Case<CircularBargraph> &c : fontDpiCases()) {
        std::vector<std::unique_ptr<QWidget>> windows;
        // Given the font at 96 DPI and drawn there, then on the new screen
        auto *moved = FontDpi::makeWidget(windows, c, 1.0, 96, &font);
        QVERIFY(QTest::qWaitForWindowExposed(moved->window()));
        (void)moved->minimumSizeHint();
        (void)FontTest::render(*moved);
        moved->fakeDpr = dpr;
        moved->fakeDpi = dpi;
        QCOMPARE(moved->logicalDpiY(), dpi);
        moved->repaint();
        // Given the font on the new screen
        auto *fresh = FontDpi::makeWidget(windows, c, dpr, dpi, &font);
        QVERIFY(QTest::qWaitForWindowExposed(fresh->window()));
        (void)FontTest::render(*moved); // discarded
        (void)FontTest::render(*fresh); // discarded
        FontDpi::compareWidgets(*fresh, *moved,
                                QStringLiteral("%1, font set before the DPI change").arg(QLatin1String(c.name)));
        if (QTest::currentTestFailed()) return;
    }
}

QTEST_MAIN(tst_CircularBargraph)
#include "tst_CircularBargraph.moc"
